# test-msbv.ps1 - the host test of RDCUMSBV.VXD's pure part (design record
# 0049, section 8, U2 and U3): src\basic\storage\rdcumsbp.c, the lines, the
# BIOS scan's record and its line, the INT 13h call's classification, the
# sampling of the hook's lines, the choice of the calls the blocking test
# holds and the watch of VMM's init state, by tests\host\rdcumsbt.c. Built
# with MSVC 6.0 (x86: /W4 /WX, as C with /Za, unoptimized and with /O2),
# with Open Watcom 2's wcl386 and, where RDCU_WDK71 names the WDK 7.1, with
# its amd64 compiler; run on the build host; then the altered copies of
# rdcumsbp.c, each of which must fail. The VxD itself (rdcumsbv.c) is read
# by no host test; scripts\build-msbv.ps1 builds it.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msbv.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no
# warning and passed and every altered copy was caught; 1 otherwise. Without
# WATCOM or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not
# run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\msbv-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Test = Join-Path $Root "tests\host\rdcumsbt.c"
$Units = @{ "rdcumsbp.c" = $Storage }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msbv.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msbv.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "line-room"; File = "rdcumsbp.c"; Old = "if (L->Len < RDCUMS_BP_LINE_MAX) {"; New = "if (L->Len < RDCUMS_BP_LINE_MAX + 8U) {" },
    @{ Name = "hex-zero-digits"; File = "rdcumsbp.c"; Old = "if (Digits == 0 || Digits > 8) {"; New = "if (Digits > 8) {" },
    @{ Name = "dec-nine-digits"; File = "rdcumsbp.c"; Old = "} while (V != 0 && n < 10);"; New = "} while (V != 0 && n < 9);" },
    @{ Name = "crc-poly"; File = "rdcumsbp.c"; Old = "0xEDB88320UL"; New = "0xEDB88321UL" },
    @{ Name = "crc-final"; File = "rdcumsbp.c"; Old = "return (c ^ 0xFFFFFFFFUL) & 0xFFFFFFFFUL;"; New = "return c & 0xFFFFFFFFUL;" },
    @{ Name = "geom-heads"; File = "rdcumsbp.c"; Old = "D->Heads = (Dh & 0xFFU) + 1U;"; New = "D->Heads = Dh & 0xFFU;" },
    @{ Name = "geom-cylinder-high"; File = "rdcumsbp.c"; Old = " | ((Cx & 0xC0U) << 2)) + 1U;"; New = ") + 1U;" },
    @{ Name = "info-short"; File = "rdcumsbp.c"; Old = "if (D->InfoSize >= 0x1AU) {"; New = "if (D->InfoSize != 0x7777U) {" },
    @{ Name = "info-bps-high"; File = "rdcumsbp.c"; Old = "D->BytesPerSector = (unsigned int)Buf[0x18] | ((unsigned int)Buf[0x19] << 8);"; New = "D->BytesPerSector = (unsigned int)Buf[0x18];" },
    @{ Name = "info-path-size"; File = "rdcumsbp.c"; Old = "if (D->InfoSize >= RDCUMS_BP_INFO_BYTES && Buf[0x1E]"; New = "if (Buf[0x1E]" },
    @{ Name = "info-path-key"; File = "rdcumsbp.c"; Old = "Buf[0x1E] == 0xDD && Buf[0x1F] == 0xBE"; New = "Buf[0x1E] == 0xDD" },
    @{ Name = "text-trail-kept"; File = "rdcumsbp.c"; Old = "            end = i + 1U;"; New = "            end = N;" },
    @{ Name = "text-odd-kept"; File = "rdcumsbp.c"; Old = "(c == 0 ? ' ' : '?')"; New = "(c == 0 ? ' ' : (int)c)" },
    @{ Name = "dos-past-z"; File = "rdcumsbp.c"; Old = "if (Drive >= 26U) {"; New = "if (Drive > 26U) {" },
    @{ Name = "dos-not-counted"; File = "rdcumsbp.c"; Old = "            Drives[i].Dos++;"; New = "" },
    @{ Name = "scan-letters-dash"; File = "rdcumsbp.c"; Old = "if (D->Letters == RDCUMS_BP_LETTERS_NONE) {"; New = "if (D->Letters == 1UL) {" },
    @{ Name = "scan-path-dash"; File = "rdcumsbp.c"; Old = "RdcuMsBpStr(L, D->Bus[0] != 0 ? D->Bus : ""-"");"; New = "RdcuMsBpStr(L, D->Bus);" },
    @{ Name = "packet-seek"; File = "rdcumsbp.c"; Old = " || Ah == 0x47U;"; New = ";" },
    @{ Name = "count-al-byte"; File = "rdcumsbp.c"; Old = "return Al & 0xFFU;"; New = "return Al;" },
    @{ Name = "harddisk-byte"; File = "rdcumsbp.c"; Old = "return (Dl & 0xFFU) >= 0x80U;"; New = "return Dl >= 0x80U;" },
    @{ Name = "sample-first"; File = "rdcumsbp.c"; Old = "if (S->Calls <= RDCUMS_BP_FIRST) {"; New = "if (S->Calls < RDCUMS_BP_FIRST) {" },
    @{ Name = "sample-window-kept"; File = "rdcumsbp.c"; Old = "        S->Window--;"; New = "" },
    @{ Name = "sample-every"; File = "rdcumsbp.c"; Old = "% RDCUMS_BP_EVERY == 0"; New = "% RDCUMS_BP_EVERY == 1" },
    @{ Name = "sample-writes"; File = "rdcumsbp.c"; Old = "} else if (Ah == 0x03U || Ah == 0x43U) {"; New = "} else if (Ah == 0x03U) {" },
    @{ Name = "block-busy"; File = "rdcumsbp.c"; Old = "if (B->Busy || (Dl & 0xFFU) != 0x80U) {"; New = "if ((Dl & 0xFFU) != 0x80U) {" },
    @{ Name = "block-crit"; File = "rdcumsbp.c"; Old = "        if (CritHeld) {"; New = "        if (CritHeld > 1) {" },
    @{ Name = "block-idle"; File = "rdcumsbp.c"; Old = "        if (!EventsRun) {"; New = "        if (EventsRun > 1) {" },
    @{ Name = "block-init-once"; File = "rdcumsbp.c"; Old = "        B->InitDone = 1;"; New = "" },
    @{ Name = "block-after-once"; File = "rdcumsbp.c"; Old = "        B->AfterDone = 1;"; New = "" },
    @{ Name = "block-thread-both"; File = "rdcumsbp.c"; Old = "            B->ThreadDone = 1;`r`n        }`r`n        return BpAct(RDCUMS_BP_ACT_BLOCK, RDCUMS_BP_SLOT_AFTER);"; New = "        }`r`n        return BpAct(RDCUMS_BP_ACT_BLOCK, RDCUMS_BP_SLOT_AFTER);" },
    @{ Name = "block-thread-once"; File = "rdcumsbp.c"; Old = "if (OtherThread && !B->ThreadDone) {"; New = "if (OtherThread) {" },
    @{ Name = "state-same-changed"; File = "rdcumsbp.c"; Old = "if (!S->Any || S->Last != Now) {"; New = "if (S != 0) {" },
    @{ Name = "state-reached-twice"; File = "rdcumsbp.c"; Old = "if (!S->Reached && Now >= "; New = "if (Now >= " },
    @{ Name = "sector-any-size"; File = "rdcumsbp.c"; Old = "|| D->BytesPerSector == 512U;"; New = "|| D->BytesPerSector != 0U;" },
    @{ Name = "sector-skip-unnamed"; File = "rdcumsbp.c"; Old = "RdcuMsBpStr(L, ""skip-bps"");"; New = "RdcuMsBpStr(L, ""none"");" },
    @{ Name = "reentry-depth-ignored"; File = "rdcumsbp.c"; Old = "return Depth == 1U && Reenter == 0;"; New = "return Depth != 0U && Reenter == 0;" },
    @{ Name = "reentry-interrupt-ignored"; File = "rdcumsbp.c"; Old = "return Depth == 1U && Reenter == 0;"; New = "return Depth == 1U && Reenter != 99UL;" },
    @{ Name = "pit-wrap-lost"; File = "rdcumsbp.c"; Old = "P->Ticks += (unsigned long)P->Last + (P->Max - Count) + 1UL;"; New = "P->Ticks += (unsigned long)P->Last;" },
    @{ Name = "pit-max-kept"; File = "rdcumsbp.c"; Old = "        P->Max = Count;`r`n    }`r`n    if (Count <= P->Last) {"; New = "    }`r`n    if (Count <= P->Last) {" },
    @{ Name = "spin-short"; File = "rdcumsbp.c"; Old = "return P->Ticks >= RDCUMS_BP_PIT_HZ / 1000UL * RDCUMS_BP_SPIN_MS;"; New = "return P->Ticks >= RDCUMS_BP_PIT_HZ / 1000UL * 100UL;" },
    @{ Name = "spin-timeouts-enough"; File = "rdcumsbp.c"; Old = "    return Events != 0 && !RearmFailed;"; New = "    return (Events != 0 || Timeouts != 0) && !RearmFailed;" },
    @{ Name = "hold-rearm-ignored"; File = "rdcumsbp.c"; Old = "    if (!Rearmed) {"; New = "    if (Rearmed > 1) {" },
    @{ Name = "hold-backstop-late"; File = "rdcumsbp.c"; Old = "if (SinceDeadlineMs >= RDCUMS_BP_BACKSTOP_MS) {"; New = "if (SinceDeadlineMs > RDCUMS_BP_BACKSTOP_MS) {" },
    @{ Name = "ret-write-read"; File = "rdcumsbp.c"; Old = "    if (Ah == 0x02U) {"; New = "    if (Ah == 0x02U || Ah == 0x03U) {" },
    @{ Name = "ret-flat-read"; File = "rdcumsbp.c"; Old = "    if (p == 0xFFFFFFFFUL) {"; New = "    if (p == 0x7UL) {" },
    @{ Name = "ret-zero-count"; File = "rdcumsbp.c"; Old = "    if (Count == 0) {`r`n        return 0;`r`n    }`r`n    if (Ah == 0x02U) {"; New = "    if (Count == 0xFFFFFFFFUL) {`r`n        return 0;`r`n    }`r`n    if (Ah == 0x02U) {" },
    @{ Name = "slot-not-marked"; File = "rdcumsbp.c"; Old = "            Used[i] = 1;"; New = "" },
    @{ Name = "spin-rearm-ignored"; File = "rdcumsbp.c"; Old = "    return Events != 0 && !RearmFailed;"; New = "    return Events != 0 && RearmFailed != 7;" },
    @{ Name = "ret-number-other"; File = "rdcumsbp.c"; Old = "    R->N[k] = N;"; New = "    R->N[k] = N + R->Lost + 16UL;" },
    @{ Name = "ret-get-unfreed"; File = "rdcumsbp.c"; Old = "    R->Used[K] = 0;"; New = "" },
    @{ Name = "ret-lost-uncounted"; File = "rdcumsbp.c"; Old = "        R->Lost++;"; New = "" },
    @{ Name = "tx-failed-never-signals"; File = "rdcumsbp.c"; Old = "    return T->Hold;"; New = "    return T->Hold > 1;" },
    @{ Name = "tx-failed-always-signals"; File = "rdcumsbp.c"; Old = "    return T->Hold;"; New = "    return T->Hold >= 0;" },
    @{ Name = "tx-enter-ignores-failure"; File = "rdcumsbp.c"; Old = "    return !T->RearmFailed;"; New = "    return T->RearmFailed != 7;" },
    @{ Name = "tx-failure-unrecorded"; File = "rdcumsbp.c"; Old = "    T->RearmFailed = 1;"; New = "" },
    @{ Name = "state-threshold"; File = "rdcumsbp.c"; Old = "Now >= RDCUMS_BP_SYSSTATE_VXDINITCOMPLETED"; New = "Now > RDCUMS_BP_SYSSTATE_VXDINITCOMPLETED" }
)
$Mutants += @(
    @{ Name = "ddt-offset-rdcums_bm_bytes"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_BYTES] = BpWord(P + 0);"; New = "B->Field[RDCUMS_BM_BYTES] = BpWord(P + 1 + 0);" },
    @{ Name = "ddt-offset-rdcums_bm_cluster"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_CLUSTER] = P[2];"; New = "B->Field[RDCUMS_BM_CLUSTER] = P[3];" },
    @{ Name = "ddt-offset-rdcums_bm_reserved"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_RESERVED] = BpWord(P + 3);"; New = "B->Field[RDCUMS_BM_RESERVED] = BpWord(P + 1 + 3);" },
    @{ Name = "ddt-offset-rdcums_bm_fats"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_FATS] = P[5];"; New = "B->Field[RDCUMS_BM_FATS] = P[6];" },
    @{ Name = "ddt-offset-rdcums_bm_root_entries"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_ROOT_ENTRIES] = BpWord(P + 6);"; New = "B->Field[RDCUMS_BM_ROOT_ENTRIES] = BpWord(P + 1 + 6);" },
    @{ Name = "ddt-offset-rdcums_bm_total16"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_TOTAL16] = BpWord(P + 8);"; New = "B->Field[RDCUMS_BM_TOTAL16] = BpWord(P + 1 + 8);" },
    @{ Name = "ddt-offset-rdcums_bm_media"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_MEDIA] = P[10];"; New = "B->Field[RDCUMS_BM_MEDIA] = P[11];" },
    @{ Name = "ddt-offset-rdcums_bm_fat16"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_FAT16] = BpWord(P + 11);"; New = "B->Field[RDCUMS_BM_FAT16] = BpWord(P + 1 + 11);" },
    @{ Name = "ddt-offset-rdcums_bm_spt"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_SPT] = BpWord(P + 13);"; New = "B->Field[RDCUMS_BM_SPT] = BpWord(P + 1 + 13);" },
    @{ Name = "ddt-offset-rdcums_bm_heads"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_HEADS] = BpWord(P + 15);"; New = "B->Field[RDCUMS_BM_HEADS] = BpWord(P + 1 + 15);" },
    @{ Name = "ddt-offset-rdcums_bm_hidden"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_HIDDEN] = BpLong(P + 17);"; New = "B->Field[RDCUMS_BM_HIDDEN] = BpLong(P + 1 + 17);" },
    @{ Name = "ddt-offset-rdcums_bm_total32"; File = "rdcumsbp.c"; Old = "B->Field[RDCUMS_BM_TOTAL32] = BpLong(P + 21);"; New = "B->Field[RDCUMS_BM_TOTAL32] = BpLong(P + 1 + 21);" },
    @{ Name = "ddt-fat32-absent"; File = "rdcumsbp.c"; Old = "B->Fat32Present = 0;"; New = "B->Fat32Present = 1;" },
    @{ Name = "ddt-eight"; File = "rdcumsbp.c"; Old = "Drives[k].BpbCount < RDCUMS_BM_DRIVES"; New = "Drives[k].BpbCount < RDCUMS_BM_DRIVES - 1U" },
    @{ Name = "ddt-overflow"; File = "rdcumsbp.c"; Old = "Drives[k].DosComplete = 0;"; New = "Drives[k].DosComplete = 1;" },
    @{ Name = "ddt-end"; File = "rdcumsbp.c"; Old = "if (Off == 0xFFFFU) {"; New = "if (Off == 0xFFFEU) {" },
    @{ Name = "ddt-bound"; File = "rdcumsbp.c"; Old = "n >= 26U"; New = "n >= 25U" },
    @{ Name = "ddt-loop"; File = "rdcumsbp.c"; Old = "seen[i] == addr"; New = "seen[i] == 0" },
    @{ Name = "ddt-unreadable"; File = "rdcumsbp.c"; Old = "!Read(Context, Seg, Off, t, sizeof(t))"; New = "(Read(Context, Seg, Off, t, sizeof(t)), 0)" },
    @{ Name = "ddt-global-incomplete"; File = "rdcumsbp.c"; Old = "Drives[i].DosComplete = 0;"; New = "Drives[i].DosComplete = 1;" },
    @{ Name = "ddt-complete"; File = "rdcumsbp.c"; Old = "Drives[i].DosComplete = 1;"; New = "Drives[i].DosComplete = 0;" },
    @{ Name = "answer-ah"; File = "rdcumsbp.c"; Old = "a->Ah = (Ax >> 8) & 0xFFU;"; New = "a->Ah = Ax & 0xFFU;" },
    @{ Name = "answer-bx"; File = "rdcumsbp.c"; Old = "a->Bx = Bx & 0xFFFFU;"; New = "a->Bx = (Bx + 1U) & 0xFFFFU;" },
    @{ Name = "answer-cx"; File = "rdcumsbp.c"; Old = "a->Cx = Cx & 0xFFFFU;"; New = "a->Cx = (Cx + 1U) & 0xFFFFU;" },
    @{ Name = "answer-dx"; File = "rdcumsbp.c"; Old = "a->Dx = Dx & 0xFFFFU;"; New = "a->Dx = (Dx + 1U) & 0xFFFFU;" },
    @{ Name = "answer-failed"; File = "rdcumsbp.c"; Old = "a->Failed = Failed != 0;"; New = "a->Failed = Failed == 0;" },
    @{ Name = "info-raw"; File = "rdcumsbp.c"; Old = "D->Info[i] = (unsigned char)(i < Bytes ? Buf[i] : 0);"; New = "D->Info[i] = (unsigned char)(i < Bytes ? (Buf[i] ^ 1U) : 0);" },
    @{ Name = "info-ah"; File = "rdcumsbp.c"; Old = "D->InfoAh = (Ax >> 8) & 0xFFU;"; New = "D->InfoAh = Ax & 0xFFU;" },
    @{ Name = "info-failure"; File = "rdcumsbp.c"; Old = "D->InfoFailed = Failed != 0 || Bytes < 2U;"; New = "D->InfoFailed = Failed == 0 || Bytes < 2U;" },
    @{ Name = "info-truncated"; File = "rdcumsbp.c"; Old = "D->InfoSize <= Bytes"; New = "D->InfoSize != 0" },
    @{ Name = "copy-bpb"; File = "rdcumsbp.c"; Old = "Out->Dos[i] = D->Bpb[i];"; New = "Out->Dos[i] = D->Bpb[0];" },
    @{ Name = "copy-cyls"; File = "rdcumsbp.c"; Old = "Out->Cyls = D->Cyls;"; New = "Out->Cyls = (D->Cyls) + 1U;" },
    @{ Name = "copy-sectorslow"; File = "rdcumsbp.c"; Old = "Out->SectorsLow = D->SectorsLow;"; New = "Out->SectorsLow = (D->SectorsLow) + 1U;" },
    @{ Name = "copy-sectorshigh"; File = "rdcumsbp.c"; Old = "Out->SectorsHigh = D->SectorsHigh;"; New = "Out->SectorsHigh = (D->SectorsHigh) + 1U;" },
    @{ Name = "copy-geom"; File = "rdcumsbp.c"; Old = "Out->Geom = D->GeomAnswer;"; New = "Out->Geom = D->TypeAnswer;" },
    @{ Name = "copy-type"; File = "rdcumsbp.c"; Old = "Out->Type = D->TypeAnswer;"; New = "Out->Type = D->GeomAnswer;" },
    @{ Name = "copy-ext"; File = "rdcumsbp.c"; Old = "Out->Ext = D->ExtAnswer;"; New = "Out->Ext = D->GeomAnswer;" },
    @{ Name = "copy-infoah"; File = "rdcumsbp.c"; Old = "Out->InfoAh = D->InfoAh;"; New = "Out->InfoAh = (D->InfoAh) + 1U;" },
    @{ Name = "copy-infofailed"; File = "rdcumsbp.c"; Old = "Out->InfoFailed = D->InfoFailed;"; New = "Out->InfoFailed = (D->InfoFailed) + 1U;" },
    @{ Name = "copy-number"; File = "rdcumsbp.c"; Old = "Out->Number = D->Number;"; New = "Out->Number = (D->Number) + 1U;" },
    @{ Name = "copy-has08"; File = "rdcumsbp.c"; Old = "Out->Has08 = D->GeomOk;"; New = "Out->Has08 = (D->GeomOk) + 1U;" },
    @{ Name = "copy-cylinders"; File = "rdcumsbp.c"; Old = "Out->Cylinders = D->Cyls;"; New = "Out->Cylinders = (D->Cyls) + 1U;" },
    @{ Name = "copy-hasedd"; File = "rdcumsbp.c"; Old = "Out->HasEdd = D->InfoOk && D->InfoSize >= 0x1AU;"; New = "Out->HasEdd = (D->InfoOk && D->InfoSize >= 0x1AU) + 1U;" },
    @{ Name = "copy-countlow"; File = "rdcumsbp.c"; Old = "Out->CountLow = D->SectorsLow;"; New = "Out->CountLow = (D->SectorsLow) + 1U;" },
    @{ Name = "copy-counthigh"; File = "rdcumsbp.c"; Old = "Out->CountHigh = D->SectorsHigh;"; New = "Out->CountHigh = (D->SectorsHigh) + 1U;" },
    @{ Name = "copy-bytespersector"; File = "rdcumsbp.c"; Old = "Out->BytesPerSector = D->BytesPerSector;"; New = "Out->BytesPerSector = (D->BytesPerSector) + 1U;" },
    @{ Name = "copy-complete"; File = "rdcumsbp.c"; Old = "Out->Complete = D->DosComplete;"; New = "Out->Complete = (D->DosComplete) + 1U;" },
    @{ Name = "copy-doscount"; File = "rdcumsbp.c"; Old = "Out->DosCount = D->BpbCount;"; New = "Out->DosCount = (D->BpbCount) + 1U;" }
)

$Mutants += @(
    @{ Name = "info-cap"; File = "rdcumsbp.c"; Old = "Bytes > RDCUMS_BP_INFO_BYTES"; New = "Bytes > 80U" },
    @{ Name = "ddt-invalid-drive"; File = "rdcumsbp.c"; Old = "t[5] >= 26U"; New = "t[5] > 26U" },
    @{ Name = "copy-bi-heads"; File = "rdcumsbp.c"; Old = "Out->Heads = D->Heads;`r`n    Out->Spt = D->Spt;`r`n    Out->SectorsLow"; New = "Out->Heads = D->Heads + 1U;`r`n    Out->Spt = D->Spt;`r`n    Out->SectorsLow" },
    @{ Name = "copy-bi-spt"; File = "rdcumsbp.c"; Old = "Out->Spt = D->Spt;`r`n    Out->SectorsLow"; New = "Out->Spt = D->Spt + 1U;`r`n    Out->SectorsLow" },
    @{ Name = "copy-bm-heads"; File = "rdcumsbp.c"; Old = "Out->Heads = D->Heads;`r`n    Out->Spt = D->Spt;`r`n    Out->HasEdd"; New = "Out->Heads = D->Heads + 1U;`r`n    Out->Spt = D->Spt;`r`n    Out->HasEdd" },
    @{ Name = "copy-bm-spt"; File = "rdcumsbp.c"; Old = "Out->Spt = D->Spt;`r`n    Out->HasEdd"; New = "Out->Spt = D->Spt + 1U;`r`n    Out->HasEdd" }
)


function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcumsbt.exe"
    $log = Join-Path $Dir "rdcumsbt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    $incs = @($Storage)
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    param([string]$Exe)
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-One (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumsbt: \d+ checks, 0 failures$")
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Units[$mu.File] $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-One $exe
            # Caught by a failed check, or by a fault (an exit code below 0).
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
