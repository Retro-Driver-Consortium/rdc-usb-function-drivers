# tests/guests/signing

Shared throwaway signing for amd64 guest rigs (design record 0053; maintainers'
decision that the x64 systems run in test signing mode and the drivers are signed with a throwaway test certificate).
The certificate is valid from three years before its creation to
two years after it, so a guest whose clock lags or leads the host's still finds
it valid. It is never a release key; the maintainers sign releases. This module never reads or needs the keys folder.

Make an ASCII password file with a nonempty password on its first line. Keep
that file, the PFX, the public CER and signed output in folders outside the
repository. The folders must already exist; the output folder must not exist.
Paths are checked where the filesystem resolves them, including links and
aliases. The certificate and its private key are removed from the current
user's store after creation or signing, including when signing fails. Do not
commit the throwaway certificate or password, or put them in a package.

From the repository root, using caller-supplied paths:

```
powershell -NoProfile -ExecutionPolicy Bypass -File tests\guests\signing\sign-rig.ps1 -Create -Pfx <outside>\rig.pfx -PasswordFile <outside>\password.txt -Cer <outside>\rig.cer -Wdk <WDK71>
powershell -NoProfile -ExecutionPolicy Bypass -File tests\guests\signing\sign-rig.ps1 -Package <amd64-package> -Out <outside>\signed -Pfx <outside>\rig.pfx -PasswordFile <outside>\password.txt -Wdk <WDK71>
python tests\guests\signing\rigsign.py selftest
```

`-Wdk` may be replaced by the environment variable `RDCU_WDK71`; there is no
repository default. Creation refuses existing PFX or CER files. Signing copies
the entire source folder before changing anything. Every SYS gains an embedded
SHA-1 signature; every INF gets a SHA-1 catalog over itself and the files named
in its SourceDisksFiles sections that exist beside it. An INF with no catalog
entry gains one in its copied Version section. The copy gets `rigtest.cer` at
its root. The script prints each signed file and `signed N files`, and exits 0
on success or 1 on failure. Failed output is incomplete and must not be used.

A rig imports `rigsign.py` and calls
`sign_package(src, out, pfx, passfile, wdk)` for an exit code and captured output.
Its guest CMD calls the `PHASE0` fragment as a subroutine with the public CER
path in parameter 1. It supplies `XL` (the log folder) and its `:send` routine.
The fragment adds Root and TrustedPublisher certificates, requests test signing,
records the boot entry, and returns. The caller powers off, then installs on
the next start. Vista tries the load-options fallback only if setting test
signing failed; the check then accepts `loadoptions DDISABLE_INTEGRITY_CHECKS` in the boot entry in place of
`testsigning Yes`.
`check_phase0` reads certificate and boot-entry text without any guest access.

For the devleg sign case, sign a flat folder with one INF, SYS and CAT, then
make `unsigned` inside the signed output and copy the original unsigned INF
and SYS there, under the same names. Do this after signing: the signing script
signs every SYS below its source. Do not copy a CAT into `unsigned`. See the
[device leg](../devleg/README.md) for its command and evidence checks.
