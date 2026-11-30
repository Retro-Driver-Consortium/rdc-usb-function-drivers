# 0053: Throwaway signing for guest rigs

Status: proposed; agreement waits for an independent review.

The decision, as the maintainers gave it: the x64 systems run in test signing
mode, and the drivers are signed with a throwaway (test) certificate made for
the rigs. Release signing stays the maintainers' own step.

The shared signing helper creates an RSA code-signing certificate, valid from three years before its creation to two years after it so that a guest clock that lags or leads the host's cannot make it not yet valid or expired,
outside the repository. It resolves protected paths through filesystem handles,
refuses repository paths and multiply linked secret files, and removes only
the certificate it created or imported. The password comes from an ASCII file,
never an argument or output. Packages are copied outside the repository before
embedded image signatures and SHA-1 catalogs are made. Source files stay intact.
An INF without a catalog gains one only in that rig copy. Release signing stays
with the maintainers; no release key is accessed.

The device leg gains a sign case with no plugged device. A separate first start
adds the public certificate to both stores and enables test signing; Vista's
load-options fallback is attempted only when setting test signing fails. A cold
start follows. The next start records boot configuration, then the unsigned control (staging and service, first: Authenticode hashes ignore an embedded signature, so the signed package's catalog, once staged, may also validate the unsigned copy of the same image), then signed package staging,
publication, service creation and start.
The signed start must follow a successful service creation and must itself
succeed: only a started image proves that the kernel accepted the signature, and
any other answered result, error 577 (invalid image hash) included, fails the
check. The control passes only when its unsigned service is created and its start
returns 577; the refusal of the unsigned staging is a separate check.
Missing replies are NOT READ. XP x64 remains selectable, but its absent boot
configuration and staging interfaces cannot prove these checks.

The existing device cases, controller choices and base images stay unchanged.
The x64 profiles repeat the entries vista64, 764, xp64, 1064pc and 8164 of PROFILES in rdc-usb-windows tests/guests/matrix/run_matrix.py (read at its rigs branch, commit 6c54b7dd), including the boot-menu handling that file gives Vista and 7.
Host tests exercise parsing, incomplete evidence, refusal and acceptance, generated
guest scripts and profile selection. The repository text check covers all new
text. Real certificate operations and guest readings are left to the maintainers;
no guest or signing operation is part of the host tests.
