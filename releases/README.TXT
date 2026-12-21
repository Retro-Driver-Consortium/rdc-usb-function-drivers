RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.2.0.0), 2026-12-21

The USB class drivers of the Retro Driver Consortium for Windows 98 Second
Edition and later, x86 and x64. They are normally installed by the installer
of rdc-usb-windows, which carries the same drivers; this archive holds them on
their own. release-notes.md says what each driver serves and on which systems.
The drivers are compiled for a minimum of WDM 1.0 (Windows 98).

Layout
Kind folders are storage, uas, floppy, gamepad, audio (experimental), midi,
printer, ptp (PTP still cameras), serial, cdc, network (RNDIS) and video (webcam).
Each driver kind has a folder with a subfolder for each OS family it supports:
  98-me\   Windows 98 SE and ME
  nt-x86\  32-bit Windows 2000 to 10, including Server 2003
  nt-x64\  x64 Windows XP to 10, including Server 2003 x64

Each driver's family subfolder is a complete Have Disk set for its systems,
except under video\, which holds the webcam driver and uses the INF supplied
by rdc-usb-windows' installer. The INF-only packages bind drivers Windows
already has.

  test\uac1\98-me\  the USB Audio 1.0 test driver for Windows 98 SE
                     (not for general use; see its README.TXT)
  tools\            the camera viewer rdcucam.exe (x86 with Video for Windows)

The rdc-usb-windows 0.1.3.0 installer offers the audio driver with the MIDI
driver in one box, "USB Audio and MIDI (UAC 1.0, 2.0 and 3.0)".

The webcam driver rdcuvdu.sys and the viewer rdcucam.exe are installed by
rdc-usb-windows' installer, whose package carries the webcam INF.

x64
The x64 drivers and catalogs carry a test signature from the RDC
rdc-usb-function-drivers certificate (SHA-1 test certificate, thumbprint
C5F1C722B3E28529F6AD3494106112E72E316CF9). Windows XP x64 and Server 2003 x64 load
them as they are. Windows Vista and later x64 need the certificate and Test
Mode: open an administrator Command Prompt in the package's root folder, run
these commands, then restart Windows.

  certutil -addstore Root rdc-usb-function-drivers.cer
  certutil -addstore TrustedPublisher rdc-usb-function-drivers.cer
  bcdedit /set testsigning on

The x86 files are unsigned.

Files (bytes, SHA-256)
  audio\98-me\rdcuaud.inf          11763  e011faef7ba02c82817c457dc63a1b911b97682ed9b4f3a02a492c9171921d71
  audio\98-me\rdcuaud.sys         134848  7d55e7ba5a0c763c02411f131c91d0f955b7cdccb7519da629106ad1b4fdf88b
  audio\nt-x64\rdcuaud.cat          2377  779d0fce3e320c9f343c7382a45f47af0912c9c8b16e1f205009dc447c5f5403
  audio\nt-x64\rdcuaud.inf         11763  e011faef7ba02c82817c457dc63a1b911b97682ed9b4f3a02a492c9171921d71
  audio\nt-x64\rdcuaud.sys        173128  4cc2db88c99af0a7439a5c8c08c197622f08f5321a409ed74900bcd6f018ee15
  audio\nt-x86\rdcuaud.inf         11763  e011faef7ba02c82817c457dc63a1b911b97682ed9b4f3a02a492c9171921d71
  audio\nt-x86\rdcuaud.sys        134848  7d55e7ba5a0c763c02411f131c91d0f955b7cdccb7519da629106ad1b4fdf88b
  cdc\nt-x64\rdcucdc.inf            9625  bbadbbf3eaa9ff69bdd60473bd3957798bea62ed244f97b7d1ed3f5226b62bf0
  cdc\nt-x86\rdcucdc.inf            9625  bbadbbf3eaa9ff69bdd60473bd3957798bea62ed244f97b7d1ed3f5226b62bf0
  cdc\nt-x86\rdcucdcm.inf           8450  45a9027122338cefb2d37d4fd870e3572720ca49993355ed9b35ff2ae5edaa3e
  floppy\98-me\rdcuflp9.inf         1332  87251df6443b9cb94de15eadb26b720d2df1aef844a4a9affa3b2f201ad1c683
  floppy\98-me\rdcuflpm.inf         1240  5cf695ef7f0d28c3707732d1277e6b0964fe5921bcfe3277a60bbbb2e09b1400
  floppy\nt-x64\rdcuflpn.inf        1291  9ac389c173d370d6b475f0d56e66f05e08149b8fc2700672d9fb237aa54417e3
  floppy\nt-x86\rdcuflpn.inf        1291  9ac389c173d370d6b475f0d56e66f05e08149b8fc2700672d9fb237aa54417e3
  gamepad\98-me\rdcupad.sys        27136  a0af4c1ac0f9640efea8bd5cc9fa235fb586fd12c0512bee6d6a0d77f2991fdd
  gamepad\98-me\rdcupad9.inf       11079  2ca0b9c3a3fd27e81805667bd736e8f6d639d1d406f4b0c5c9ed11a3c8f8b7e4
  gamepad\nt-x64\rdcupad.cat        2379  578fd414d21383a61d509e430acd1aa3ffba4bea0c9e77875e418e7b275474b7
  gamepad\nt-x64\rdcupad.sys       36936  db4c7a35fd63ebe56e30e5a5a229feadf21cb7e665f9d4d9c8c7acc9e5973350
  gamepad\nt-x64\rdcupadx.inf       7889  db931cf0b0997a3406dad41026513dd796e4139215d9b250aff4817d50594ab3
  gamepad\nt-x86\rdcupad.sys       27136  a0af4c1ac0f9640efea8bd5cc9fa235fb586fd12c0512bee6d6a0d77f2991fdd
  gamepad\nt-x86\rdcupad2.inf      11063  f8cdc9d7b5c9d92e2763682d055d2a226c8bc216abe7b50ff2a2e5a91ae58c2d
  gamepad\nt-x86\rdcupadx.inf       7889  db931cf0b0997a3406dad41026513dd796e4139215d9b250aff4817d50594ab3
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  b06503725db763c5431463c1a91f10a42075f8b4b3a0aad3f844ccbe15c453aa
  midi\98-me\rdcumidi.sys          58944  81d4b7002607a638c6f25bb96358855e68e8013f979e93c4d19f27e7f9cbf059
  midi\nt-x64\rdcumidi.cat          2381  95c73bcbc0cfc3a9c1a03b2a714c2f78d4fe7d587a9342bbb75f22c280f5772a
  midi\nt-x64\rdcumidi.inf          5356  b06503725db763c5431463c1a91f10a42075f8b4b3a0aad3f844ccbe15c453aa
  midi\nt-x64\rdcumidi.sys         71752  7c0326e79644ed2b8f180bab588dddaf97c4b12b5f2769dcfb0166b8f58a0ae9
  midi\nt-x86\rdcumidi.inf          5356  b06503725db763c5431463c1a91f10a42075f8b4b3a0aad3f844ccbe15c453aa
  midi\nt-x86\rdcumidi.sys         58944  81d4b7002607a638c6f25bb96358855e68e8013f979e93c4d19f27e7f9cbf059
  network\nt-x64\rdcurnds.inf       2873  13ef94a5dc02e8d6d5d087104836960a2d3970ec88385d89f67f00b82f1b3fc6
  network\nt-x86\rdcurnds.inf       2873  13ef94a5dc02e8d6d5d087104836960a2d3970ec88385d89f67f00b82f1b3fc6
  printer\98-me\rdcuprmn.dll       28672  2e69584739b7172e8bfe337c35a9b159a0395b2cfa3dda9772e9bd6fe626ab04
  printer\98-me\rdcuprn.inf         2655  8029e17dd462b44a2be701c2a02be209c968909718fc9c6143114fb400ac1a69
  printer\98-me\rdcuprn.sys        48000  6d034e57e9be23d5b77ebe6eba5f02a58829684214539a89557a74f8ab5901ec
  printer\98-me\rdcuprnm.inf        1114  2c1d8379d446c3b3083a7d4f80fced6a09ce7cc9ab5a813ad6a5b885c5d00899
  ptp\98-me\rdcuptpm.inf            1965  0200bf4959a449b76cc0793a08fe6393f6173f4a977570d2322c5c2c84383367
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9898  c8278dc74f7e28cf27746fba3a877196ea6e7cf063aeaf8256c356812065aae4
  release-notes.md                 41545  94f88ef6137bd08db83180c3dc78efa5bd252bc585cb777b8f18801b6215fde4
  serial\98-me\rdcuser.sys        119232  b64edec69587c82f70aacd36116b658de575368fdf87889233f2ac16f515a729
  serial\98-me\rdcuser9.inf        15072  ffa8f841b358eb3e926892f3b427d1851a8993d076d7dfaefb6834ed347b0695
  serial\98-me\rdcusrpd.vxd         6821  2c12136d9f3ce7e1078610a3a3ad98d7b79068bf69dd92b21c501830de836d6c
  serial\nt-x86\rdcuser.sys       119232  b64edec69587c82f70aacd36116b658de575368fdf87889233f2ac16f515a729
  serial\nt-x86\rdcuser2.inf        2795  f1aaf723ef68040eb7deadc220aec9b0ed69b552c5b21582a15f69bd3e6b0ee2
  serial\nt-x86\rdcuserc.inf        1145  c2b38a7127edcf6bd0c106658ff36ba73e829e305c706d942080e7d6bb31f40e
  storage\98-me\rdcumsc.inf         3899  5fe177b68221ba683ff5dfea879fa8c5a493f756083319fe5dd9a1fca23c9f07
  storage\98-me\rdcumsc.sys       253888  ec11595ea86f320576d373e7263876b8d6adeb7c3011f5f8465f27e448eeb7c9
  storage\98-me\rdcumsio.inf        2004  b316cbe732e1f315b975df0a1c3af26c322ec32ea0bb02feae663fde009cfaac
  storage\98-me\rdcumsio.pdr       15251  81d3d27c0841adca639277e8ad6d250dbdf3781388368ae67eb6ec683d7f6c3c
  storage\98-me\rdcurtsm.inf        2692  be0a88095aee7718a16ebbd1babfd1ecb1a3c3a79726408e9a7bf594063a9abc
  test\uac1\98-me\rdcuuac1.inf      4085  e44c0cc575b1ae66f8183761f703893b0f94297a26fa2b35c66ae1e74104ae57
  test\uac1\98-me\rdcuuac1.sys     68928  7ddd7a5e607d8f7d57d6f2b0322bc648e31743dc9d5550b0a8b1499d62c22be0
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  20417c1731d29d1a77ed72f42af42837e416c367e716a5887dcc71221ded2665
  uas\98-me\rdcuas.inf              5968  610f0563dc06363ff6c3d12837fb4a58111d785abc33f7f6fccf84e1ca2a6bc8
  uas\98-me\rdcuas.sys            195296  6db84d2d09e3095927067ce67978f1a03038a1401f28c4c5441c975822466312
  uas\98-me\rdcuasio.inf            2089  78191151c4e10c9bce3a3add105a4e3b9996deaf62d56b07f71411f90b195604
  uas\98-me\rdcuasio.pdr            7849  54ed181662c1729c9b72ca6a65393d3dc6ee0de4e4e0f70362af657f2ef5e21d
  uas\nt-x64\rdcuas.cat             2373  9c276866b53bd02896d4e9163742e4f4c694a5971c7843ece113763a83307099
  uas\nt-x64\rdcuas.inf             5968  610f0563dc06363ff6c3d12837fb4a58111d785abc33f7f6fccf84e1ca2a6bc8
  uas\nt-x64\rdcuas.sys           144968  47fa6a6168a07aca51e4bc59137363a5d4e6fd2905f334a5cc99ab66322be465
  uas\nt-x86\rdcuas.inf             5968  610f0563dc06363ff6c3d12837fb4a58111d785abc33f7f6fccf84e1ca2a6bc8
  uas\nt-x86\rdcuas.sys           195296  6db84d2d09e3095927067ce67978f1a03038a1401f28c4c5441c975822466312
  video\98-me\rdcuvdu.sys          62208  fee3fa2992601899d6f53ff897a40c9e0c2a0705dfbe245df969bce5fa9c5050
  video\nt-x86\rdcuvdu.sys         62208  fee3fa2992601899d6f53ff897a40c9e0c2a0705dfbe245df969bce5fa9c5050

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
