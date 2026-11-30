# Whole-build setup, compiler faults and manifest sets

Record 0060; roadmap tasks 0.14 and 0.15. Host-only readings, with no
guest or device reading. No driver code or build flags change.

## Checks

| Run | Observed |
|---|---|
| `scripts/build.ps1 -ListSuites` | 44 host scripts listed; no kits required |
| `scripts/build.ps1 -SelfTest` | 9 cases, 0 failures, including missing-file diagnostics, the real five-column manifest and rejection of an unknown image |
| `python -B scripts/check-suites.py` | 44 scripts covered, 0 reasoned exclusions |
| Suite-check self-test with inherited temporary-directory permissions | 37 cases, 0 failures |
| `scripts/check-text.ps1` | 1,175 source files, all ASCII with CRLF |
| `scripts/check-lists.ps1` | 71 ticked tasks, all inventories agree, every task number held once |
| `scripts/check-kits.ps1` | 61 scripts with the required tools-folder fallbacks |
| `git diff --check` | 0 whitespace faults |

The suite-check self-test used its unchanged test code with a runtime
temporary-directory factory that creates folders with inherited worktree
permissions. No tracked test code was changed for this environment limit.

The compiler helper's eight new cases passed: C1900 and C1001 recognised,
an ordinary source error and a missing log refused, each fault repeated
once, an ordinary error not repeated, and a second fault failed without a
third compile. These exercise the actual contract suite's compile clause
with a stand-in compiler. The complete `test-testcache.ps1` self-test: 57 cases,
0 failed.

The startup check stops at step 1 naming each missing item together,
before the text check.

## Host suites

All runs used the kits selected by RDCU_MSVC6, RDCU_W2KDDK, RDCU_WDK71,
RDCU_DDK98 and WATCOM. Test programs were rebuilt. Altered copies used
`-AlterJobs 1` in each suite that accepts it.

| Suite | Observed |
|---|---|
| Contract, MSVC 6.0 | 4 programs, 4,549 checks, 0 failures, 0 build warnings; 216 of 216 altered copies caught |
| Contract headers, msvc6/w2k/wdk71/ow | 12 of 12 clean compiles, 4 of 4 planted clashes caught |
| Printer monitor, MSVC 6.0 | 3 programs passed, 0 build warnings; the counted programs reported 45 and 147 checks; 8 of 8 altered copies caught |
| Platform helper | 3 MSVC 6.0 legs, 37 checks each, 0 failures; WDK amd64 leg, 32 checks, 0 failures; 25 of 25 altered copies and 9 of 9 altered uses caught, 0 uses faults |
| CD/DVD, MSVC 6.0 | 657 checks, 0 failures, 0 build warnings; this suite has no altered-copy worker argument |

The NT 4.0 header leg was not run because its kit was absent.
The whole build and image builds were not run: the supplied plan leaves
the whole-build reading to the integration work. Collection was read on
synthetic images by the build self-test. Other changed suites were not run;
their compiler-fault retry is the same mechanical change. No C1900 or
C1001 occurred in the real host suites above; fault recovery was read on
planted diagnostics rather than a newly observed compiler fault.
