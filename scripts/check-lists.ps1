# check-lists.ps1 - roadmap and provenance checks, and status lint.
#
# Three things are kept from going stale:
#
# 0. The two roadmap files. The roadmap is two files: docs/roadmap.md, release 1
#    (with its final section "Superseded"), and docs/roadmap-release-2.md, every
#    task of release 2 or later. Together they hold every task number once: a
#    task is "- [ ] N.M" or "- [x] N.M" (a superseded one "- N.M" in the section
#    "Superseded"), and the numbers of each phase run from 1 (from 1 in phase 0
#    too) to the last of scripts/roadmap-last.txt, which lists each phase with
#    its last task number (a task added at the end of a phase, or a phase added,
#    is written there in the same change) without a gap. A number twice or
#    missing, a phase or a last task gone, or a task past the last, fails. A
#    reading still owed is a task of its own, "- [ ] N.M-R", at most one for a
#    number, in the file that holds N.M; it is not a task number, and a ticked
#    one is not counted in the ticked list.
# 1. The ticked list. The two files mark a finished task "- [x] N.M". Every
#    sentence in the two roadmap files and AGENTS.md of the form "Tasks a, b and c are
#    ticked" (a list of two or more, or "No task is ticked yet") must name
#    exactly those tasks, in numeric order, joined "a, b and c". A sentence
#    whose "are ticked" is followed by more words ("... are ticked on recorded
#    emulator readings") speaks of a part of them and is left alone. -Check (the
#    default) reports a stale sentence with what it should read and exits 1;
#    -Fix rewrites it in place and keeps the CRLF line ends. No "begun" list is
#    written (it cannot be derived), but a sentence "Tasks ... are begun" or
#    "Begun tasks include ..." that names a ticked task is reported by -Check.
# The default check also runs check-provenance.ps1, whose pin scan reads only
# tracked files. The default check and -Lint require a Git work tree.
#
# 2. The status lint (-Lint). A line that calls a question open ("Adopted for
#    the work, open to the maintainers", "Stays the maintainers'", "proposed,
#    not decided") is reported when it is in the same line as, or in the entry
#    of, an Open question that the roadmap marks decided (a line of its entry
#    holds "Decided" or "Answered"); and a "(proposed; roadmap question N)" in
#    any Markdown file is reported when question N is so marked. Text inside
#    double quotes is skipped. Warnings only, exit 0, unless -Strict, which
#    exits 1 when there is one.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check-lists.ps1
#       [-Root <Git work tree>] [-Check | -Fix | -Lint [-Strict] | -SelfTest]
#
# The in-memory cases run on every invocation, before anything is read; if
# one gives the wrong answer nothing is checked and the exit is 1. -SelfTest
# runs those cases and checks the provenance integration in a scratch tree.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [string]$Root = "",
    [switch]$Check,
    [switch]$Fix,
    [switch]$Lint,
    [switch]$Strict,
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
if ($Root -eq "") { $Root = Join-Path $PSScriptRoot ".." }

$Roadmap = "docs/roadmap.md"
$Roadmap2 = "docs/roadmap-release-2.md"
$SummaryFiles = @($Roadmap, $Roadmap2, "AGENTS.md")
$Num = '\d+(?:\.\d+)+'
$List = "$Num(?:, $Num)*(?: and $Num)?"
# "are ticked" must end the sentence: a list qualified ("... are ticked on recorded
# readings", on the same line or the next) speaks of a part of the ticked tasks.
$Item = "(?:$Num to $Num|$Num)"
$Items = "$Item(?:, $Item)*(?: and $Item)?"
$TickedRe = New-Object System.Text.RegularExpressions.Regex(("(?<![A-Za-z])(Tasks|tasks) ($Items) are ticked(?=[.;:!?)]|\s*\z)|(?<![A-Za-z])No task is ticked yet").Replace(' ', '\s+'))
$BegunRe = New-Object System.Text.RegularExpressions.Regex("(?<![A-Za-z])(?:[Tt]asks ($Items) are begun|Begun tasks include ($Items))")
$DoneRe = New-Object System.Text.RegularExpressions.Regex("(?m)^- \[[xX]\] ($Num)(?![\d.]|-R)")
$TaskRe = New-Object System.Text.RegularExpressions.Regex('^- \[[ xX]\] (\d+\.\d+)(-R)?(?![\d.])')
$SupersededRe = New-Object System.Text.RegularExpressions.Regex('^- (\d+\.\d+)(?![\d.-])')
$Phrases = @("Adopted for the work, open to the maintainers", "Stays the maintainers'", "proposed, not decided")
$ReferenceRe = New-Object System.Text.RegularExpressions.Regex('\(proposed; roadmap question (\d+)\)')
$MarkRe = New-Object System.Text.RegularExpressions.Regex("Decided|Answered")

function Get-Key {
    param([string]$Task)
    $p = $Task.Split(".")
    return ($p | ForEach-Object { "{0:D9}" -f [int]$_ }) -join "."
}

function Get-Ticked {
    # The tasks the roadmap ticks, in numeric order, once each.
    param([string]$Text)
    $seen = @{}
    foreach ($m in $DoneRe.Matches($Text)) { $seen[$m.Groups[1].Value] = $true }
    return @($seen.Keys | Sort-Object { Get-Key $_ })
}

function Get-NumberFaults {
    # Strings, one for each fault in the task numbers of the roadmap files,
    # @{ path = text }: a number twice, a gap in a phase's numbers, a reading
    # task "N.M-R" with no N.M in its file or a second one for a number.
    # $Last is @{ phase = last task number } from scripts/roadmap-last.txt.
    param([hashtable]$Files, [hashtable]$Last)
    $where = @{}
    $reads = @{}
    $out = New-Object System.Collections.Generic.List[string]
    foreach ($rel in ($Files.Keys | Sort-Object)) {
        $section = ""
        $i = 0
        foreach ($raw in $Files[$rel].Split("`n")) {
            $i++
            $line = $raw.TrimEnd("`r")
            if ($line.StartsWith("## ")) { $section = $line }
            $m = $TaskRe.Match($line)
            $isRead = $false
            if ($m.Success) {
                $isRead = $m.Groups[2].Success
            } elseif ($section -eq "## Superseded") {
                $m = $SupersededRe.Match($line)
            }
            if (-not $m.Success) { continue }
            $n = $m.Groups[1].Value
            if ($isRead) {
                if ($reads.ContainsKey($n)) { $out.Add("${rel}:${i}: reading task ${n}-R twice (also $($reads[$n]))") }
                else { $reads[$n] = "${rel}:${i}" }
            } elseif ($where.ContainsKey($n)) {
                $out.Add("${rel}:${i}: task $n twice (also $($where[$n]))")
            } else {
                $where[$n] = "${rel}:${i}"
            }
        }
    }
    foreach ($n in $reads.Keys) {
        if (-not $where.ContainsKey($n)) { $out.Add("$($reads[$n]): reading task ${n}-R has no task $n") }
        elseif (($where[$n] -split ":")[0] -ne ($reads[$n] -split ":")[0]) { $out.Add("$($reads[$n]): reading task ${n}-R is not in the file of task $n ($($where[$n]))") }
    }
    $top = @{}
    foreach ($n in $where.Keys) {
        $p = $n.Split(".")
        $ph = [int]$p[0]
        if (-not $top.ContainsKey($ph) -or $top[$ph] -lt [int]$p[1]) { $top[$ph] = [int]$p[1] }
    }
    foreach ($ph in ($top.Keys | Sort-Object)) {
        if (-not $Last.ContainsKey($ph)) { $out.Add("phase $ph has tasks and is not in roadmap-last.txt") }
        elseif ($top[$ph] -gt $Last[$ph]) { $out.Add("task $ph.$($top[$ph]) is past the last task of phase $ph ($ph.$($Last[$ph])) in roadmap-last.txt") }
    }
    foreach ($ph in ($Last.Keys | Sort-Object)) {
        for ($k = 1; $k -le $Last[$ph]; $k++) {
            if (-not $where.ContainsKey("$ph.$k")) { $out.Add("task $ph.$k is in no roadmap file") }
        }
    }
    return @($out)
}

function Read-Last {
    # @{ phase = last task number } from the text of scripts/roadmap-last.txt:
    # "phase last" on a line, # comments and blank lines skipped.
    param([string]$Text)
    $last = @{}
    foreach ($raw in $Text.Split("`n")) {
        $line = $raw.TrimEnd("`r").Trim()
        if ($line -eq "" -or $line.StartsWith("#")) { continue }
        if ($line -notmatch '^(\d+) (\d+)$') { throw "roadmap-last.txt: cannot read the line `"$line`"" }
        $last[[int]$Matches[1]] = [int]$Matches[2]
    }
    return $last
}

function Join-Tasks {
    param([string[]]$Tasks)
    if ($Tasks.Count -lt 2) { return ($Tasks -join "") }
    return (($Tasks[0..($Tasks.Count - 2)]) -join ", ") + " and " + $Tasks[$Tasks.Count - 1]
}

function Update-Sentences {
    # @{ Text; Faults } : every ticked-list sentence made to name $Tasks; each
    # fault is @{ Line; Found; Wanted }.
    param([string]$Text, [string[]]$Tasks)
    $wanted = Join-Tasks $Tasks
    $faults = New-Object System.Collections.Generic.List[object]
    $ev = {
        param($m)
        $line = ($Text.Substring(0, $m.Index).Split("`n")).Count
        if ($m.Groups[2].Success -and $m.Groups[2].Value -eq $wanted) { return $m.Value }
        $lead = if ($m.Groups[1].Success) { $m.Groups[1].Value } else { "Tasks" }
        $said = "$lead $wanted are ticked"
        $faults.Add(@{ Line = $line; Found = $m.Value; Wanted = $said })
        return $said
    }.GetNewClosure()
    $new = $TickedRe.Replace($Text, [System.Text.RegularExpressions.MatchEvaluator]$ev)
    return @{ Text = $new; Faults = $faults.ToArray() }
}

function Test-Names {
    param([string]$Task, [string]$Listing)
    foreach ($part in ($Listing -split ", | and ")) {
        if ($part.Contains(" to ")) {
            $b = $part -split " to "
            if ((Get-Key $b[0]) -le (Get-Key $Task) -and (Get-Key $Task) -le (Get-Key $b[1])) { return $true }
        } elseif ($part -eq $Task) { return $true }
    }
    return $false
}

function Get-BegunFaults {
    # Each begun list that names ticked tasks, as @{ Line; Tasks }.
    param([string]$Text, [string[]]$Tasks)
    $out = @()
    foreach ($m in $BegunRe.Matches($Text)) {
        $listing = if ($m.Groups[1].Success) { $m.Groups[1].Value } else { $m.Groups[2].Value }
        $gone = @($Tasks | Where-Object { Test-Names $_ $listing })
        if ($gone.Count -gt 0) {
            $out += @{ Line = ($Text.Substring(0, $m.Index).Split("`n")).Count; Tasks = $gone }
        }
    }
    return $out
}

function Hide-Quoted {
    # The text with every span inside double quotes, line ends included, blanked;
    # the line ends and the columns are kept. A quote after a backslash is no delimiter,
    # inside a span or outside one.
    param([string]$Text)
    return [regex]::Replace($Text, '\\.|"(?:[^"\\]|\\.)*"', { param($m) if ($m.Value.StartsWith('"')) { [regex]::Replace($m.Value, '[^\r\n]', " ") } else { $m.Value } })
}

function Get-Entries {
    # @{ n = @(line numbers) }, and the lines of each, for the Open questions.
    param([string]$Text)
    $found = @{}
    $cur = $null
    $inside = $false
    $i = 0
    foreach ($raw in $Text.Split("`n")) {
        $i++
        $line = $raw.TrimEnd("`r")
        if ($line.StartsWith("## ")) {
            $inside = ($line -eq "## Open questions")
            $cur = $null
        } elseif ($inside) {
            if ($line -match '^(\d+)\. ') {
                $cur = [int]$Matches[1]
                if (-not $found.ContainsKey($cur)) { $found[$cur] = @{} }
            }
            if ($null -ne $cur) { $found[$cur][$i] = $line }
        }
    }
    return $found
}

function Get-LintFindings {
    # Sorted "file:line: what" strings from the roadmap's text and the other
    # documents' @{ path = text }.
    param([string]$RoadmapText, [hashtable]$Others)
    $out = New-Object System.Collections.Generic.List[string]
    $RoadmapText = Hide-Quoted $RoadmapText
    $found = Get-Entries $RoadmapText
    $decided = @{}
    $inEntry = @{}
    foreach ($n in $found.Keys) {
        foreach ($i in $found[$n].Keys) {
            $inEntry[$i] = $n
            if ($MarkRe.IsMatch($found[$n][$i])) { $decided[$n] = $true }
        }
    }
    $i = 0
    foreach ($raw in $RoadmapText.Split("`n")) {
        $i++
        $line = $raw.TrimEnd("`r")
        foreach ($p in $Phrases) {
            if (-not $line.Contains($p)) { continue }
            if ($inEntry.ContainsKey($i) -and $decided.ContainsKey($inEntry[$i])) {
                $out.Add(("{0}|{1:D6}|{2}" -f $Roadmap, $i, "$p, in the entry of question $($inEntry[$i]), which is marked decided"))
            } elseif ($MarkRe.IsMatch($line)) {
                $out.Add(("{0}|{1:D6}|{2}" -f $Roadmap, $i, "$p, in a line marked decided"))
            }
        }
    }
    $docs = @{}
    foreach ($k in $Others.Keys) { $docs[$k] = Hide-Quoted $Others[$k] }
    $docs[$Roadmap] = $RoadmapText
    foreach ($rel in $docs.Keys) {
        $i = 0
        foreach ($raw in $docs[$rel].Split("`n")) {
            $i++
            foreach ($m in $ReferenceRe.Matches($raw.TrimEnd("`r"))) {
                if ($decided.ContainsKey([int]$m.Groups[1].Value)) {
                    $out.Add(("{0}|{1:D6}|{2}" -f $rel, $i, "$($m.Value), but question $($m.Groups[1].Value) is marked decided"))
                }
            }
        }
    }
    return @($out | Sort-Object -Unique | ForEach-Object { $p = $_.Split("|", 3); "{0}:{1}: {2}" -f $p[0], [int]$p[1], $p[2] })
}

# A check whose failure path has not run proves nothing by passing, so its
# cases run on every invocation; they cost milliseconds.
$script:cases = 0
function Assert-SelfTest {
    param([string]$What, [bool]$Condition)
    $script:cases++
    if (-not $Condition) {
        Write-Host "ERROR: lists check self-test failed: $What"
        Write-Host "The check is broken, so a clean run would prove nothing."
        exit 1
    }
}

$cr = "`r`n"
$road = "# R${cr}${cr}- [x] 0.1 a${cr}- [ ] 0.2 b${cr}- [x] 0.10 c${cr}- [x] 0.9 d${cr}- [X] 2.1 e${cr}Text - [x] 5.5 no${cr}  - [x] 6.6 no${cr}"
$tasks = @(Get-Ticked $road)
Assert-SelfTest "ticked tasks in numeric order, once" (($tasks -join " ") -eq "0.1 0.9 0.10 2.1")
Assert-SelfTest "a task ticked mid-line or indented is not counted" (($tasks -notcontains "5.5") -and ($tasks -notcontains "6.6"))
Assert-SelfTest "the list joined" ((Join-Tasks $tasks) -eq "0.1, 0.9, 0.10 and 2.1")
Assert-SelfTest "two joined with and" ((Join-Tasks @("1.1", "2.2")) -eq "1.1 and 2.2")
$good = "A. Tasks 0.1, 0.9, 0.10 and 2.1 are ticked. B$cr"
$r = Update-Sentences $good $tasks
Assert-SelfTest "a right sentence is left" (($r.Text -eq $good) -and ($r.Faults.Count -eq 0))
$right = "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked"
# each: the text, the sentence found, the text as it must be written
$altered = [ordered]@{
    "a task missing"                = @("Tasks 0.1, 0.9 and 0.10 are ticked.", "Tasks 0.1, 0.9 and 0.10 are ticked", "$right.")
    "a task too many"               = @("Tasks 0.1, 0.2, 0.9, 0.10 and 2.1 are ticked.", "Tasks 0.1, 0.2, 0.9, 0.10 and 2.1 are ticked", "$right.")
    "a wrong order"                 = @("Tasks 0.1, 0.10, 0.9 and 2.1 are ticked.", "Tasks 0.1, 0.10, 0.9 and 2.1 are ticked", "$right.")
    "a comma where and belongs"     = @("Tasks 0.1, 0.9, 0.10, 2.1 are ticked.", "Tasks 0.1, 0.9, 0.10, 2.1 are ticked", "$right.")
    "a lower-case sentence"         = @("x; tasks 0.1 and 0.9 are ticked.", "tasks 0.1 and 0.9 are ticked", "x; tasks 0.1, 0.9, 0.10 and 2.1 are ticked.")
    "a sentence before a semicolon" = @("Tasks 0.1 and 2.1 are ticked; more.", "Tasks 0.1 and 2.1 are ticked", "$right; more.")
    "a range in the list"           = @("Tasks 0.1 to 0.9, 0.10 and 2.1 are ticked.", "Tasks 0.1 to 0.9, 0.10 and 2.1 are ticked", "$right.")
    "a wrapped list"                = @("Tasks 0.1 and${cr}2.1 are ticked.", "Tasks 0.1 and${cr}2.1 are ticked", "$right.")
    "no task is ticked yet"         = @("No task is ticked yet; a task begun.", "No task is ticked yet", "$right; a task begun.")
}
foreach ($what in $altered.Keys) {
    $a = $altered[$what]
    $r = Update-Sentences $a[0] $tasks
    $again = Update-Sentences $r.Text $tasks
    Assert-SelfTest "$what is caught, with the sentence found and the one wanted, and fixed as written" (($r.Text -eq $a[2]) -and ($r.Faults.Count -eq 1) -and ($r.Faults[0].Line -eq 1) -and ($r.Faults[0].Found -eq $a[1]) -and $a[2].Contains($r.Faults[0].Wanted) -and ($again.Faults.Count -eq 0))
}
$r = Update-Sentences "a${cr}Tasks 0.1 and 2.1 are ticked.${cr}b${cr}" $tasks
Assert-SelfTest "the CRLF kept" ($r.Text -eq "a${cr}Tasks 0.1, 0.9, 0.10 and 2.1 are ticked.${cr}b${cr}")
Assert-SelfTest "the line reported" ($r.Faults[0].Line -eq 2)
$left = [ordered]@{
    "a qualifier on the next line" = "Tasks 0.1 and 2.1 are ticked${cr}on readings."
    "a qualifier after a tab" = "Tasks 0.1 and 2.1 are ticked`ton readings."
    "a qualified list"      = "Tasks 0.1 and 2.1 are ticked on readings."
    "a task ticked in prose" = "task 0.1 is ticked."
    "a list with a bracket" = "Tasks 0.1 and 2.1 are ticked (x)."
}
foreach ($what in $left.Keys) {
    $r = Update-Sentences $left[$what] $tasks
    Assert-SelfTest "$what is left" (($r.Text -eq $left[$what]) -and ($r.Faults.Count -eq 0))
}
$last = Read-Last "# c${cr}1 4${cr}${cr}2 2${cr}"
Assert-SelfTest "the last task of each phase read" (($last.Count -eq 2) -and ($last[1] -eq 4) -and ($last[2] -eq 2))
$r1 = "## Phase 1${cr}- [x] 1.1 a${cr}- [ ] 1.1-R b${cr}- [ ] 1.2 c${cr}## Superseded${cr}- 1.4 d${cr}  - 9.9 no${cr}"
$r2 = "## Phase 1${cr}- [ ] 1.3 e${cr}- [ ] 2.1 f${cr}- [x] 2.2 g${cr}"
Assert-SelfTest "the two files hold every number once" (@(Get-NumberFaults @{ "a.md" = $r1; "b.md" = $r2 } $last).Count -eq 0)
Assert-SelfTest "a reading task is no task number and is not ticked" ((@(Get-Ticked "- [x] 4.2-R a${cr}- [x] 4.3 b${cr}") -join " ") -eq "4.3")
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = ($r2 + "- [ ] 1.2 again${cr}") } $last)
Assert-SelfTest "a number twice" (($got.Count -eq 1) -and $got[0].StartsWith("b.md:5: task 1.2 twice (also a.md:4)"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = "## Phase 1${cr}- [ ] 1.3 e${cr}- [ ] 2.1 f${cr}" } $last)
Assert-SelfTest "a number missing, the last of a phase" (($got.Count -eq 1) -and ($got[0] -eq "task 2.2 is in no roadmap file"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = "- [ ] 1.3 e${cr}" } $last)
Assert-SelfTest "a whole phase gone" (($got.Count -eq 2) -and ($got -contains "task 2.1 is in no roadmap file") -and ($got -contains "task 2.2 is in no roadmap file"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = "- [ ] 2.1 f${cr}- [ ] 2.2 g${cr}" } $last)
Assert-SelfTest "a number missing in the middle of a phase" (($got.Count -eq 1) -and ($got[0] -eq "task 1.3 is in no roadmap file"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = ($r2 + "- [ ] 2.3 h${cr}") } $last)
Assert-SelfTest "a task past the last of its phase" (($got.Count -eq 1) -and $got[0].StartsWith("task 2.3 is past the last task of phase 2 (2.2)"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = ($r2 + "- [ ] 3.1 h${cr}") } $last)
Assert-SelfTest "a phase not in the list" (($got.Count -eq 1) -and $got[0].StartsWith("phase 3 has tasks and is not in roadmap-last.txt"))
$got = @(Get-NumberFaults @{ "a.md" = ($r1 + "- [ ] 1.2-R x${cr}"); "b.md" = $r2 } $last)
Assert-SelfTest "a reading task for a number, once" ($got.Count -eq 0)
$got = @(Get-NumberFaults @{ "a.md" = ($r1 + "- [ ] 1.1-R x${cr}"); "b.md" = $r2 } $last)
Assert-SelfTest "a second reading task for a number" (($got.Count -eq 1) -and $got[0].Contains("reading task 1.1-R twice"))
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = ($r2 + "- [ ] 1.9-R x${cr}") } $last)
Assert-SelfTest "a reading task with no task" ($got -contains "b.md:5: reading task 1.9-R has no task 1.9")
$got = @(Get-NumberFaults @{ "a.md" = $r1; "b.md" = ($r2 + "- [ ] 1.2-R x${cr}") } $last)
Assert-SelfTest "a reading task in another file than its task" (($got.Count -eq 1) -and $got[0].Contains("is not in the file of task 1.2"))
$got = @(Get-NumberFaults @{ "a.md" = ("## Phase 0${cr}- [ ] 0.2 x${cr}"); "b.md" = ("## Phase 0${cr}- [ ] 0.1 x${cr}- [ ] 0.1 y${cr}") } (Read-Last "0 2"))
Assert-SelfTest "phase 0 counts from 1" (($got.Count -eq 1) -and $got[0].Contains("task 0.1 twice"))
$b = @(Get-BegunFaults "x Tasks 0.5 to 0.9 and 3.1 are begun." $tasks)
Assert-SelfTest "a begun list naming a ticked task" (($b.Count -eq 1) -and ($b[0].Line -eq 1) -and ($b[0].Tasks -join " ") -eq "0.9")
$b = @(Get-BegunFaults "Begun tasks include 2.1, 3.4 and 6.1," $tasks)
Assert-SelfTest "a begun list in the other form" (($b.Count -eq 1) -and ($b[0].Tasks -join " ") -eq "2.1")
$b = @(Get-BegunFaults "Begun tasks include 2.1 to 2.3." @("2.2"))
Assert-SelfTest "a begun list in the other form with a range" (($b.Count -eq 1) -and ($b[0].Line -eq 1) -and ($b[0].Tasks -join " ") -eq "2.2")
Assert-SelfTest "a begun list clear of them" (@(Get-BegunFaults "Tasks 0.2 to 0.8 and 3.1 are begun." $tasks).Count -eq 0)
$q = "## Open questions${cr}${cr}1. **One.** Answered: `"x`".${cr}" +
     "   - Adopted for the work, open to the maintainers: (a).${cr}" +
     "2. **Two.** Open.${cr}   - Adopted for the work, open to the maintainers: (b).${cr}" +
     "3. **Three.** Stays the maintainers' call; Decided: yes.${cr}" +
     "4. **Four.** Open; proposed, not decided.${cr}" +
     "5. **Five.** Open; `"Adopted for the work, open to the maintainers`" quoted; Answered in part.${cr}" +
     "6. **Six.** Open. (proposed; roadmap question 1)${cr}" +
     "## Next${cr}7. Decided; proposed, not decided.${cr}"
$got = @(Get-LintFindings $q @{})
Assert-SelfTest "a phrase in a decided entry" ($got -contains "docs/roadmap.md:4: Adopted for the work, open to the maintainers, in the entry of question 1, which is marked decided")
Assert-SelfTest "a phrase in an open entry is left" (-not ($got | Where-Object { $_ -match "^docs/roadmap.md:(6|8):" }))
Assert-SelfTest "a phrase beside Decided" (@($got | Where-Object { $_ -match "^docs/roadmap.md:7:" }).Count -ge 1)
Assert-SelfTest "a quoted phrase is skipped" (-not ($got | Where-Object { $_ -match "^docs/roadmap.md:9:" }))
Assert-SelfTest "a phrase beside Decided outside the questions" (@($got | Where-Object { $_ -match "^docs/roadmap.md:12:" }).Count -eq 1)
Assert-SelfTest "a reference to a decided question" (@($got | Where-Object { $_ -match "^docs/roadmap.md:10:" }).Count -eq 1)
$got = @(Get-LintFindings $q @{ "docs/d.md" = "(proposed; roadmap question 3)" })
Assert-SelfTest "a reference in another file" (@($got | Where-Object { $_ -match "^docs/d.md:1:" }).Count -eq 1)
$qq = "## Open questions${cr}${cr}1. **One.** Open; the maintainers' `"Decided`" is quoted.${cr}   - proposed, not decided; (proposed; roadmap question 1)${cr}"
Assert-SelfTest "a quoted Decided does not decide an entry" (@(Get-LintFindings $qq @{ "d.md" = "(proposed; roadmap question 1)" }).Count -eq 0)
$qm = "## Open questions${cr}${cr}1. **One.** Open; he said `"first${cr}Decided: yes${cr}last`" and stopped.${cr}   - proposed, not decided; (proposed; roadmap question 1)${cr}"
Assert-SelfTest "a quoted Decided over several lines does not decide an entry" (@(Get-LintFindings $qm @{ "d.md" = "(proposed; roadmap question 1)" }).Count -eq 0)
$qp = "## Open questions${cr}${cr}1. **One.** Answered; `"Stays the maintainers' call, see${cr}(proposed; roadmap question 1)`" quoted.${cr}"
Assert-SelfTest "a phrase and a reference quoted over several lines are skipped" (@(Get-LintFindings $qp @{ "d.md" = "`"x${cr}(proposed; roadmap question 1)`"" }).Count -eq 0)
$qe = "## Open questions${cr}${cr}1. **One.** Open; `"first \`"Decided\`" last`" said.${cr}   - proposed, not decided; (proposed; roadmap question 1)${cr}"
Assert-SelfTest "a quote escaped inside a quotation does not end it" (@(Get-LintFindings $qe @{ "d.md" = "(proposed; roadmap question 1)" }).Count -eq 0)
$qs = "## Open questions${cr}${cr}1. **One.** Open; \`"Decided\`" is no quotation, but `"Answered`" is.${cr}   - proposed, not decided.${cr}"
Assert-SelfTest "an escaped quote outside a quotation opens none" ((@(Get-LintFindings $qs @{}) -join "|").StartsWith("docs/roadmap.md:4:"))
$got = @(Get-LintFindings $q @{ "d.md" = "(proposed; roadmap question 2)" })
Assert-SelfTest "a reference to an open question is left" (-not ($got | Where-Object { $_ -match "^d.md:" }))

if ($SelfTest) {
    $PS = (Get-Process -Id $PID).Path
    $temp = (Resolve-Path -LiteralPath ([System.IO.Path]::GetTempPath())).Path
    $scratch = Join-Path $temp ("rdcu-lists-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $scratch | Out-Null
    try {
        $oldCeiling = $env:GIT_CEILING_DIRECTORIES
        try {
            $env:GIT_CEILING_DIRECTORIES = $temp
            $nonGitOutput = & $PS -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath -Root $scratch
            $nonGitCode = $LASTEXITCODE
        } finally {
            $env:GIT_CEILING_DIRECTORIES = $oldCeiling
        }

        & git -C $scratch init -q --template=
        if ($LASTEXITCODE -ne 0) { throw "Cannot initialize the lists check fixture" }
        New-Item -ItemType Directory -Path (Join-Path $scratch "docs"), (Join-Path $scratch "scripts") | Out-Null
        Set-Content -LiteralPath (Join-Path $scratch $Roadmap) -Encoding Ascii -Value "- [x] 1.1 a", "- [x] 1.2 b"
        Set-Content -LiteralPath (Join-Path $scratch $Roadmap2) -Encoding Ascii -Value "# Release 2"
        Set-Content -LiteralPath (Join-Path $scratch "scripts/roadmap-last.txt") -Encoding Ascii -Value "1 2"
        Set-Content -LiteralPath (Join-Path $scratch "AGENTS.md") -Encoding Ascii -Value "Keep all build-input pins."
        Set-Content -LiteralPath (Join-Path $scratch "docs/legal-provenance.md") -Encoding Ascii -Value "Build inputs retain their pins."
        $pinRepo = "rdc-lib-" + "msi4nt"
        Set-Content -LiteralPath (Join-Path $scratch "pin.txt") -Encoding Ascii -Value "$pinRepo commit 0123456789abcdef0123456789abcdef01234567"
        & git -C $scratch -c core.autocrlf=false add -- pin.txt
        if ($LASTEXITCODE -ne 0) { throw "Cannot stage the pin in the lists check fixture" }

        $pinOutput = & $PS -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath -Root $scratch
        $pinCode = $LASTEXITCODE
    } finally {
        $resolved = (Resolve-Path -LiteralPath $scratch).Path
        if ($resolved -eq $scratch) { Remove-Item -LiteralPath $resolved -Recurse -Force }
    }
    Assert-SelfTest "a -Root outside a Git work tree is rejected" (
        $nonGitCode -eq 1 -and ($nonGitOutput -join "`n") -eq "ERROR: lists check: -Root must be in a Git work tree ($scratch)")
    Assert-SelfTest "a tracked pin makes the lists check fail" (
        $pinCode -eq 1 -and ($pinOutput -join "`n") -eq "ERROR: provenance check: pin.txt: $pinRepo commit pin")

    Write-Host "OK: lists check self-test: $($script:cases) cases"
    exit 0
}

if ($Lint -or -not $Fix) {
    if (-not (Get-Command git -CommandType Application -ErrorAction SilentlyContinue)) {
        Write-Host "ERROR: lists check: Git is required"
        exit 1
    }
    $ErrorActionPreference = "Continue"
    $inWorkTree = & git -C $Root rev-parse --is-inside-work-tree 2>$null
    $code = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($code -ne 0 -or $inWorkTree -ne "true") {
        Write-Host "ERROR: lists check: -Root must be in a Git work tree ($Root)"
        exit 1
    }
}
$Root = (Resolve-Path -LiteralPath $Root).Path

function Read-Ascii {
    param([string]$Rel)
    $path = Join-Path $Root $Rel
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        Write-Host "ERROR: lists check: $Rel cannot be read"
        exit 1
    }
    return [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($path))
}

$road = Read-Ascii $Roadmap
$road2 = Read-Ascii $Roadmap2
$faults = @(Get-NumberFaults @{ $Roadmap = $road; $Roadmap2 = $road2 } (Read-Last (Read-Ascii "scripts/roadmap-last.txt")))
if (-not $Lint -and -not $Fix -and $faults.Count -gt 0) {
    foreach ($f in $faults) { Write-Host "ERROR: lists check: $f" }
    exit 1
}
if ($Lint) {
    $docs = @{}
    foreach ($rel in @(& git -C $Root ls-files "*.md")) {
        if ($rel -ne $Roadmap -and (Test-Path -LiteralPath (Join-Path $Root $rel) -PathType Leaf)) { $docs[$rel] = Read-Ascii $rel }
    }
    $found = @(Get-LintFindings $road $docs)
    foreach ($f in $found) { Write-Host "WARNING: $f" }
    $bad = $Strict -and $found.Count -gt 0
    Write-Host ("{0}: lists lint: {1} findings" -f $(if ($bad) { "ERROR" } else { "OK" }), $found.Count)
    if ($bad) { exit 1 }
    exit 0
}

$tasks = @(Get-Ticked ($road + "`n" + $road2))
if ($tasks.Count -lt 2) {
    Write-Host "ERROR: lists check: $($tasks.Count) ticked tasks in $Roadmap and $Roadmap2; the sentence needs two or more."
    exit 1
}
$bad = 0
foreach ($rel in $SummaryFiles) {
    $text = if ($rel -eq $Roadmap) { $road } elseif ($rel -eq $Roadmap2) { $road2 } else { Read-Ascii $rel }
    $r = Update-Sentences $text $tasks
    if ($Fix) {
        if ($r.Text -ne $text) {
            [System.IO.File]::WriteAllBytes((Join-Path $Root $rel), [System.Text.Encoding]::ASCII.GetBytes($r.Text))
            Write-Host "fixed ${rel}: $($r.Faults.Count) sentences"
        }
        continue
    }
    foreach ($f in $r.Faults) {
        Write-Host "ERROR: ${rel}:$($f.Line): stale: `"$($f.Found)`" should read `"$($f.Wanted)`""
        $bad++
    }
    foreach ($f in @(Get-BegunFaults $text $tasks)) {
        Write-Host "ERROR: ${rel}:$($f.Line): a begun list names ticked tasks $($f.Tasks -join ', ')"
        $bad++
    }
}
if (-not $Fix) {
    $PS = (Get-Process -Id $PID).Path
    $scriptPath = Join-Path $PSScriptRoot "check-provenance.ps1"
    $ErrorActionPreference = "Continue"
    & $PS -NoProfile -ExecutionPolicy Bypass -File $scriptPath -Root $Root 2>&1 |
        ForEach-Object { Write-Host "$_" }
    $code = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($code -ne 0) { $bad++ }
}
if (-not $Fix -and $bad -eq 0) {
    Write-Host "OK: lists check: $($tasks.Count) ticked tasks, every summary sentence agrees; $Roadmap and $Roadmap2 hold each task number once"
}
if ($bad -gt 0) { exit 1 }
exit 0
