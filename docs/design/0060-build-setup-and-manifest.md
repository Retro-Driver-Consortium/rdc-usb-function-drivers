# 0060 - Whole-build setup, compiler temporary files and image sets

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The independent review asked for by that decision checked the design and agrees. The record was written before its code.** Its choices are decided under the maintainers' standing instruction, recorded as delegated and not as the maintainers' pick.

**Roadmap:** tasks 0.14 and 0.15.

The whole build checks its prerequisites once, before any check or suite,
reports every missing item together and exits 1. Requirements come from the
steps it runs: host compilers and header kits, source mirrors and captures,
and, unless images are omitted, image kits, the loader surface and the rig
assembler. Listing suites and self-tests need no installed kits. Existing
fallbacks and optional source comparisons keep their meaning. The build's
text self-test runs the real check on a scratch tree followed by a sentinel step, without invoking a whole build.

Each whole build uses a fresh temporary folder under its output folder for
TMP and TEMP. A suite run alone keeps the caller's temporary folder. Every
MSVC 6.0 host compile that fails with fatal error C1900 or C1001 is built
once more, with a message naming the fault and copy; any second failure
keeps the existing failure path. Ordinary compile errors are never retried.
The image builders inherit only the whole build's private temporary folder;
they do not repeat a compile on a compiler fault.

The image manifest gains a fifth column, set, from an explicit image-name
table: basic, class, manufacturer or test. UAS is in the class set. Under
the maintainers' original two-zip decision, UAS was offered as an opt-in.
Roadmap question 1331 records the current installer default. Rig programs
are test. An unknown image fails collection naming the image.
No device code, arrival map, contract or image build flags change.

The single C1900 reading is recorded in the build guide and task 0.15.
Verification includes planted setup and compiler logs, image set cases,
the build's listing and self-tests, suite coverage and its self-test,
text and lists checks, and the contract suite plus two other suites with
MSVC 6.0 and their altered copies. The whole build is a separate reading.
