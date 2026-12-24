RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.2.2.0), 2026-12-24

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
  audio\98-me\rdcuaud.inf          11763  35655aee18b12383ce805a4569b7ce26ea13a8346080fb4f5e24e606da08d403
  audio\98-me\rdcuaud.sys         134848  1a6982b57f76d9714f270655eb921b08caceb335db087ce43e53f346d928690b
  audio\nt-x64\rdcuaud.cat          2377  f0160bb68c0e7a4f888bbbbc6c437d6bc808326fec4595ad4df86eb4bdc34dd3
  audio\nt-x64\rdcuaud.inf         11763  35655aee18b12383ce805a4569b7ce26ea13a8346080fb4f5e24e606da08d403
  audio\nt-x64\rdcuaud.sys        173128  48ca144c6cfdbdd688e015d05a347ef87dfed92980f8694006d2d2095193d745
  audio\nt-x86\rdcuaud.inf         11763  35655aee18b12383ce805a4569b7ce26ea13a8346080fb4f5e24e606da08d403
  audio\nt-x86\rdcuaud.sys        134848  1a6982b57f76d9714f270655eb921b08caceb335db087ce43e53f346d928690b
  cdc\nt-x64\rdcucdc.inf            9625  61fba30642a9405b4e86589edd7eacae38d74665fb70b3b892b5f2319c38937e
  cdc\nt-x86\rdcucdc.inf            9625  61fba30642a9405b4e86589edd7eacae38d74665fb70b3b892b5f2319c38937e
  cdc\nt-x86\rdcucdcm.inf           8450  aa3c5c44b0e4df4d43ad1b0552085c74d9e9ccbf6dd51c7e449dfcc7a5bb1b2a
  floppy\98-me\rdcuflp9.inf         1332  b70f1039502e8480a9a0706cb46665787ff02c5ea496df14bd8b1f77d6fc46e3
  floppy\98-me\rdcuflpm.inf         1240  1733916c04c37cc8a62f3cee03faf15ef187de6406b77e5a6b705607cfac3e5f
  floppy\nt-x64\rdcuflpn.inf        1291  2396feeb05eb58fb0cfb010492dd3d44b356d3576d3ac4d77037baf5d4c017de
  floppy\nt-x86\rdcuflpn.inf        1291  2396feeb05eb58fb0cfb010492dd3d44b356d3576d3ac4d77037baf5d4c017de
  gamepad\98-me\rdcupad.sys        27136  3fa92f4dd39e6789a4aadd5819c2db9ca2081c431366b017450cfe387fdcc938
  gamepad\98-me\rdcupad9.inf       11079  f4c3224bf3d31650fa5a69766f4d72dae9d00d640d4593ea00b90696458ad532
  gamepad\nt-x64\rdcupad.cat        2379  3ecdd5aa84840a2e4dcc237abcd9831d45668719246a452d250434cac88a56a2
  gamepad\nt-x64\rdcupad.sys       36936  9272325c4f8ce5993e64896987a43cb57bae79605492384971f418127926c91e
  gamepad\nt-x64\rdcupadx.inf       7889  187c5550c4b3cccf24c5f09afa89d47ba429df49ec6aa70a2cf30d96f5c3aa1a
  gamepad\nt-x86\rdcupad.sys       27136  3fa92f4dd39e6789a4aadd5819c2db9ca2081c431366b017450cfe387fdcc938
  gamepad\nt-x86\rdcupad2.inf      11063  c92439fbd77e5eb1931adc1ed877d0d5c9d02c6fe163ee12463d5ed71ecd219f
  gamepad\nt-x86\rdcupadx.inf       7889  187c5550c4b3cccf24c5f09afa89d47ba429df49ec6aa70a2cf30d96f5c3aa1a
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  0e810051b3a3c746dd92b88dcb9b20aa81563fa461d1fd1c67ae39d039ee75a1
  midi\98-me\rdcumidi.sys          58944  681180c93ce3180b515b85a83529511f20978940b2df1c275d3582b24bbb2ffd
  midi\nt-x64\rdcumidi.cat          2381  21ffd8b162eaeaf7c46a52c86fc5be7333e411f954d1792efb6d1d4e0de21941
  midi\nt-x64\rdcumidi.inf          5356  0e810051b3a3c746dd92b88dcb9b20aa81563fa461d1fd1c67ae39d039ee75a1
  midi\nt-x64\rdcumidi.sys         71752  e2d0df09401118a7099b42c6074c3ebf79b8afd9470cd3018ccba8733408be9b
  midi\nt-x86\rdcumidi.inf          5356  0e810051b3a3c746dd92b88dcb9b20aa81563fa461d1fd1c67ae39d039ee75a1
  midi\nt-x86\rdcumidi.sys         58944  681180c93ce3180b515b85a83529511f20978940b2df1c275d3582b24bbb2ffd
  network\nt-x64\rdcurnds.inf       2873  f3adc2ad80df76bdd18c6212b645e981241f21f3399a6485d7ad5e0c6fc35d5b
  network\nt-x86\rdcurnds.inf       2873  f3adc2ad80df76bdd18c6212b645e981241f21f3399a6485d7ad5e0c6fc35d5b
  printer\98-me\rdcuprmn.dll       28672  56a86186d86d68f678bbc8e4c4483d23deba6b422cc533d9bada8d3edcfb2a76
  printer\98-me\rdcuprn.inf         2655  33711840a4dd15a9df7426c417af136837e9fad526ec4d4cd5c38b302102b062
  printer\98-me\rdcuprn.sys        48000  a128eecc34a59d25d4fb0b054c71930ef8a86074b70cd4fcf3483f8fa594abe7
  printer\98-me\rdcuprnm.inf        1114  9b7eaf061989222e0abc813553b332fdbf016939b93f1505253d080bc2008d74
  ptp\98-me\rdcuptpm.inf            1965  a53fa946c8cbd9f259c3c69c3b4414f04f1b6d512ba181c4d4a8f75a78e9f6b0
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9921  2198f1d4a71949ddb1fab9b125fb76ef2cd343b1ba3787186950dac7d3ce53e8
  release-notes.md                 42771  55f06821f811278e799c071c1baba6afc6af35d058d9d5e71f065c6f98aaddcd
  serial\98-me\rdcuser.sys        127840  ed9fbf77865ab6fa179a89d175caae03915d56184954bbcbab0ef1e1a7d0f5d4
  serial\98-me\rdcuser9.inf        15072  08f938966cbfa796faa1384ad680f917cbd53840bb5742b07d741ff4cd938369
  serial\98-me\rdcusrpd.vxd         6821  775385b74e63aa0c4a3d8d0423c1f0414d903af43d83afa646cccc8267e4ae74
  serial\nt-x64\rdcuser.cat         2703  3b3e686ac27127a93d41c88c2d7675520d33aa621131f08555df30568af196c8
  serial\nt-x64\rdcuser.sys       142920  5b49030ffc5c98e52da0a1bba80635d7a583f81aeba552d7c5b9bfecf072d32b
  serial\nt-x64\rdcuser2.inf        3404  e678a4746de5aee76f4649218f6ef50c7e860b624f42267677609ff52a3f7eee
  serial\nt-x64\rdcuserc.inf        1602  0565f55c5e8207729391350d031bdfcab1740bdee670b9ca32b9b1752f06d07a
  serial\nt-x86\rdcuser.sys       127840  ed9fbf77865ab6fa179a89d175caae03915d56184954bbcbab0ef1e1a7d0f5d4
  serial\nt-x86\rdcuser2.inf        3404  e678a4746de5aee76f4649218f6ef50c7e860b624f42267677609ff52a3f7eee
  serial\nt-x86\rdcuserc.inf        1602  0565f55c5e8207729391350d031bdfcab1740bdee670b9ca32b9b1752f06d07a
  storage\98-me\rdcumsc.inf         3899  f40c9629b76f983e7f171113b887cc68a5355b3a156d990b0d28741f96480697
  storage\98-me\rdcumsc.sys       260224  a4dd92a4b10f011149ec31c16c44590d0bc03629cbb278b9af6773cebc7377da
  storage\98-me\rdcumsio.inf        2004  aab2c270347aeaef859dd13f98f8ef3bb357a260f54ac74caa5c0e79eb4790b4
  storage\98-me\rdcumsio.pdr       15251  0945a3ce1a2a793e61867aa448e146f0173451f6b23ddd65abb01d95114c0189
  storage\98-me\rdcurtsm.inf        2692  e261525cb2af9e6f8236c2236171e202a6c3a9f431d0afb480c63a127c847335
  test\uac1\98-me\rdcuuac1.inf      4085  acab3e7a7bc36a8ac20949b5e0628ed30a97e5ba871eea55da2ff246da453796
  test\uac1\98-me\rdcuuac1.sys     68928  2818a7d042b60bfd4c1e98b7fc1e1b66c0a262a9bdd68a165c4c1c114d11061c
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  3d1f8fb1fab0cc33a6ec30fd6ce9706a1f6983c7b6fb28d1c9feff4b5ed6e33c
  uas\98-me\rdcuas.inf              5968  e48fd06a8febc16b8c5dc1cbddea97922939e1351115c802866dd54de375ea3b
  uas\98-me\rdcuas.sys            195296  ed49aac1572408340988630d4fe96e07d3d4b61b1043d477fd8e858c4e5c34cc
  uas\98-me\rdcuasio.inf            2089  ef4f00256f0cd3819f67e196b394dd22ace55dbcebaa731e9df88f20abe5effe
  uas\98-me\rdcuasio.pdr            7849  aa96e391100a23f2b8dfb26acf3b5c1193fe67dae3b6e938d3a194237f31e302
  uas\nt-x64\rdcuas.cat             2373  8149767261c789878c910220f5806d0f068d5b9022ca5171ad9ec121a69de041
  uas\nt-x64\rdcuas.inf             5968  e48fd06a8febc16b8c5dc1cbddea97922939e1351115c802866dd54de375ea3b
  uas\nt-x64\rdcuas.sys           144968  88a07af2f3984fbe0076aaf8a87000ede18609ca6b28dedcda55c860e6ef0218
  uas\nt-x86\rdcuas.inf             5968  e48fd06a8febc16b8c5dc1cbddea97922939e1351115c802866dd54de375ea3b
  uas\nt-x86\rdcuas.sys           195296  ed49aac1572408340988630d4fe96e07d3d4b61b1043d477fd8e858c4e5c34cc
  video\98-me\rdcuvdu.sys          66016  baaaf9355bba513b38389281ef3a8019f4695a5b89cf6e8ae44d7b1e46dc3b25
  video\nt-x86\rdcuvdu.sys         66016  baaaf9355bba513b38389281ef3a8019f4695a5b89cf6e8ae44d7b1e46dc3b25

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
