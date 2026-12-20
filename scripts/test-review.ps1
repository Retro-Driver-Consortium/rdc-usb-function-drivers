# test-review.ps1 - compiler selection, touched suites, rotation and gate refusal.
#
# Exit 0 when every case passed; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "review.ps1")
. (Join-Path $PSScriptRoot "suitelegs.ps1")

function Report([string]$Name, [bool]$Passed) {
    if ($Passed) {
        Write-Host "ok: $Name"
    } else {
        Write-Host "FAIL: $Name"
        $script:failures++
    }
}

$script:failures = 0
foreach ($suite in Get-ChildItem -LiteralPath $PSScriptRoot -Filter "test-*.ps1") {
    $ast = [System.Management.Automation.Language.Parser]::ParseFile($suite.FullName, [ref]$null, [ref]$null)
    if ($ast.ParamBlock -and @($ast.ParamBlock.Parameters | Where-Object { $_.Name.VariablePath.UserPath -eq "AlterJobs" }).Count) {
        Report "$($suite.Name) accepts forwarded AlterJobs" (Test-SuiteAlterJobs $suite.FullName)
    }
}
$savedReview = $env:RDCU_REVIEW
$savedCompiler = $env:RDCU_REVIEW_COMPILER
$savedWorker = $env:RDCU_REVIEW_WORKER
$temp = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path
$fixture = Join-Path $temp ("rdcu-review-" + [guid]::NewGuid().ToString("N"))
try {
    $all = @("msvc6", "msvc6-J", "ow", "ow-j", "wdk64")
    $env:RDCU_REVIEW_COMPILER = "msvc"
    $env:RDCU_REVIEW = $null
    Report "review off keeps all compilers" (((Select-ReviewCompiler $all $false) -join ",") -eq ($all -join ","))
    $env:RDCU_REVIEW = "1"
    Report "MSVC review keeps both MSVC legs and WDK" (((Select-ReviewCompiler $all $false) -join ",") -eq "msvc6,msvc6-J,wdk64")
    $env:RDCU_REVIEW_COMPILER = "ow"
    Report "Watcom review keeps both Watcom legs and WDK" (((Select-ReviewCompiler $all $false) -join ",") -eq "ow,ow-j,wdk64")
    Report "family absent keeps all available legs" (((Select-ReviewCompiler @("msvc6", "wdk64") $false) -join ",") -eq "msvc6,wdk64")
    Report "explicit -Compiler keeps all requested legs" (((Select-ReviewCompiler $all $true) -join ",") -eq ($all -join ","))
    $single = Select-ReviewCompiler @("msvc6", "ow") $false
    Report "a single selected compiler remains an array" ($single -is [array] -and $single[0] -eq "ow")

    $suite = Join-Path $fixture "scripts/test-fixture.ps1"
    New-Item -ItemType Directory -Path (Split-Path -Parent $suite) | Out-Null
    Set-Content -LiteralPath $suite -Encoding ASCII -Value '$Root\src\class\serial', '"tests/host/serial-*.c"', 'check-padinf.ps1', 'test-uasfe.ps1', 'missing.py'
    Set-Content -LiteralPath (Join-Path $fixture "scripts/check-padinf.ps1") -Encoding ASCII -Value 'test-fixture.ps1'
    Set-Content -LiteralPath (Join-Path $fixture "scripts/test-uasfe.ps1") -Encoding ASCII -Value 'leaf.py'
    New-Item -ItemType Directory -Path (Join-Path $fixture "tests/host") | Out-Null
    Set-Content -LiteralPath (Join-Path $fixture "tests/host/leaf.py") -Encoding ASCII -Value 'src/basic/uas/rdcuasen.c'
    Report "the named INF check touches the suite" (Get-ReviewTouched $suite $fixture @("scripts/check-padinf.ps1"))
    Report "the nested UAS suite touches the suite" (Get-ReviewTouched $suite $fixture @("scripts/test-uasfe.ps1"))
    Report "a script named transitively in tests/host touches the suite" (Get-ReviewTouched $suite $fixture @("tests/host/leaf.py"))
    Report "a transitive script's source touches the suite" (Get-ReviewTouched $suite $fixture @("src/basic/uas/rdcuasen.c"))
    Report "a script token with no matching file leaves the suite untouched" (-not (Get-ReviewTouched $suite $fixture @("scripts/missing.py")))
    Report "the suite script itself touches the suite" (Get-ReviewTouched $suite $fixture @("scripts/test-fixture.ps1"))
    Report "shared test machinery touches the suite" (Get-ReviewTouched $suite $fixture @("scripts\altpar.ps1"))
    Report "a shared contract header touches the suite" (Get-ReviewTouched $suite $fixture @("src/include/rdcutypes.h"))
    Report "a shared source file touches the suite" (Get-ReviewTouched $suite $fixture @("src/common/rdcuclut.c"))
    Report "a named directory matches files below it ignoring case" (Get-ReviewTouched $suite $fixture @("SRC/class/Serial/sub/file.c"))
    Report "a wildcard token matches by its prefix" (Get-ReviewTouched $suite $fixture @("tests/host/serial-changed.c"))
    Report "unrelated paths leave the suite untouched" (-not (Get-ReviewTouched $suite $fixture @("src/class/video/file.c", "docs/altpar.ps1")))

    $rotation = Join-Path $fixture "out/review-rotation.txt"
    Report "an absent rotation file starts with MSVC" ((Select-ReviewRotation $rotation) -eq "msvc")
    Report "forcing Watcom leaves the last choice on disk" ((Select-ReviewRotation $rotation "ow") -eq "ow" -and
        (Get-Content -LiteralPath $rotation) -eq "msvc")
    Report "the next rotation uses Watcom" ((Select-ReviewRotation $rotation) -eq "ow")
    Report "the rotation returns to MSVC" ((Select-ReviewRotation $rotation) -eq "msvc" -and
        (Get-Content -LiteralPath $rotation) -eq "msvc")

    $ps = (Get-Process -Id $PID).Path
    $build = Join-Path $PSScriptRoot "build.ps1"
    $buildArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $build)
    $message = "build.ps1: RDCU_REVIEW is set; the gate does not run in review mode (unset it)"
    foreach ($option in @("-ShowPlan", "-ListSuites", "-SelfTest")) {
        $lines = @(& $ps @buildArgs $option)
        Report "the gate refuses $option before any step" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and $lines[0] -ceq $message)
    }
    $stepLog = Join-Path $fixture "step-1.log"
    $env:RDCU_REVIEW_WORKER = $null
    foreach ($step in @(-1, 1)) {
        $lines = @(& $ps @buildArgs -RunStep $step -StepLog $stepLog)
        Report "review settings without a marker refuse -RunStep $step" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and $lines[0] -ceq $message)
    }
    $env:RDCU_REVIEW_WORKER = [guid]::NewGuid().ToString("N")
    $marker = Join-Path $fixture "review-worker"
    [IO.File]::WriteAllText($marker, [guid]::NewGuid().ToString("N"))
    $lines = @(& $ps @buildArgs -RunStep 1 -StepLog $stepLog)
    Report "a mismatched worker marker is refused" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and $lines[0] -ceq $message)
    [IO.File]::WriteAllText($marker, $env:RDCU_REVIEW_WORKER)
    $lines = @(& $ps @buildArgs -RunStep 2147483647 -StepLog $stepLog)
    Report "a matching worker marker reaches step validation" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and
        $lines[0] -like "build.ps1: -RunStep 2147483647 is past the last step*")
    $env:RDCU_REVIEW_WORKER = $null

    $env:RDCU_REVIEW = $null
    $lines = @(& $ps @buildArgs -RunStep -1)
    Report "negative steps are refused with review off" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and
        $lines[0] -ceq "build.ps1: -RunStep must be nonnegative")
    $lines = @(& $ps @buildArgs -Review -SelfTest -ReviewCompiler msvc)
    Report "-Review refuses -SelfTest" ($LASTEXITCODE -eq 2 -and $lines.Count -eq 1 -and
        $lines[0] -like "build.ps1: -Review does not go with -SelfTest*")

    $gatePlan = @(& $ps @buildArgs -ShowPlan)
    Report "the gate plan is available" ($LASTEXITCODE -eq 0)
    $planNames = @($gatePlan | ForEach-Object {
        if ($_ -match '^\d+ P \[[^\]]*\] \d+ (.*)$') { $Matches[1] }
    })
    $listing = @(& $ps @buildArgs -ListSuites -Jobs 1)
    Report "the serial gate invocation list is available" ($LASTEXITCODE -eq 0)
    $seen = @{}
    foreach ($suiteScript in $SuiteLegs.Keys) {
        $tokens = $null
        $errors = $null
        $ast = [System.Management.Automation.Language.Parser]::ParseFile(
            (Join-Path $PSScriptRoot $suiteScript), [ref]$tokens, [ref]$errors)
        $compilerParam = @($ast.ParamBlock.Parameters | Where-Object { $_.Name.VariablePath.UserPath -eq "Compiler" })
        $defaults = @()
        if ($errors.Count -eq 0 -and $compilerParam.Count -eq 1 -and $compilerParam[0].StaticType -eq [string[]]) {
            $defaults = @($compilerParam[0].DefaultValue.SafeGetValue())
        }
        $legs = $SuiteLegs[$suiteScript]
        Report "$suiteScript has one table entry matching its ordered compiler default" (
            -not $seen.ContainsKey($suiteScript) -and $defaults.Count -gt 1 -and
            ($defaults -join ",") -ceq ($legs -join ",") -and
            @($legs | Sort-Object -Unique).Count -eq $legs.Count)
        $seen.Add($suiteScript, $true)
        $expectedNames = @($defaults | ForEach-Object { Get-SuiteLegName $suiteScript $_ })
        $baseName = $SuiteLegInfo[$suiteScript].Name
        $actualNames = @($planNames | Where-Object { $_ -ceq $baseName -or $_.StartsWith("$baseName (") })
        Report "$suiteScript has each leg once, in order, in the parallel plan" (
            ($actualNames -join "|") -ceq ($expectedNames -join "|"))
        $scriptPattern = [regex]::Escape($suiteScript)
        $actualLegs = @($listing | ForEach-Object {
            if ($_ -cmatch "^compiler: $scriptPattern (.+)$") { $Matches[1] }
        })
        $invocations = @($listing | Where-Object { $_ -ceq "suite: $suiteScript" })
        Report "$suiteScript gate invocations cover exactly the default compiler legs" (
            $invocations.Count -eq $defaults.Count -and ($actualLegs -join ",") -ceq ($defaults -join ","))
    }

    $plan = @(& $ps @buildArgs -ShowPlan -Review -ReviewCompiler ow -ReviewFiles "scripts/test-uasfe.ps1")
    Report "review plan reports the compiler and altered-copy modes" ($LASTEXITCODE -eq 0 -and
        $plan[0] -ceq "REVIEW MODE: one compiler (ow), altered copies for the touched classes only; this run is NOT the gate" -and
        ($plan -match 'host suite: serial \(ow\) \(ow, -NoMutants\)$') -and
        ($plan -match 'host suite: UAS \(ow\) \(ow, with altered copies\)$') -and
        $plan[-1] -ceq "REVIEW MODE: not the gate")
    foreach ($family in @("ow", "msvc")) {
        if ($family -ne "ow") {
            $plan = @(& $ps @buildArgs -ShowPlan -Review -ReviewCompiler $family -ReviewFiles "scripts/test-uasfe.ps1")
        }
        $reviewNames = @($plan | ForEach-Object {
            if ($_ -match '^\d+ P \[[^\]]*\] \d+ (.*) \((msvc|ow), [^)]*\)$') { $Matches[1] }
        })
        foreach ($suiteScript in $SuiteLegs.Keys) {
            $legs = $SuiteLegs[$suiteScript]
            $expected = @($legs | Where-Object {
                -not ($legs -like "$family*") -or $_ -like "$family*" -or $_ -notmatch '^(msvc|ow)'
            } | ForEach-Object { Get-SuiteLegName $suiteScript $_ })
            $baseName = $SuiteLegInfo[$suiteScript].Name
            $actual = @($reviewNames | Where-Object { $_.StartsWith("$baseName (") })
            Report "$suiteScript review plan keeps the $family and non-family legs" (
                ($actual -join "|") -ceq ($expected -join "|"))
        }
        # The worker rebuilds the filtered table from its environment. Probe
        # its native invocation at the same step number without compiling.
        $wdkStep = @($plan | Where-Object { $_ -match '^\d+ P .*host suite: MIDI \(wdk7\) ' })
        if ($wdkStep.Count -eq 1) {
            $env:RDCU_REVIEW = "1"
            $env:RDCU_REVIEW_COMPILER = $family
            $env:RDCU_REVIEW_WORKER = [IO.File]::ReadAllText($marker)
            $step = ($wdkStep[0] -split " ", 2)[0]
            $lines = @(& $ps @buildArgs -ListSuites -RunStep $step -StepLog $stepLog)
            Report "$family review worker uses the plan's MIDI WDK step number" (
                $LASTEXITCODE -eq 0 -and $lines -ccontains "compiler: test-midi.ps1 wdk7")
            $env:RDCU_REVIEW = $null
            $env:RDCU_REVIEW_WORKER = $null
        } else {
            Report "$family review worker probe has a MIDI WDK step" $false
        }
    }
} catch {
    Write-Host "FAIL: $_"
    $script:failures++
} finally {
    $env:RDCU_REVIEW = $savedReview
    $env:RDCU_REVIEW_COMPILER = $savedCompiler
    $env:RDCU_REVIEW_WORKER = $savedWorker
    if (Test-Path -LiteralPath $fixture) {
        $resolvedFixture = (Resolve-Path -LiteralPath $fixture).Path
        if ($resolvedFixture.StartsWith($temp.TrimEnd('\') + "\", [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $resolvedFixture -Recurse -Force
        }
    }
}
if ($script:failures -gt 0) { exit 1 }
exit 0
