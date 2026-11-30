# tools

Local toolchains, git-ignored except this file. None is kept here yet.

Each part keeps its source project's toolchain (decided for every RDC repository): MSVC 6.0 with the Windows 2000 DDK and with the NT 4.0 DDK, WDK 7.1 for amd64, and Open Watcom 2 (the installed snapshot, pinned). Where each is fetched, with its files' SHA-256, is in rdc-usb-windows's `tools/README.md` and `docs/media-and-kits.md` (maintainers: "One list here, pointers elsewhere"). Which of them must build every core is roadmap question 17.
