# Held directory across a card swap

Build RDCUHOLD.EXE with build-rdcuhold.cmd <MSVC 6.0 root>
<output directory>. Run RDCUHOLD with the card drive letter (D through N)
in a Windows guest and capture stdout on COM1.

Use two cards. The first must have TESTDATA.BIN in its root and two
matching files, HOLD\OLD1.BIN and HOLD\OLD2.BIN. The replacement must
have TESTDATA.BIN in its root and no HOLD directory. Prepare it before
adding HOLD to the first card. The replacement must mount at the same
drive letter.

Remove the first card on E0 WANT cut card and insert the replacement on
E0 WANT plug card. The helper holds the current directory and a search
with at least one unread entry. It checks marker disappearance and return,
rejects old names reached through the held current directory, and checks
that the old search cannot return another entry.

For a host test in the MSVC 6.0 command environment, compile test_rdcuhold.c
with cl /W4 and run test_rdcuhold.exe. It uses simulated card responses.
