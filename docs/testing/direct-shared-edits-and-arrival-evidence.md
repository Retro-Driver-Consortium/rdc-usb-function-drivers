# Direct shared-file edits and arrival evidence

Design record [0073](../design/0073-direct-shared-edits-and-arrival-evidence.md).

- The gather placed eight fragments into six shared files. All six outputs
  matched the saved dry run. The design index then combined the two rows for
  record 0058, keeping the printer route details.
- The lists check found 73 ticked tasks and checked that each task number
  appears once. The suites check accounted for all 44 test scripts. The text
  check passed.
- The UAS and serial arrival checks passed against the pinned xHCI98 and
  usb-wdm-free objects. The UAS and serial self-tests passed, including the
  shared range and token checks. The nine other retained arrival comparisons
  also passed in standalone runs.
- The optional WINUSB 1.4-pre audio, video and card reader source
  comparisons passed. Each audio and video source member was selected by
  its pinned SHA-256 from available local copies. The original audio
  vectors also passed 44 checks on Open Watcom after verifying all eight
  pinned source files.
- The range checker rejected a missing map and required a source checkout
  when the selected map supplied none.
- The Git blob IDs and arrival SHA-256 values of all 50 provenance rows
  matched their historical Git objects. The WINUSB 1.2 and NT-line
  whole-file hashes matched the recorded source revisions in local copies.
- No retired path remained a live input. Some READMEs and map descriptions
  still described retired paths as current. The tracked tree had no fragment
  inputs or gatherer. The Git whitespace check passed.

## Whole build

Windows build host with MSVC 6.0, Open Watcom 2, Windows NT 4.0 and
Windows 2000 DDK headers, WDK 7.1, the Windows 98 DDK and NASM. The
full build passed setup with pinned xHCI98 and usb-wdm-free checkouts.

The first run passed steps 1 through 37. MSVC 6.0 reported C1083 for
an intermediate file while building an altered copy at step 38.
The serial retry caught all 107 altered storage front end copies.
The resumed run passed steps 38 through 42.

Step 43, `test-msbr.ps1`, failed eight of 134 assertions on MSVC 6.0.
The same eight assertions failed in a separate run from the
pre-change revision `57cb3cffbefe1c1aca1c8a73042cec7caf969ee1`.
The boot route reads the scatter piece's `Data` pointer, which the
I/O Supervisor planner leaves unset for scatter transfers since
`82986bde04b9a151e715f9d543fafabcb37261a7`. The receipt checks from
the same suite ran separately and passed three reads and rejected
all 13 altered copies.

The resumed build passed steps 44 through 78. At step 79, the UAS port
driver lacked the local include path for `rdcutypes.h`. With that
path explicit, steps 79 through 83 passed, including image collection
and the date check on eight staged INFs. In total, 82 of 83 steps passed
across those runs. See the follow-up below for the boot-route retest.

## Earlier snapshot check

The repository-local snapshot check verified 181 candidate files, six
HID and CD/DVD manifest entries and 247 historical arrival rows. The
local arrival maps and self-tests passed. The build's Audio 1.0 and
merged audio host suites read tracked captures and built-in layouts.
Storage's image and the other image steps passed their import and
staging checks. The boot-route host suite still failed the eight
MSVC 6.0 assertions described above. Its receipt check passed separately.


## Own-lineage scope and boot-route retest

After the scope narrowed (record 0073), the local evidence check verified
29 candidate files, six HID and CD/DVD manifest entries and 74 historical
arrival rows. The standalone arrival checks and self-tests passed,
including the restored usb-wdm-free comparisons at the pinned commit.

The boot route with the direct scatter planner from dev (record 0049)
passed 144 checks on MSVC 6.0 and 144 on Open Watcom 2. Each compiler's
run caught 23 altered copies. The receipt check passed three reads and
caught 13 altered copies.

## HID and CD/DVD checkout manifests

The snapshot check matched 29 candidate files, six current HID and CD/DVD
files and 74 historical evidence rows. In a scratch tree, changing each
of the six source files in turn caused a checkout SHA-256 mismatch.
Changing a blob ID in each manifest caused a checkout blob mismatch.
All twelve standalone arrival checks and their self-tests passed.

## Historical evidence coverage

The snapshot check passed for 29 candidate files, six HID and CD/DVD
manifest entries and 74 historical rows. A separate probe removed one
row from each of the four source snapshots in turn. The checker
reported the corresponding snapshot and rejected all four omissions.
The checkout and manifest hash probes passed again after the provenance
comments changed. The twelve standalone arrival checks and their
self-tests passed.
