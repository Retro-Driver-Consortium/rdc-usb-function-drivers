RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.7.0), 2026-12-14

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
  audio\98-me\rdcuaud.inf          11763  b8c8e8093ea9beda64bf70bc1283da5287384cede9eb415079db697cb1c964f2
  audio\98-me\rdcuaud.sys         131232  41ec3d7630f6a535030ce1832f1f097cb79022a464717a45e5c035ee9110f1ff
  audio\nt-x64\rdcuaud.cat          2377  da75b9629386632b651d549695ef826a53deaed84ca8c5a8127beb0d37a66281
  audio\nt-x64\rdcuaud.inf         11763  b8c8e8093ea9beda64bf70bc1283da5287384cede9eb415079db697cb1c964f2
  audio\nt-x64\rdcuaud.sys        169032  347aa6ff7827ebe09e800281b5ef162996bf233afce7f7f02c6aff3bec868c44
  audio\nt-x86\rdcuaud.inf         11763  b8c8e8093ea9beda64bf70bc1283da5287384cede9eb415079db697cb1c964f2
  audio\nt-x86\rdcuaud.sys        131232  41ec3d7630f6a535030ce1832f1f097cb79022a464717a45e5c035ee9110f1ff
  cdc\nt-x64\rdcucdc.inf            9625  2878038e4bd3fc80fff955874111917ca51e0a208e67d5f79abba8f24d161016
  cdc\nt-x86\rdcucdc.inf            9625  2878038e4bd3fc80fff955874111917ca51e0a208e67d5f79abba8f24d161016
  cdc\nt-x86\rdcucdcm.inf           8450  de3b04bf1ac04fa37c25f308da4ef8fe220577a9d29323275bed3fd3ba420c3b
  floppy\98-me\rdcuflp9.inf         1332  3ff7f39bda10e84288676415248ec532bf163946a5d49f9f369bb17c13daf42a
  floppy\98-me\rdcuflpm.inf         1240  9ed289bbda97fc8dafe1393cf0ae60bee63e327489b7fe19703480ae78c798bf
  floppy\nt-x64\rdcuflpn.inf        1291  0ec7450f3aa51384a63a7378e388efa727192ab44328ddc1557c7485dd3bf23d
  floppy\nt-x86\rdcuflpn.inf        1291  0ec7450f3aa51384a63a7378e388efa727192ab44328ddc1557c7485dd3bf23d
  gamepad\98-me\rdcupad.sys        27136  e6509a204b8a53e7b1efad36d19717d100cf4923e7edcdef5ccf82dff819b012
  gamepad\98-me\rdcupad9.inf       11079  d7b82c7682b40ddec6844b234146207667f8971d7819234ebf3dedbd4f934756
  gamepad\nt-x64\rdcupad.cat        2379  5eb59ccb7253c170401bda5792f58b8d97c4affdffbb26405ece89ecb431bd7c
  gamepad\nt-x64\rdcupad.sys       36936  22f1ecfb082ac8cb94fb75744a3d36fd019682f74031698d3db29ec473abfa97
  gamepad\nt-x64\rdcupadx.inf       7889  65940388ba88b9905d3ccdbd842f98d78eeeb15e71bc8908bab6c605e3d23a91
  gamepad\nt-x86\rdcupad.sys       27136  e6509a204b8a53e7b1efad36d19717d100cf4923e7edcdef5ccf82dff819b012
  gamepad\nt-x86\rdcupad2.inf      11063  b5e91921459d6df97c761e4c589b0a75edf270ecd4798ec230d779fd2a79045c
  gamepad\nt-x86\rdcupadx.inf       7889  65940388ba88b9905d3ccdbd842f98d78eeeb15e71bc8908bab6c605e3d23a91
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  853a618ada26a05d8f84dcbefd700a11c97649f2a41218c788213b9c80ff5bd7
  midi\98-me\rdcumidi.sys          56288  4b3173db3fc43ef443af52fc78e10be07f2992bc5486456c9a777ab2eb39d48d
  midi\nt-x64\rdcumidi.cat          2381  cdb900820e4ab043e10b54eda6d475bf873c1e42e1a8b9cc1d9859bc59aa0356
  midi\nt-x64\rdcumidi.inf          5356  853a618ada26a05d8f84dcbefd700a11c97649f2a41218c788213b9c80ff5bd7
  midi\nt-x64\rdcumidi.sys         68168  4998e51ecda374210ce10b77c0aceddf9b2a8e0b332394baaff627e6abce221a
  midi\nt-x86\rdcumidi.inf          5356  853a618ada26a05d8f84dcbefd700a11c97649f2a41218c788213b9c80ff5bd7
  midi\nt-x86\rdcumidi.sys         56288  4b3173db3fc43ef443af52fc78e10be07f2992bc5486456c9a777ab2eb39d48d
  network\nt-x64\rdcurnds.inf       2873  fb4254cac1c3b0f8b62b3253b41ceeb4a5bf286eefa43eea639bf390a3063543
  network\nt-x86\rdcurnds.inf       2873  fb4254cac1c3b0f8b62b3253b41ceeb4a5bf286eefa43eea639bf390a3063543
  printer\98-me\rdcuprmn.dll       28672  e70615a2ef52e3143763424d656418aae6046323a8976cd19baa15cdcac7a223
  printer\98-me\rdcuprn.inf         2655  a8e8f54d579619a667172cfcfce4d03586bcb02f5ad935500d31b24ea04f55c7
  printer\98-me\rdcuprn.sys        46176  d788bbd716aacb268670cf0449990c02704e486373583947107d6200b3b2e38e
  printer\98-me\rdcuprnm.inf        1114  5f014c53e9e7db52d968e650fc5b176f3499efff1091a0ccbf1ed55a563f4aa1
  ptp\98-me\rdcuptpm.inf            1965  5b2b0532c0464d6a1594825227f2251e0d1126995d3d8b8a653b7731a49bc072
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9698  e347a4667a70b564826556d80c7050864f5b9c2e2d94834df2dad25b3c5c2baf
  release-notes.md                 31890  cdf94ed259262663736ca8430341905f4404261bb505c2157a49f1f405955dd8
  serial\98-me\rdcuser.sys         74528  406c723a64dedbf42ff4577bc767b11f697570f4e67c9ad81de48891965a7421
  serial\98-me\rdcuser9.inf        11967  8bc5d4935ca0955fdf87cd627eaeaa74c981e44cf9bca2411c8cf7adcb3939b7
  serial\nt-x86\rdcuser.sys        74528  406c723a64dedbf42ff4577bc767b11f697570f4e67c9ad81de48891965a7421
  serial\nt-x86\rdcuser2.inf        2644  befe536712a444b767b9b8bf7bfbaeedef41d6a5172b6da2fc119a81311b4e65
  storage\98-me\rdcumsc.inf         3899  60acaa6a84ebb8345261d510e3814c4ede3d6dd488720dd8d67fa4596d20d6be
  storage\98-me\rdcumsc.sys       248608  c4076aa27ddd53f541c0a0c1bce953367a42577ca72da105010afa572f65be2d
  storage\98-me\rdcumsio.inf        2004  01ad35d0aa05e724240bffb7928d5730a44f22f74245736c1f2d59ab67c3df33
  storage\98-me\rdcumsio.pdr       15251  465d95f6553a38fc3939a7a2cf6391edd8094c340e68262e07e99384cd001170
  storage\98-me\rdcurtsm.inf        2692  b758e44888942e3c77f13b54955689b2e9708dc7945b4681eb7850104a9a936a
  test\uac1\98-me\rdcuuac1.inf      4085  529a09adb202bfce870742edfda4f29fdbdd0939fa320ccbe6abc79a8db659ab
  test\uac1\98-me\rdcuuac1.sys     68928  410055752588bda2ea7523c7d4526a925f44192073f5557d91eb80cb2b971cc2
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  e4cd16c01ca562700148066b5ab4a0eb4f58e9d379d9933fcb3ab2269586a904
  uas\98-me\rdcuas.inf              5968  3d36ef315360f789df04a9013e578f88cdf3c385626c0ba8abe98dd1fd3d0307
  uas\98-me\rdcuas.sys            186848  3ea10407417c893cc30fbaf7df6b9408b39289b058b15f9bcc27a80a27b71897
  uas\98-me\rdcuasio.inf            2089  487de53bd4ecedaf343e977f9c68a8c772947925cfb7d3d44a11d1b77d1a773f
  uas\98-me\rdcuasio.pdr            7849  4cf1951a521be518c7ce299dbf0b95429d5e5d4590a9e132f17f05481c28edf2
  uas\nt-x64\rdcuas.cat             2373  054d058af7c1195b1f83121810568adfb295327f3f8bd7204d3bf9c70031ac5c
  uas\nt-x64\rdcuas.inf             5968  3d36ef315360f789df04a9013e578f88cdf3c385626c0ba8abe98dd1fd3d0307
  uas\nt-x64\rdcuas.sys           142920  de4ad0bc690c059f1a94febce3afe3810d96f89925f088d18d2c91762ab421c1
  uas\nt-x86\rdcuas.inf             5968  3d36ef315360f789df04a9013e578f88cdf3c385626c0ba8abe98dd1fd3d0307
  uas\nt-x86\rdcuas.sys           186848  3ea10407417c893cc30fbaf7df6b9408b39289b058b15f9bcc27a80a27b71897
  video\98-me\rdcuvdu.sys          59776  d814b50f67cdcf1393d90383546506537333fbb418b73e5572acae9bd2ecc84d
  video\nt-x86\rdcuvdu.sys         59776  d814b50f67cdcf1393d90383546506537333fbb418b73e5572acae9bd2ecc84d

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
