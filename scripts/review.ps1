# review.ps1 - host suite selection for build.ps1 -Review.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

function Select-ReviewCompiler([string[]]$Compiler, [bool]$Given) {
    $family = $env:RDCU_REVIEW_COMPILER
    if ($env:RDCU_REVIEW -eq "1" -and -not $Given -and $family -in @("msvc", "ow") -and
        ($Compiler -like "$family*")) {
        return ,@($Compiler | Where-Object { $_ -like "$family*" -or $_ -notmatch '^(msvc|ow)' })
    } else {
        return ,$Compiler
    }
}

function Get-ReviewTouched {
    param([string]$ScriptPath, [string]$Root, [string[]]$ChangedFiles)

    $rootPrefix = (Resolve-Path -LiteralPath $Root).Path.TrimEnd('\', '/') + "\"
    $scriptFile = (Resolve-Path -LiteralPath $ScriptPath).Path
    $ownPath = $scriptFile.Substring($rootPrefix.Length).Replace('\', '/')
    $shared = '^scripts/(altpar\.ps1|testcache\.ps1|host-test-manifest\.ps1|host-test\.rc|host-test\.manifest|check_host_manifest\.py|review\.ps1|stepsched\.ps1|build\.ps1)$'
    $body = Get-Content -LiteralPath $scriptFile -Raw
    $prefixes = @([regex]::Matches([string]$body, '(src|tests)[\\/][A-Za-z0-9_.\\/*-]+', 'IgnoreCase') |
        ForEach-Object { ($_.Value.Replace('\', '/') -split '\*', 2)[0] })
    foreach ($file in $ChangedFiles) {
        $path = $file.Replace('\', '/')
        if ($path -eq $ownPath -or $path -match $shared -or $path -match '^src/(include|common)/') {
            return $true
        }
        foreach ($prefix in $prefixes) {
            if ($path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { return $true }
        }
    }
    return $false
}

function Select-ReviewRotation {
    param([string]$Path, [string]$Forced)

    if ($Forced) { return $Forced.ToLowerInvariant() }
    $family = "msvc"
    if ((Test-Path -LiteralPath $Path) -and ([string](Get-Content -LiteralPath $Path -Raw)).Trim() -eq "msvc") {
        $family = "ow"
    }
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Path)) | Out-Null
    [IO.File]::WriteAllText($Path, "$family`r`n", [Text.Encoding]::ASCII)
    return $family
}

function Get-ReviewChangedFiles {
    param([string]$Root, [string]$Base)

    $savedLocks = $env:GIT_OPTIONAL_LOCKS
    $env:GIT_OPTIONAL_LOCKS = "0"
    try {
        if ($Base) {
            $Base = & git --no-lazy-fetch -C $Root rev-parse --verify --end-of-options "${Base}^{commit}"
            if ($LASTEXITCODE -ne 0) { throw "Cannot resolve -ReviewBase" }
        } else {
            $branch = "refs/heads/0.2.0.0"
            & git --no-lazy-fetch -C $Root show-ref --verify --quiet $branch
            if ($LASTEXITCODE -eq 1) { $branch = "refs/heads/main" }
            if ($LASTEXITCODE -gt 1) { throw "Cannot check for the review base branch" }
            $Base = & git --no-lazy-fetch -C $Root merge-base HEAD $branch
            if ($LASTEXITCODE -ne 0) { throw "Cannot find the review merge-base with $branch" }
        }
        $files = @(
            foreach ($rev in @($Base, "HEAD")) {
                $names = @(& git --no-lazy-fetch -C $Root diff --name-only -z --no-renames --no-ext-diff --no-textconv $rev --)
                if ($LASTEXITCODE -ne 0) { throw "Cannot list review changes against $rev" }
                $names -join ""
            }
            $names = @(& git --no-lazy-fetch -C $Root ls-files -z --others --exclude-standard)
            if ($LASTEXITCODE -ne 0) { throw "Cannot list untracked review files" }
            $names -join ""
        )
        return ($files -join "") -split "`0" | Where-Object { $_ -ne "" } | Sort-Object -Unique
    } finally {
        $env:GIT_OPTIONAL_LOCKS = $savedLocks
    }
}
