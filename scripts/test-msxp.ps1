# test-msxp.ps1 - the host tests of the UAS units on Windows 98 and ME
# (design record 0047, section 8; question 1054): tests\host\rdcumsxt.c, the
# storage unit core (src\basic\storage\rdcumsco.c) attached over a fake
# transport of the test's own on the fake host (tests\host\rdcuclfh.c, with
# rdcuclfw.c, and the fake lower edge rdcuclfl.c and rdcuclfb.c linked and
# never reached), with src\common's rdcuclut.c, rdcuclsx.c and rdcuscmd.c
# and the medium watch rdcumscw.c; tests\host\rdcuasmt.c, the UAS engine as
# the unit core's transport (src\basic\uas\rdcuasmu.c) over a fake engine of
# the test's own on the same fake host; and tests\host\rdcumsin.c, the
# names of the I/O Supervisor side (rdcumsib.h, rdcumsib.c, rdcumsip.c),
# built twice, without RDCUMS_IB_UAS and with it. Built with MSVC 6.0 (/W3
# /WX) and Open Watcom 2's wcl386 (-w3 -we), run on the build host; then the
# altered copies of rdcumsco.c's new lines and of rdcuasmu.c, each built
# into its test with MSVC 6.0, each of which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msxp.ps1
#       [-NoMutants] [-MutantSeconds <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Without WATCOM the Open Watcom leg is not run
# and the run says so. Each altered copy's test runs for at most
# -MutantSeconds (default 60); one still running then is stopped and counted
# TIMED OUT, not caught, and the run ends with 1. Exit 0 when every test
# built and passed and every altered copy was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [ValidateRange(1, 2147483)][int]$MutantSeconds = 60,
    [string]$Out = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "altpar.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\msxp-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Uas = Join-Path $Root "src\basic\uas"
$Common = Join-Path $Root "src\common"
$Adapt = Join-Path $Root "src\adapt"
$Inc = Join-Path $Root "src\include"
$Host_ = Join-Path $Root "tests\host"
$Fake = @("$Host_\rdcuclfh.c", "$Host_\rdcuclfw.c")
# Each test: its name, its own file, the units it links (file -> folder), its include folders and defines.
$Tests = @(
    @{ Name = "rdcumsxt"; Main = "$Host_\rdcumsxt.c"; Defs = @();
       Units = [ordered]@{ "rdcumsco.c" = $Storage; "rdcumscw.c" = $Storage; "rdcuclut.c" = $Common; "rdcuclsx.c" = $Common;
                           "rdcuscmd.c" = $Common; "rdcuclfh.c" = $Host_; "rdcuclfw.c" = $Host_; "rdcuclfb.c" = $Host_;
                           "rdcuclfl.c" = $Host_ };
       Incs = @($Storage, $Inc, $Common, $Host_, $Inc) },
    @{ Name = "rdcuasmt"; Main = "$Host_\rdcuasmt.c"; Defs = @();
       Units = [ordered]@{ "rdcuasmu.c" = $Uas; "rdcuclau.c" = $Adapt; "rdcuclut.c" = $Common;
                           "rdcuclfh.c" = $Host_; "rdcuclfw.c" = $Host_ };
       Incs = @($Uas, $Storage, $Inc, $Common, $Host_, $Adapt) },
    @{ Name = "rdcumsin"; Main = "$Host_\rdcumsin.c"; Defs = @();
       Units = [ordered]@{ "rdcumsib.c" = $Storage; "rdcumsip.c" = $Storage; "rdcuscmd.c" = $Common };
       Incs = @($Storage, $Inc, $Common, $Host_, $Inc) },
    @{ Name = "rdcumsiu"; Main = "$Host_\rdcumsin.c"; Defs = @("RDCUMS_IB_UAS");
       Units = [ordered]@{ "rdcumsib.c" = $Storage; "rdcumsip.c" = $Storage; "rdcuscmd.c" = $Common };
       Incs = @($Storage, $Inc, $Common, $Host_, $Inc) }
)

$ProbeTest = $Tests[0].Clone()
$ProbeTest.Name = "rdcumsro"
$ProbeTest.Defs = @("RDCUMS_READ_ONLY_PROBE")
$Tests += $ProbeTest

$PerfTest = $Tests[0].Clone()
$PerfTest.Name = "rdcumsperf"
$PerfTest.Defs = @("RDCU_IOS_INSTRUMENT", "RDCU_IOS_PERF", "RDCUMS_PERF_PROBE")
$Tests += $PerfTest

# The altered copies: a name, the test that must catch it, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "bot-refused-launch-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r = MscXfer(m, m->Out, m->Cbw, 31, 5000, &got, &m->NativeSent);'; New = "r = MscXfer(m, m->Out, m->Cbw, 31, 5000, &got, NULL);`r`n    m->NativeSent = TRUE;" },
    @{ Name = "bot-infers-launch-from-status"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r = MscXfer(m, m->Out, m->Cbw, 31, 5000, &got, &m->NativeSent);'; New = "r = MscXfer(m, m->Out, m->Cbw, 31, 5000, &got, NULL);`r`n    m->NativeSent = (BOOLEAN)(r != RDCUCL_E_NOMEM && r != RDCUCL_E_PARAM && r != RDCUCL_E_BUSY && r != RDCUCL_E_REFUSED);" },
    @{ Name = "cbi-refused-launch-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r = MscCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, ms, NULL, &m->NativeSent);'; New = "r = MscCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, ms, NULL, &m->NativeSent);`r`n    m->NativeSent = TRUE;" },
    @{ Name = "cbi-infers-launch-from-status"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r = MscCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, ms, NULL, &m->NativeSent);'; New = "r = MscCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, ms, NULL, &m->NativeSent);`r`n    m->NativeSent = (BOOLEAN)(r != RDCUCL_E_NOMEM && r != RDCUCL_E_PARAM && r != RDCUCL_E_BUSY && r != RDCUCL_E_REFUSED);" },
    @{ Name = "legacy-control-infers-launch-from-status"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (Submitted != NULL) {`r`n            *Submitted = TRUE;`r`n        }`r`n        s = RdcuClDevControl(m->Dev, setup, Data, Len, Ms, &got);"; New = "        s = RdcuClDevControl(m->Dev, setup, Data, Len, Ms, &got);`r`n        if (Submitted != NULL) {`r`n            *Submitted = (BOOLEAN)(s != RDCUCL_E_NOMEM);`r`n        }" },
    @{ Name = "native-no-data-write-restores-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        bits |= MSC_CB_MOVED;`r`n    }`r`n    return bits;"; New = "    }`r`n    return bits;" },
    @{ Name = "native-unsent-proof-dispatched"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "m->Proof.Flags = m->NativeSent ? proof : (RDCUST_NEVER_STARTED | (proof & RDCUST_HANDBACK));"; New = "m->Proof.Flags = proof;" },
    @{ Name = "native-unsent-grants-handback"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'm->NativeSent ? proof : (RDCUST_NEVER_STARTED | (proof & RDCUST_HANDBACK))'; New = 'm->NativeSent ? proof : (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)' },
    @{ Name = "uas-no-data-write-restores-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'if (Write && m->Proto != MSC_PROTO_VIRT &&'; New = 'if (Write && m->Proto != MSC_PROTO_UAS && m->Proto != MSC_PROTO_VIRT &&' },
    @{ Name = "non-out-write-has-data-phase"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r->Direction != SCSI_DIR_OUT || r->DataLength == 0'; New = 'r->Direction == SCSI_DIR_NONE || r->DataLength == 0' },
    @{ Name = "write-no-data-ignores-cdb"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'r->DataLength == 0 || UnitWriteNoDataCdb(Cdb, CdbLen)'; New = 'r->DataLength == 0 || (UnitWriteNoDataCdb(Cdb, CdbLen) && CdbLen == 0)' },
    @{ Name = "write-no-data-ignores-ndob"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x19)'; New = '(Cdb[1] & 0x18)' },
    @{ Name = "write-no-data-ignores-fmtdata"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Cdb[1] & 0x10) == 0'; New = 'Len < 2 || (Cdb[1] & 0x10) != 0' },
    @{ Name = "write-same10-ignores-unmap"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x18)'; New = '(Cdb[1] & 0x10)' },
    @{ Name = "write-same10-ignores-anchor"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x18)'; New = '(Cdb[1] & 0x08)' },
    @{ Name = "write-same16-ignores-unmap"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x19)'; New = '(Cdb[1] & 0x11)' },
    @{ Name = "write-same16-ignores-anchor"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x19)'; New = '(Cdb[1] & 0x09)' },
    @{ Name = "write-no-data-ignores-erase"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x2C:                       /* ERASE(10) */`r`n        return TRUE;"; New = '' },
    @{ Name = "write-no-data-ignores-sanitize"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x48:                       /* SANITIZE: OVERWRITE carries a parameter list */`r`n        return (BOOLEAN)(Len < 2 || (Cdb[1] & 0x1F) != 0x01);"; New = '' },
    @{ Name = "write-long10-ignores-wr-uncor"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x3F:                       /* WRITE LONG(10): WR_UNCOR */`r`n        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x40) != 0);"; New = '' },
    @{ Name = "write-long16-ignores-wr-uncor"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x9F:                       /* WRITE LONG(16): WR_UNCOR */`r`n        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x5F) == 0x51);"; New = '' },
    @{ Name = "write-long16-not-write-class"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x9F:                       /* SERVICE ACTION OUT(16) */`r`n        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x1F) == 0x11);  /* WRITE LONG(16) */"; New = '' },
    @{ Name = "sanitize-always-no-data"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x48:                       /* SANITIZE: OVERWRITE carries a parameter list */`r`n        return (BOOLEAN)(Len < 2 || (Cdb[1] & 0x1F) != 0x01);"; New = "    case 0x48:                       /* SANITIZE: OVERWRITE carries a parameter list */`r`n        return TRUE;" },
    @{ Name = "sanitize-overwrite-no-data"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(Cdb[1] & 0x1F) != 0x01'; New = '(Cdb[1] & 0x1F) != 0x00' },
    @{ Name = "format-short-cdb-requires-fmtdata-byte"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Cdb[1] & 0x10) == 0'; New = 'Len >= 2 && (Cdb[1] & 0x10) == 0' },
    @{ Name = "sanitize-short-cdb-reads-stale-action"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Cdb[1] & 0x1F) != 0x01'; New = '(Cdb[1] & 0x1F) != 0x01' },
    @{ Name = "xp-never-sent-ignores-busy"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = ' || st == RDCUMS_S_BUSY'; New = '' },
    @{ Name = "ata-ncq-out-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = ' || protocol == 12'; New = '' },
    @{ Name = "sanitize-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case 0x48:                       /* SANITIZE */`r`n    case SCSIOP_FORMAT_UNIT:"; New = '    case SCSIOP_FORMAT_UNIT:' },
    @{ Name = "xp-check-condition-ignores-engine-local"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'x->ScsiStatus == SCSIST_CHECK_CONDITION && (x->Proof.Flags & RDCUST_ENGINE_LOCAL) != 0'; New = 'x->ScsiStatus == SCSIST_CHECK_CONDITION' },
    @{ Name = "xp-aborted-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'st == RDCUMS_S_ABORTED || st == RDCUMS_S_REQUEST_FLUSHED ||'; New = 'st == RDCUMS_S_REQUEST_FLUSHED ||' },
    @{ Name = "xp-flushed-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'st == RDCUMS_S_ABORTED || st == RDCUMS_S_REQUEST_FLUSHED ||'; New = 'st == RDCUMS_S_ABORTED ||' },
    @{ Name = "mu-untimed-answer-loses-engine-local"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = " | RDCUST_HANDBACK |`r`n             RDCUST_ENGINE_LOCAL);"; New = ' | RDCUST_HANDBACK);' },
    @{ Name = "compare-and-write-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'case 0x89:'; New = 'case 0x88:' },
    @{ Name = "ata-pass-through-ignores-cdb-length"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Len >= 3 && (Cdb[2] & 0x08) != 0)'; New = '(Len >= 3 && (Cdb[2] & 0x08) != 0)' },
    @{ Name = "ata-pass-through-requires-t-dir-byte"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Len >= 3 && (Cdb[2] & 0x08) != 0)'; New = 'Len < 3 || (Cdb[2] & 0x08) != 0' },
    @{ Name = "ata-pass12-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'case 0xA1:'; New = 'case 0xA2:' },
    @{ Name = "ata-pass16-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'case 0x85:'; New = 'case 0x86:' },
    @{ Name = "ata-pio-out-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'protocol == 5 || protocol == 6'; New = 'protocol == 6' },
    @{ Name = "ata-dma-out-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'protocol == 6 || protocol == 11'; New = 'protocol == 11' },
    @{ Name = "ata-udma-out-clean"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'protocol == 6 || protocol == 11'; New = 'protocol == 6' },
    @{ Name = "ata-pass-through-ignores-t-dir"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'Len < 2 || (Len >= 3 && (Cdb[2] & 0x08) != 0)'; New = 'Len < 2' },
    @{ Name = "ata-pio-in-dirties"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'protocol == 5 || protocol == 6'; New = 'protocol == 4 || protocol == 5 || protocol == 6' },
    @{ Name = "uas-command-refusal-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'x->ScsiStatus == 0 || x->ScsiStatus == 0x08'; New = 'x->ScsiStatus == 0x08' },
    @{ Name = "mu-untimed-command-refusal-loses-proof"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(RDCUST_PROGRESS | RDCUST_UNCERTAIN | RDCUST_NEVER_STARTED | RDCUST_HANDBACK |`r`n             RDCUST_ENGINE_LOCAL);"; New = '(RDCUST_PROGRESS | RDCUST_UNCERTAIN);' },
    @{ Name = "mu-param-refusal-drops-proof"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "`r`n        if (s == RDCUCL_E_PARAM) {`r`n            Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;`r`n        }"; New = "" },
    @{ Name = "xp-invalid-request-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "st == RDCUMS_S_RESOURCE || st == RDCUMS_S_INVALID_REQUEST || st == RDCUMS_S_TIMEOUT"; New = "st == RDCUMS_S_RESOURCE || st == RDCUMS_S_TIMEOUT" },
    @{ Name = "native-proof-timed-only"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (native) {`r`n        proof = MscNativeProof"; New = "    if (native && m->NativeTimed) {`r`n        proof = MscNativeProof" },
    @{ Name = "bot-no-data-timed-only"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    m->NativeNoData = (BOOLEAN)(csw[12] == 1 && Moved == 0 &&`r`n        residue == Len && (Len == 0 || !m->IgnoreResidue));"; New = "    if (m->NativeTimed) {`r`n        m->NativeNoData = (BOOLEAN)(csw[12] == 1 && Moved == 0 &&`r`n            residue == Len && (Len == 0 || !m->IgnoreResidue));`r`n    }" },
    @{ Name = "mu-sync-alloc-error"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (memory == NULL) {`r`n        Cmd->Status = RDCUMS_S_RESOURCE;"; New = "    if (memory == NULL) {`r`n        if (Prefix != 0) {`r`n            Cmd->Status = RDCUMS_S_RESOURCE;`r`n        }" },
    @{ Name = "mu-alloc-drops-proof"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "        Cmd->Status = RDCUMS_S_RESOURCE;`r`n        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;`r`n        return NULL;"; New = "        Cmd->Status = RDCUMS_S_RESOURCE;`r`n        return NULL;" },
    @{ Name = "xp-never-sent-timed-only"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "if (XpNeverSent(x, moved)) {"; New = "if (x->Timed && XpNeverSent(x, moved)) {" },
    @{ Name = "native-unsent-counts-as-dispatched"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (!m->NativeSent) {`r`n            m->CmdBits &= (UCHAR)~MSC_CB_DISPATCHED;`r`n        }`r`n"; New = "" },
    @{ Name = "native-recovery-counts-as-sent"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    return MscCtl(m, Type, Req, Value, Index, Len, Data, Ms, Got, NULL);"; New = "    m->NativeSent = TRUE;`r`n    return MscCtl(m, Type, Req, Value, Index, Len, Data, Ms, Got, NULL);" },
    @{ Name = "bulk-in-over-length-succeeds"; Test = "rdcuasmt"; File = "rdcuclau.c"; Old = "status = RDCUCL_E_BABBLE;"; New = "status = RDCUCL_OK;" },
    @{ Name = "perf-bot-samples-without-urb"; Test = "rdcumsperf"; File = "rdcumsco.c"; Old = "if (trace.First != 0) {"; New = "if (trace.Start != 0) {" },
    @{ Name = "perf-bot-keeps-previous-attempt"; Test = "rdcumsperf"; File = "rdcumsco.c"; Old = "#ifdef RDCU_IOS_PERF`r`n    r->TraceEngineDone = 0;`r`n#endif"; New = "" },
    @{ Name = "perf-off-async-merges"; Test = "rdcumsperf"; File = "rdcumsco.c"; Old = "    if (r->TraceDisk != 0) {`r`n        UnitPerfMerge(r, x);`r`n    }"; New = "    UnitPerfMerge(r, x);" },
    @{ Name = "perf-off-sync-route"; Test = "rdcumsperf"; File = "rdcumsco.c"; Old = "    if (perf) {`r`n        MS_PERF_PROBE();"; New = "    {`r`n        MS_PERF_PROBE();" },
    @{ Name = "perf-suppresses-legacy-piece"; Test = "rdcumsperf"; File = "rdcumsco.c"; Old = "x.TraceDisk = r->TraceDisk;"; New = "x.TraceDisk = r->TraceDisk; x.TracePiece = r->TraceDisk != 0;" },
    @{ Name = "async-unit-ignores-reserve"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "s->XferCeiling != 0 && r->DataLength > s->XferCeiling"; New = "s->XferCeiling != 0 && r->DataLength > m->MaxXfer" },
    @{ Name = "pooled-bridge-hot-alloc"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "if (Prefix != 0 && Cmd->AsyncPrivate != NULL) {"; New = "if (Prefix != 0 && Cmd->AsyncPrivate != NULL && Cmd->PrivateContext == NULL) {" },
    @{ Name = "pooled-data-uses-second-buffer"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "bytes != 0 && !(pooled && Cmd->SharedData) ?"; New = "bytes != 0 ?" },
    @{ Name = "pooled-data-does-not-share"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "x.SharedData = (BOOLEAN)(r->AsyncPrivate != NULL);"; New = "x.SharedData = FALSE;" },
    @{ Name = "pooled-sense-aliases-write"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "sense.AsyncPrivate = r->AsyncPrivate;"; New = "sense.AsyncPrivate = r->AsyncPrivate; sense.SharedData = TRUE; sense.Data = r->Data;" },
    @{ Name = "pooled-refusal-leaks-lease"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "cmd.AsyncPrivate->Put(a, &cmd.Timing, FALSE);"; New = "(void)a;" },
    @{ Name = "pooled-bridge-dirty-tail"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = 'if (proved < cmd->DataLength) {'; New = 'if (proved == 0) {' },
    @{ Name = "pooled-bridge-trusts-error-count"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = 'cmd->Status == RDCUMS_S_SUCCESS ||'; New = 'cmd->Status != RDCUMS_S_TIMEOUT ||' },
    @{ Name = "pooled-bridge-trusts-non-good-scsi"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = 'cmd->ScsiStatus == UAS_SCSI_GOOD &&'; New = 'TRUE &&' },
    @{ Name = "pooled-bridge-preclears-read"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = '        RdcuClUtSet(memory, 0, Prefix + sizeof(MU_BLK) +'; New = "        if (Cmd->SharedData && Cmd->Direction == RDCUMS_DIR_IN) RdcuClUtSet(Cmd->Data, 0, bytes);`r`n        RdcuClUtSet(memory, 0, Prefix + sizeof(MU_BLK) +" },
    @{ Name = "pooled-bridge-bypasses-handback"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(req->Proof.Flags & RDCUST_HANDBACK) == 0));"; New = "(req->Proof.Flags & RDCUST_HANDBACK) == 0 && req->Length == 0));" },
    @{ Name = "pooled-sense-allocates"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "sense.AsyncPrivate = r->AsyncPrivate;"; New = "sense.AsyncPrivate = NULL;" },
    @{ Name = "mu-dirty-read-payload"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "Cmd->Direction == RDCUMS_DIR_OUT ? head : head + bytes"; New = "head" },
    @{ Name = "mu-clears-write-payload"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "Cmd->Direction == RDCUMS_DIR_OUT ? head : head + bytes"; New = "head + bytes" },
    @{ Name = "mu-large-over-cap"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(Prefix != 0 && bytes > mu->MaxXfer)"; New = "(Prefix != 0 && bytes > mu->MaxXfer + 1)" },
    @{ Name = "mu-large-write-truncated"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "MuCopyLarge(b->Req.Buffer, Cmd->Data, bytes, Cmd);"; New = "MuCopyLarge(b->Req.Buffer, Cmd->Data, bytes > 65536UL ? 65536UL : bytes, Cmd);" },
    @{ Name = "async-access-after-unlock"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    tok = RdcuClLock(m->Host);`r`n    if (r->Status == RDCUMS_S_SUCCESS) {`r`n        s->Accessed = 1;`r`n    }`r`n    s->CommandOwner = MSC_COMMAND_IDLE;`r`n    if (m->WorkerWaiting) {`r`n        m->WorkerTurnUntil = RdcuClClockMs() + MSC_WORK_TURN_MS;`r`n        RdcuClWakeWork(m->Host);`r`n    }`r`n    RdcuClUnlock(m->Host, tok);`r`n    r->Complete(r);"; New = "    tok = RdcuClLock(m->Host);`r`n    s->CommandOwner = MSC_COMMAND_IDLE;`r`n    if (m->WorkerWaiting) {`r`n        m->WorkerTurnUntil = RdcuClClockMs() + MSC_WORK_TURN_MS;`r`n        RdcuClWakeWork(m->Host);`r`n    }`r`n    RdcuClUnlock(m->Host, tok);`r`n    if (r->Status == RDCUMS_S_SUCCESS) {`r`n        s->Accessed = 1;`r`n    }`r`n    r->Complete(r);" },
    @{ Name = "async-access-outside-lock"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    tok = RdcuClLock(m->Host);`r`n    if (r->Status == RDCUMS_S_SUCCESS) {`r`n        s->Accessed = 1;`r`n    }`r`n    s->CommandOwner = MSC_COMMAND_IDLE;"; New = "    if (r->Status == RDCUMS_S_SUCCESS) {`r`n        s->Accessed = 1;`r`n    }`r`n    tok = RdcuClLock(m->Host);`r`n    s->CommandOwner = MSC_COMMAND_IDLE;" },
    @{ Name = "scoped-write-marked-replay-safe"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "op == SCSIOP_READ12 || op == SCSIOP_READ16) {"; New = "op == SCSIOP_READ12 || op == SCSIOP_READ16 || op == SCSIOP_WRITE10) {" },
    @{ Name = "xp-later-send-loses-proof"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = " |" + [Environment]::NewLine + "                ((m->Proof.Flags | x->Proof.Flags) & (RDCUST_UNCERTAIN | RDCUST_PROGRESS));"; New = ";" },
    @{ Name = "sense-counted-as-progress"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "(proof.Flags & RDCUST_PROGRESS);"; New = "(m->Proof.Flags & RDCUST_PROGRESS);" },
    @{ Name = "native-sense-loses-proof"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        m->Proof = proof;"; New = "        m->Proof.Flags &= RDCUST_HANDBACK;" },
    @{ Name = "native-sense-cutoff-replaces-check"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        m->ScopedStatus = status;"; New = "        (void)status;" },
    @{ Name = "bot-residue-hides-progress"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "csw[12] == 1 && Moved == 0 &&"; New = "csw[12] == 1 &&" },
    @{ Name = "qualification-stops-at-reset-attention"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (d.Key == SENSE_UNIT_ATTENTION && d.Asc == 0x29) {"; New = "        if (d.Key == SENSE_UNIT_ATTENTION && d.Asc == 0x29 && attempt != 0) {" },
    @{ Name = "async-disk-queued-on-worker"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if ((r->Flags & RDCUMS_RQ_ASYNC_DISK) != 0) {"; New = "    if ((r->Flags & RDCUMS_RQ_ASYNC_DISK) != 0 && m->Xport.Submit == NULL) {" },
    @{ Name = "async-steals-worker-turn"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'RDCUST_LEFT(RdcuClClockMs(), m->WorkerTurnUntil) > 0'; New = 'RDCUST_LEFT(RdcuClClockMs(), m->WorkerTurnUntil) > MSC_WORK_TURN_MS' },
    @{ Name = "worker-turn-never-expires"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = 'RDCUST_LEFT(RdcuClClockMs(), m->WorkerTurnUntil) > 0'; New = 'RDCUST_LEFT(RdcuClClockMs(), m->WorkerTurnUntil) > -1000000L' },
    @{ Name = "worker-drains-before-poll"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (Bounded) {"; New = "        if (Bounded && m->Xport.Submit == NULL) {" },
    @{ Name = "async-overlaps-attach"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (m->Attaching) {"; New = "    if (m->Attaching && !s->Standing) {" },
    @{ Name = "async-resource-collapsed-in-unit"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        r->Status = x->Status;"; New = "        r->Status = RDCUMS_S_ERROR;" },
    @{ Name = "async-allocation-mapped-to-media"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "Cmd->Status = RDCUMS_S_RESOURCE;"; New = "Cmd->Status = RDCUMS_S_ERROR;" },
    @{ Name = "async-withdrawal-mapped-to-aborted"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "            MuRefused(cmd, RDCUCL_E_BUSY);"; New = "            MuRefused(cmd, RDCUCL_E_TIMEOUT);" },
    @{ Name = "async-withdrawal-without-no-start"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(cmd->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK |`r`n                                RDCUST_PROGRESS | RDCUST_UNCERTAIN)) =="; New = "(cmd->Proof.Flags | RDCUST_NEVER_STARTED) !=" },
    @{ Name = "qualification-busy-mapped-to-removal"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (s == RDCUCL_E_BUSY && (Cmd->Timed || Cmd->ProbeGeneration != 0)) {"; New = "    if (s == RDCUCL_E_GONE && (Cmd->Timed || Cmd->ProbeGeneration != 0)) {" },
    @{ Name = "native-launch-stamped-before-lock"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    tok = RdcuClLock(m->Host);`r`n    now = m->Timing != NULL ? RdcuClClockMs() : 0;"; New = "    now = m->Timing != NULL ? RdcuClClockMs() : 0;`r`n    tok = RdcuClLock(m->Host);" },
    @{ Name = "scoped-active-cap-ignored"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        Inst->StageMs = r->Timing.ActiveMs;"; New = "        Inst->StageMs = MSC_STAGE_MS;" },
    @{ Name = "flush-gone-logged-as-error"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "RdcuClUtLog(st == MSC_NODEV ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,"; New = "RdcuClUtLog(RDCUCL_UT_ERR," },
    @{ Name = "flush-sets-immed"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "RdcuScmdSyncCache10(cdb, 0, 0, 0)"; New = "RdcuScmdSyncCache10(cdb, 1, 0, 0)" },
    @{ Name = "flush-unsupported-rejected"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "SyncNotKnown(sense, s->Msc->SenseLen, cdb, 10) ||"; New = "(SyncNotKnown(sense, s->Msc->SenseLen, cdb, 10) && key == 0) ||" },
    @{ Name = "flush-write-protected-rejected"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "key == SENSE_DATA_PROTECT && (code >> 8) == 0x27 &&"; New = "key == SENSE_DATA_PROTECT && (code >> 8) == 0 &&" },
    @{ Name = "flush-all-data-protect-ignored"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "key == SENSE_DATA_PROTECT && (code >> 8) == 0x27 &&`r`n            (code & 0xFF) <= 0x02 && !s->Dirty"; New = "key == SENSE_DATA_PROTECT" },
    @{ Name = "flush-dirty-ignored"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(code & 0xFF) <= 0x02 && !s->Dirty'; New = '(code & 0xFF) <= 0x02' },
    @{ Name = "flush-any-ascq-accepted"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = '(code & 0xFF) <= 0x02 && !s->Dirty'; New = '!s->Dirty' },
    @{ Name = "flush-dirty-not-set-split-write"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "            wasDirty = s->Dirty;`r`n            s->Dirty = 1;`r`n"; New = "            wasDirty = s->Dirty;`r`n" },
    @{ Name = "flush-dirty-not-set-pass-through"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    BOOLEAN write = UnitWriteClassCdb(Cdb, CdbLen);`r`n`r`n    if (write) {`r`n        wasDirty = s->Dirty;`r`n        s->Dirty = 1;`r`n    }`r`n"; New = "    BOOLEAN write = FALSE;`r`n" },
    @{ Name = "flush-dirty-not-set-quiet"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    BOOLEAN write = UnitWriteClassCdb(r->Cdb, r->CdbLength);`r`n`r`n    if (write) {`r`n        wasDirty = s->Dirty;`r`n        s->Dirty = 1;`r`n    }`r`n"; New = "    BOOLEAN write = FALSE;`r`n" },
    @{ Name = "flush-dirty-not-set-async"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "                r->AsyncWasDirty = s->Dirty;`r`n                s->Dirty = 1;`r`n"; New = "                r->AsyncWasDirty = s->Dirty;`r`n" },
    @{ Name = "flush-async-refusal-stays-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "return (BOOLEAN)(!Moved &&"; New = "return (BOOLEAN)(0 && !Moved &&" },
    @{ Name = "flush-async-refusal-ignores-proof"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    return (BOOLEAN)(!Moved &&`r`n        (x->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==`r`n            (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&`r`n"; New = "    return (BOOLEAN)(!Moved &&`r`n" },
    @{ Name = "flush-async-refusal-ignores-handback"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        (x->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==`r`n            (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&`r`n"; New = "        (x->Proof.Flags & RDCUST_NEVER_STARTED) != 0 &&`r`n" },
    @{ Name = "flush-async-refusal-ignores-movement"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    return (BOOLEAN)(!Moved &&`r`n        (x->Proof.Flags"; New = "    (void)Moved;`r`n    return (BOOLEAN)((x->Proof.Flags" },
    @{ Name = "flush-native-loses-proof-movement"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if ((proof & (RDCUST_PROGRESS | RDCUST_UNCERTAIN)) != 0) {`r`n            m->CmdBits |= MSC_CB_MOVED;`r`n        }`r`n"; New = "" },
    @{ Name = "flush-restore-accepts-short-current-sense"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "length >= 8 && (format == RDCU_SCMD_SENSE_FIXED"; New = "(format == RDCU_SCMD_SENSE_FIXED" },
    @{ Name = "flush-sync-refusal-stays-dispatched"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (XpNeverSent(x, moved)) {`r`n        m->CmdBits &= (UCHAR)~MSC_CB_DISPATCHED;`r`n    }`r`n"; New = "" },
    @{ Name = "flush-refusal-ignores-status"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    UCHAR st = (UCHAR)(x->Status & 0x3F);`r`n`r`n    return (BOOLEAN)(!Moved &&`r`n        (x->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==`r`n            (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&`r`n        (st == RDCUMS_S_RESOURCE || st == RDCUMS_S_INVALID_REQUEST || st == RDCUMS_S_TIMEOUT ||`r`n         st == RDCUMS_S_ABORTED || st == RDCUMS_S_REQUEST_FLUSHED || st == RDCUMS_S_BUSY ||`r`n         (st == RDCUMS_S_ERROR && (x->ScsiStatus == 0 || x->ScsiStatus == 0x08 ||`r`n          (x->ScsiStatus == SCSIST_CHECK_CONDITION && (x->Proof.Flags & RDCUST_ENGINE_LOCAL) != 0)))));"; New = "    return (BOOLEAN)(!Moved &&`r`n        (x->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==`r`n            (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));" },
    @{ Name = "flush-bot-ignores-partial-residue"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (csw[12] == 1 && residue < Len) {`r`n        m->CmdBits |= MSC_CB_MOVED;     /* the device says part of it was processed */`r`n    }`r`n"; New = "    if (csw[12] == 1 && residue < Len) {`r`n        residue = Len;`r`n    }`r`n" },
    @{ Name = "flush-prepare-skips-ejected-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        /* a write that reached the unit after the eject is flushed first */`r`n        return s->Dirty ? RdcuMsFlush(s) : RDCUCL_OK;"; New = "        return RDCUCL_OK;" },
    @{ Name = "flush-remove-skips-ejected-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (s->Ejected) {`r`n        return s->Dirty ? RdcuMsFlush(s) : RDCUCL_OK;`r`n    }`r`n    fl = RdcuMsFlush(s);"; New = "    if (s->Ejected) {`r`n        return RDCUCL_OK;`r`n    }`r`n    fl = RdcuMsFlush(s);" },
    @{ Name = "flush-sync-xport-loses-movement"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (moved) {`r`n        m->CmdBits |= MSC_CB_MOVED;`r`n    }"; New = "    if (moved) {`r`n    }" },
    @{ Name = "flush-async-sense-loses-movement"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        r->AsyncDataMoved = moved;"; New = "        r->AsyncDataMoved = 0;" },
    @{ Name = "flush-restore-ignores-sense-valid"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        (r->Status & RDCUMS_S_SENSE_VALID) != 0 &&`r`n        MscCurrentSense"; New = "        MscCurrentSense" },
    @{ Name = "flush-async-was-dirty-forgotten"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "                r->AsyncWasDirty = s->Dirty;`r`n"; New = "                r->AsyncWasDirty = 0;`r`n" },
    @{ Name = "flush-dirty-not-restored-on-refusal"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "sense.Asc == 0x27 && sense.Ascq <= 0x02) {`r`n        s->Dirty = WasDirty;"; New = "sense.Asc == 0x27 && sense.Ascq <= 0x02) {`r`n        s->Dirty = 1;" },
    @{ Name = "flush-bot-loses-raw-movement"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (Moved != 0) {`r`n        m->CmdBits |= MSC_CB_MOVED;     /* before the residue can hide it */`r`n    }`r`n"; New = "    if (Moved != 0) {`r`n        if (r == RDCUCL_OK && Got >= 13 && csw[12] == 1 && RdcuClUtGet32(csw + 8) == Len) {`r`n            Moved = 0;`r`n        } else {`r`n            m->CmdBits |= MSC_CB_MOVED;`r`n        }`r`n    }`r`n" },
    @{ Name = "flush-undispatched-write-stays-dirty"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if ((Bits & MSC_CB_DISPATCHED) == 0) {`r`n        s->Dirty = WasDirty;`r`n        return;`r`n    }`r`n"; New = "" },
    @{ Name = "flush-truncated-sense-treated-as-no-sense"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if ((d.Given & RDCU_SCMD_GIVEN_KEY) == 0) {`r`n        return FALSE;       /* truncated: no key to read, so no verdict */`r`n    }`r`n"; New = "" },
    @{ Name = "flush-dirty-not-cleared"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    if (st == MSC_OK) {`r`n        s->Dirty = 0;`r`n        return RDCUCL_OK;"; New = "    if (st == MSC_OK) {`r`n        return RDCUCL_OK;" },
    @{ Name = "flush-timeout-ignored"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (st != MSC_FAILED) {`r`n            break;`r`n        }`r`n        /* the sense data says why"; New = "        if (st != MSC_FAILED) {`r`n            st = MSC_OK;`r`n            break;`r`n        }`r`n        /* the sense data says why" },
    @{ Name = "xp-legacy-cap"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "m->Proto != MSC_PROTO_UAS && limit > MSC_CMD_MAX"; New = "limit > MSC_CMD_MAX" },
    @{ Name = "xp-mask"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    switch (x->Status & 0x3F) {"; New = "    switch (x->Status) {" },
    @{ Name = "xp-overrun"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case RDCUMS_XS_OVERRUN:`r`n        *Done"; New = "        *Done" },
    @{ Name = "xp-done-len"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        *Done = (x->Transferred < Len) ? x->Transferred : Len;`r`n        return MSC_OK;"; New = "        *Done = Len;`r`n        return MSC_OK;" },
    @{ Name = "xp-done-more"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        *Done = (x->Transferred < Len) ? x->Transferred : Len;`r`n        return MSC_OK;"; New = "        *Done = x->Transferred;`r`n        return MSC_OK;" },
    @{ Name = "xp-check-any"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        if (x->ScsiStatus != SCSIST_CHECK_CONDITION) {"; New = "        if (0) {" },
    @{ Name = "xp-sense-unkept"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "            m->SenseValid = 1;`r`n        }`r`n        return MSC_FAILED;"; New = "        }`r`n        return MSC_FAILED;" },
    @{ Name = "xp-sense-lun"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "            m->SenseLun = Lun;"; New = "            m->SenseLun = 0;" },
    @{ Name = "xp-sense-cap"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        n = (x->SenseLength < 18) ? x->SenseLength : 18;"; New = "        n = (x->SenseLength < 12) ? x->SenseLength : 12;" },
    @{ Name = "xp-gone-unmarked"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        (void)MscSeen(m, RDCUCL_E_GONE, FALSE);`r`n        return MSC_NODEV;"; New = "        return MSC_NODEV;" },
    @{ Name = "xp-gone-error"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        (void)MscSeen(m, RDCUCL_E_GONE, FALSE);`r`n        return MSC_NODEV;"; New = "        return MSC_ERROR;" },
    @{ Name = "xp-kept-unmarked"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        (void)MscSeen(m, RDCUCL_E_KEPT, FALSE);`r`n        return MSC_KEPT;"; New = "        return MSC_KEPT;" },
    @{ Name = "xp-default-ok"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        return MSC_KEPT;`r`n    default:`r`n        return MSC_ERROR;`r`n    }`r`n}"; New = "        return MSC_KEPT;`r`n    default:`r`n        return MSC_OK;`r`n    }`r`n}" },
    @{ Name = "xp-unit"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    x->Unit = Lun;"; New = "    x->Unit = 0;" },
    @{ Name = "xp-timeout"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    x->TimeoutMs = m->StageMs;"; New = "    x->TimeoutMs = 0;" },
    @{ Name = "xp-data-always"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    x->Data = (Len != 0) ? Data : NULL;"; New = "    x->Data = Data;" },
    @{ Name = "xp-dir-always"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    x->Direction = (UCHAR)(Len != 0 ? Dir : SCSI_DIR_NONE);"; New = "    x->Direction = (UCHAR)(Dir != 0 ? SCSI_DIR_IN : Dir);" },
    @{ Name = "xp-case-missing"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    case MSC_PROTO_UAS:`r`n        st = XpCommand(m, Lun, cdb, CdbLen, Dir, Len, Data, Done);`r`n        break;`r`n"; New = "" },
    @{ Name = "ov-units"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "Xport->Units > RDCUMS_XPORT_UNITS ||"; New = "Xport->Units > RDCUMS_XPORT_UNITS + 1 ||" },
    @{ Name = "ov-maxxfer"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        Xport->MaxXfer == 0) {"; New = "        0) {" },
    @{ Name = "ov-maxlun"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    m->MaxLun = (UCHAR)(Xport->Units != 0 ? Xport->Units - 1 : 0);"; New = "    m->MaxLun = 0;" },
    @{ Name = "ov-maxxfer-own"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    m->MaxXfer = Xport->MaxXfer;"; New = "    m->MaxXfer = 0x10000;" },
    @{ Name = "ov-gone-ok"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "        MscAttachLun(m, lun);`r`n    }`r`n    tok = RdcuClLock(Host);`r`n    r = m->Kept ? RDCUCL_E_FAILED : m->Gone ? RDCUCL_E_GONE : RDCUCL_OK;"; New = "        MscAttachLun(m, lun);`r`n    }`r`n    tok = RdcuClLock(Host);`r`n    r = RDCUCL_OK;" },
    @{ Name = "ov-probe-one"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "    for (lun = 0; lun < Xport->Units && !MscOff(m); lun++) {"; New = "    for (lun = 0; lun < Xport->Units && lun < 1; lun++) {" },
    @{ Name = "qualification-skip-first-retry"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "{ 0, 1000, 5000, 15000, 30000, 60000 }"; New = "{ 0, 5000, 5000, 15000, 30000, 60000 }" },
    @{ Name = "qualification-ignore-capacity"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "return (low == s->LastLbaLow && high == s->LastLbaHigh &&"; New = "return ((low == s->LastLbaLow || s->Standing) && high == s->LastLbaHigh &&" },
    @{ Name = "qualification-cbi-reset-status"; Test = "rdcumsxt"; File = "rdcumsco.c"; Old = "(got != 2 || m->Cbw[48] != 0 || m->Cbw[49] != 0)) {"; New = "(got != 2 || m->Cbw[48] != 0)) {" },
    @{ Name = "mu-mask"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    ULONG st = RDCUUAS_SRB_STATUS(b->Req.SrbStatus);"; New = "    ULONG st = b->Req.SrbStatus;" },
    @{ Name = "mu-kept"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(st == RDCUUAS_SRB_KEPT) ? RDCUMS_S_KEPT : st"; New = "st" },
    @{ Name = "mu-sense-cap"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(b->Req.SenseLength < MU_SENSE) ? b->Req.SenseLength : MU_SENSE"; New = "(b->Req.SenseLength < 16UL) ? b->Req.SenseLength : 16UL" },
    @{ Name = "mu-lun"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    b->Req.Lun = mu->Lun[Cmd->Unit];"; New = "    b->Req.Lun = Cmd->Unit;" },
    @{ Name = "mu-out"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(Cmd->Direction == RDCUMS_DIR_OUT) ? UAS_DIR_OUT : UAS_DIR_IN"; New = "UAS_DIR_IN" },
    @{ Name = "mu-none"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "        b->Req.Direction = UAS_DIR_NONE;"; New = "        b->Req.Direction = UAS_DIR_IN;" },
    @{ Name = "mu-round"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    b->Req.TimeoutS = Cmd->TimeoutMs / 1000UL + ((Cmd->TimeoutMs % 1000UL) != 0 ? 1UL : 0UL);"; New = "    b->Req.TimeoutS = Cmd->TimeoutMs / 1000UL;" },
    @{ Name = "mu-past-hold"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    b->Req.Sense = b->Sense;"; New = "    b->Req.Flags |= RDCUUAS_RF_PAST_HOLD;`r`n    b->Req.Sense = b->Sense;" },
    @{ Name = "mu-room"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    b->Req.SenseRoom = MU_SENSE;"; New = "    b->Req.SenseRoom = 16;" },
    @{ Name = "mu-attribute"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    b->Req.Attribute = UAS_TASK_SIMPLE;"; New = "    b->Req.Attribute = UAS_TASK_ORDERED;" },
    @{ Name = "mu-leave-late"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    s = RdcuUasSubmit(inst, &b->Req);`r`n    mu->Leave(mu->Fe);"; New = "    s = RdcuUasSubmit(inst, &b->Req);`r`n    if (s != RDCUCL_OK) {`r`n        mu->Leave(mu->Fe);`r`n    }" },
    @{ Name = "mu-no-abandon"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "            b->State = MU_ABANDONED;`r`n            RdcuClUnlock(mu->Host, tok);`r`n            Cmd->Status = (UCHAR)(Cmd->ProbeGeneration"; New = "            RdcuClUnlock(mu->Host, tok);`r`n            Cmd->Status = (UCHAR)(Cmd->ProbeGeneration" },
    @{ Name = "mu-abandon-leak"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (b->State == MU_ABANDONED) {`r`n        RdcuClUnlock(host, tok);`r`n        MuFreeCompleted(b, b);`r`n        return;"; New = "    if (b->State == MU_ABANDONED) {`r`n        RdcuClUnlock(host, tok);`r`n        return;" },
    @{ Name = "mu-kept-bounce-freed"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (b->Req.Buffer != (PVOID)(b + 1) ||`r`n        RDCUUAS_SRB_STATUS(b->Req.SrbStatus) != RDCUUAS_SRB_KEPT) {"; New = "    if (1) {" },
    @{ Name = "mu-timed-kept"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "            Cmd->Status = RDCUMS_S_ISOLATED;"; New = "            Cmd->Status = RDCUMS_S_KEPT;" },
    @{ Name = "mu-scoped-ms-rounded"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "        b->Req.Timing = Cmd->Timing;"; New = "        b->Req.Timing = Cmd->Timing;`r`n        b->Req.Timing.ActiveMs = b->Req.TimeoutS * 1000UL;" },
    @{ Name = "mu-late-proof-dropped"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "            b->Req.Timing.Handback(b->Req.Timing.Context, proof);"; New = "            b->Req.Timing.Handback(b->Req.Timing.Context, 0);" },
    @{ Name = "mu-done-by-wait"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "        if (b->State == MU_DONE) {`r`n            RdcuClUnlock(mu->Host, tok);"; New = "        if (w == RDCUCL_WAIT_SIGNALLED) {`r`n            RdcuClUnlock(mu->Host, tok);" },
    @{ Name = "mu-no-engine"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (inst == NULL) {`r`n        RdcuClMemFree(b);"; New = "    if (0) {`r`n        RdcuClMemFree(b);" },
    @{ Name = "mu-gone-map"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "(s == RDCUCL_E_GONE) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_INVALID_REQUEST"; New = "RDCUMS_S_INVALID_REQUEST" },
    @{ Name = "mu-unit-bound"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    if (Cmd->Unit >= mu->Count ||"; New = "    if (Cmd->Unit > mu->Count ||" },
    @{ Name = "mu-cdb-zero"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "Cmd->CdbLength == 0 || Cmd->CdbLength > RDCUUAS_CDB_MAX"; New = "Cmd->CdbLength > RDCUUAS_CDB_MAX" },
    @{ Name = "mu-maxxfer"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    Xport->MaxXfer = Info->MaxTransfer;"; New = "    Xport->MaxXfer = 0x10000;" },
    @{ Name = "mu-timeout-gives-up"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "        if (w == RDCUCL_WAIT_CANCELLED) {"; New = "        if (w != RDCUCL_WAIT_SIGNALLED) {" },
    @{ Name = "mu-untimed-write-proof-lost"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = " else {`r`n        Cmd->Proof.Flags |= b->Req.Proof.Flags &`r`n            (RDCUST_PROGRESS | RDCUST_UNCERTAIN | RDCUST_NEVER_STARTED | RDCUST_HANDBACK |`r`n             RDCUST_ENGINE_LOCAL);`r`n    }"; New = "" },
    @{ Name = "mu-answer-moved"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    Cmd->Transferred = b->Req.Transferred;"; New = "    Cmd->Transferred = b->Req.Length;" },
    @{ Name = "mu-scsi"; Test = "rdcuasmt"; File = "rdcuasmu.c"; Old = "    Cmd->ScsiStatus = (UCHAR)b->Req.ScsiStatus;"; New = "    Cmd->ScsiStatus = 0;" }
)

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msxp.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msxp.ps1: no MSVC 6.0 at $m"; exit 1 }

function Invoke-Quiet {
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}
function Build-One {
    # One test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param($T, [string]$Dir, [string]$Tool, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$($T.Name).exe"
    $log = Join-Path $Dir "$($T.Name).build.log"
    $obj = Join-Path $Dir $T.Name
    New-Item -ItemType Directory -Force -Path $obj | Out-Null
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($T.Main)
    foreach ($u in $T.Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $T.Units[$u] $u) }
    }
    if ($Tool -eq "ow") {
        $d = @($T.Defs | ForEach-Object { "-d$_" })
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @d @($T.Incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$obj\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $d = @($T.Defs | ForEach-Object { "/D$_" })
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W3 /WX @d @($T.Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$obj\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W3 /WX @d @($T.Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$obj\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}
function Run-One {
    # The test's exit code and output lines, stopped after $Seconds (TimedOut).
    param([string]$Exe, [int]$Seconds)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    Assert-HostTestManifest $Exe
    $psi.FileName = $Exe
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    try {
        $so = $p.StandardOutput.ReadToEndAsync()
        $se = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit($Seconds * 1000)) {
            try { $p.Kill() } catch { }
            if (-not $p.WaitForExit(30000)) { throw "$Exe did not end within 30 s of its kill" }
            return @{ Code = -1; Text = @(); TimedOut = $true }
        }
        $p.WaitForExit()
        $text = @(($so.Result + $se.Result) -split "`r?`n" | Where-Object { $_ -ne "" })
        return @{ Code = $p.ExitCode; Text = $text; TimedOut = $false }
    } finally {
        $p.Dispose()
    }
}
function Run-Leg {
    param([string]$Name, [string]$Tool)
    $ok = $true
    foreach ($t in $Tests) {
        $exe = Build-One $t (Join-Path $Out $Name) $Tool
        if ($exe -eq "") { Write-Host "$Name $($t.Name): BUILD FAILED"; $ok = $false; continue }
        $r = Run-One $exe 300
        if ($r.TimedOut) { Write-Host "$Name $($t.Name): TIMED OUT"; $ok = $false; continue }
        $fails = @($r.Text | Where-Object { $_ -match "^FAIL" })
        $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
        foreach ($f in $fails) { Write-Host "   $f" }
        Write-Host "$Name $($t.Name): exit $($r.Code), $last"
        if ($r.Code -ne 0 -or $last -notmatch "(^| )\d+ checks, 0 failures$") { $ok = $false }
    }
    return $ok
}

$oldPath = $env:PATH
$oldInc = $env:INCLUDE
$oldLib = $env:LIB
$bad = $false
try {
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    if (-not (Run-Leg "msvc6" "msvc6")) { $bad = $true }
    if ($env:WATCOM) {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$oldPath"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = ""
        if (-not (Run-Leg "ow" "ow")) { $bad = $true }
    } else {
        Write-Host "ow: WATCOM not set, the Open Watcom leg not run"
    }
    if (-not $NoMutants) {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        $caught = 0
        $timedOut = @()
        foreach ($x in $Mutants) {
            $t = @($Tests | Where-Object { $_.Name -eq $x.Test })[0]
            $src = Join-Path $t.Units[$x.File] $x.File
            $text = [System.IO.File]::ReadAllText($src)
            $at = $text.IndexOf($x.Old)
            if ($at -lt 0 -or $text.IndexOf($x.Old, $at + 1) -ge 0) { Write-Host "mutant $($x.Name): its fragment is not found once"; $bad = $true; continue }
            $dir = Join-Path $Out "mutant\$($x.Name)"
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $x.File), $text.Substring(0, $at) + $x.New + $text.Substring($at + $x.Old.Length))
            $exe = Build-One $t $dir "msvc6" $dir
            if ($exe -eq "") { Write-Host "mutant $($x.Name): caught (does not build)"; $caught++; continue }
            $r = Run-One $exe $MutantSeconds
            if ($r.TimedOut) { Write-Host "mutant $($x.Name): TIMED OUT"; $timedOut += $x.Name; continue }
            if ($r.Code -ne 0) { $caught++; Write-Host "mutant $($x.Name): caught" } else { Write-Host "mutant $($x.Name): NOT CAUGHT"; $bad = $true }
        }
        Write-Host ("altered copies: {0} of {1} caught" -f $caught, $Mutants.Count)
        if ($timedOut.Count -ne 0) { Write-Host "  timed out: $($timedOut -join ', ')"; $bad = $true }
    }
} finally {
    $env:PATH = $oldPath
    $env:INCLUDE = $oldInc
    $env:LIB = $oldLib
}
if ($bad) { exit 1 }
exit 0
