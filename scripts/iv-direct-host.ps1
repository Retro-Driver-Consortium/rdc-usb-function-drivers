# Compile the IOS entry points with a stub turn so both storage host suites
# can check how each explicit direct mode reaches the turn.
function Test-IvDirectModes {
    param([string]$Source, [string]$Out)
    $inline = [regex]::Match($Source, '(?s)\r\nstatic int IvInline\(void\)\r\n\{.*?\r\n\}')
    $direct = [regex]::Match($Source, '(?s)\r\nstatic int IvDirect\(ULONG Top\)\r\n\{.*?\r\n\}')
    if (-not $inline.Success -or -not $direct.Success) {
        Write-Host "IOS turn entry points: SOURCE CHECK FAILED"
        return $false
    }

    $dir = Join-Path $Out "iv-direct"
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $path = Join-Path $dir "iv-direct.c"
    $fixture = @"
typedef unsigned long ULONG;

static int calls;

static int IvTryTurn(int Raise, int Completion, ULONG Top)
{
    ++calls;
    if (Completion == 1) {
        return Raise == 0 && Top == 0;
    }
    return Completion == 0 && Top == 7 && Raise == EXPECT_RAISE;
}
$($inline.Value)
$($direct.Value)

int main(void)
{
    if (IvDirect(7) != EXPECT_DIRECT || calls != EXPECT_DIRECT) {
        return 1;
    }
    if (IvInline() != 1 || calls != EXPECT_DIRECT + 1) {
        return 2;
    }
    return 0;
}
"@
    [IO.File]::WriteAllText($path, ($fixture -replace '\r?\n', "`r`n") + "`r`n", [Text.Encoding]::ASCII)

    $passed = $true
    foreach ($mode in 0..2) {
        $exe = Join-Path $dir "mode-$mode.exe"
        $log = "$exe.build.log"
        $expected = [int]($mode -ne 0)
        $raise = [int]($mode -eq 2)
        Invoke-Quiet {
            Invoke-HostTestCl $exe /nologo /W4 /WX /MD /Za /Od "/DRDCU_IV_DIRECT=$mode" `
                "/DEXPECT_DIRECT=$expected" "/DEXPECT_RAISE=$raise" "/Fe$exe" "/Fo$exe.obj" $path *> $log
        }
        if ($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath $log -Pattern "warning" -Quiet)) {
            Get-Content -LiteralPath $log
            Write-Host "IOS Direct mode ${mode}: BUILD FAILED"
            $passed = $false
            continue
        }
        Invoke-SuiteTestImage $exe -RdcuBuildLog $log
        Write-Host "IOS Direct mode ${mode}: exit $LASTEXITCODE"
        if ($LASTEXITCODE -ne 0) { $passed = $false }
    }
    return $passed
}
