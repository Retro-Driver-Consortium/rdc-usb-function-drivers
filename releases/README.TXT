RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.8.0), 2026-12-15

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
  audio\98-me\rdcuaud.inf          11763  362b89308fbaebf31c4b653081110e2f7830d0140f13dd2de4f6f6431c4b4bce
  audio\98-me\rdcuaud.sys         131264  45d9d3f6df5c9f40a04918a46f443dcbf659beb5f38dbb29864550b284277c4d
  audio\nt-x64\rdcuaud.cat          2377  3db09bc018ce9e4f490c8139c47fe63b1b31eacd563fdfb5bd14c383f90db07c
  audio\nt-x64\rdcuaud.inf         11763  362b89308fbaebf31c4b653081110e2f7830d0140f13dd2de4f6f6431c4b4bce
  audio\nt-x64\rdcuaud.sys        169032  c7f296ba0ee3dc67d28982c6a4d487c60e3dac1b172600cf5cdb2ddbf82d28ca
  audio\nt-x86\rdcuaud.inf         11763  362b89308fbaebf31c4b653081110e2f7830d0140f13dd2de4f6f6431c4b4bce
  audio\nt-x86\rdcuaud.sys        131264  45d9d3f6df5c9f40a04918a46f443dcbf659beb5f38dbb29864550b284277c4d
  cdc\nt-x64\rdcucdc.inf            9625  63d62166ed589b69860dfb98a12ee3f075243723371008e37421cc816a4f9e5a
  cdc\nt-x86\rdcucdc.inf            9625  63d62166ed589b69860dfb98a12ee3f075243723371008e37421cc816a4f9e5a
  cdc\nt-x86\rdcucdcm.inf           8450  66108688c05f4406245926c7e87da10a9cde693d574b8d86545688f26ffff753
  floppy\98-me\rdcuflp9.inf         1332  41168d59ccfbd0f88998e56b6901daf5a2054837029786c92860cf9bd1cd0e6f
  floppy\98-me\rdcuflpm.inf         1240  5b0e68980e4423b7fd4e953dee055e86ea137c7675922eb53b50bb10cb0d5026
  floppy\nt-x64\rdcuflpn.inf        1291  d2689b0b7a5742ddc384c7baf97b89f29235c80aa709e36b077c723f038c03a4
  floppy\nt-x86\rdcuflpn.inf        1291  d2689b0b7a5742ddc384c7baf97b89f29235c80aa709e36b077c723f038c03a4
  gamepad\98-me\rdcupad.sys        27136  6c6b8814e3a33314a9f4222dd9580f26e13aafbd90270a1dd9a03b695bdcd867
  gamepad\98-me\rdcupad9.inf       11079  ff52a57336df390b5d46ca555f319ea5c833a7539a05a21fc17fae2e086f6cad
  gamepad\nt-x64\rdcupad.cat        2379  577dee4878c27b4aa3271d33f6c2926cd2ac4a878977556b3a88eec45e872b88
  gamepad\nt-x64\rdcupad.sys       36936  d7806cad97e06a8d12d8c68ea155b8e0f520d01051b380935e34706459aa8c80
  gamepad\nt-x64\rdcupadx.inf       7889  1cfb9fa87b505d01d5bd011e550f883b78285006c7649a1890e7bf58cbbca278
  gamepad\nt-x86\rdcupad.sys       27136  6c6b8814e3a33314a9f4222dd9580f26e13aafbd90270a1dd9a03b695bdcd867
  gamepad\nt-x86\rdcupad2.inf      11063  5cebca6a729908e5108466cc75a6045f5939aa88514b2a1e8aeceb0a6dac6d8c
  gamepad\nt-x86\rdcupadx.inf       7889  1cfb9fa87b505d01d5bd011e550f883b78285006c7649a1890e7bf58cbbca278
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  90c9aed27943e71fce55d9c8ebe0b169fb0e1077004745436a77660901e4d79f
  midi\98-me\rdcumidi.sys          56352  2c5b52441a5f258a1a279406459d2d18dd7a4b6dcd505db597ddfbca9a2f1d8c
  midi\nt-x64\rdcumidi.cat          2381  370dc7ce37b42dcb699b485308b15fd062ef43c13fd430f6b2a81887c3a6d9fa
  midi\nt-x64\rdcumidi.inf          5356  90c9aed27943e71fce55d9c8ebe0b169fb0e1077004745436a77660901e4d79f
  midi\nt-x64\rdcumidi.sys         68168  9631ed4087b87d2b200bc9d00a984df26068023c1a1e2446f3bcc30a87c6b451
  midi\nt-x86\rdcumidi.inf          5356  90c9aed27943e71fce55d9c8ebe0b169fb0e1077004745436a77660901e4d79f
  midi\nt-x86\rdcumidi.sys         56352  2c5b52441a5f258a1a279406459d2d18dd7a4b6dcd505db597ddfbca9a2f1d8c
  network\nt-x64\rdcurnds.inf       2873  552cc3c500bb9b5c5dd877454baf8a9d7b09d4311b7a9b6b7cecae470b43305a
  network\nt-x86\rdcurnds.inf       2873  552cc3c500bb9b5c5dd877454baf8a9d7b09d4311b7a9b6b7cecae470b43305a
  printer\98-me\rdcuprmn.dll       28672  89ecf20d1aab622844a6c0b7cbf5251b677e20617e19f3e2d12e1c7c325f7d7a
  printer\98-me\rdcuprn.inf         2655  64811345a5f636190a570865f3059bfe5584db90e802b219d840451804475051
  printer\98-me\rdcuprn.sys        46240  f999ce32ad1b9ccbe4e31f356459e575d8c8288993b06465eb1b299c36ab0ada
  printer\98-me\rdcuprnm.inf        1114  39cd5f6764452ee94ce6f157ce384dab499002ee109ba38e11957a8398acb8bc
  ptp\98-me\rdcuptpm.inf            1965  ceda8537c0b61305bf530a80ab4589e3fdf50cfdee59a40ca0c2a8d2f9555c9a
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9698  c9809bb9dd1e747ca28cc2a634e0c728036c191e65743ef8b8b79622ea5a87a0
  release-notes.md                 33792  638071f8606b38f7971113373fb80eb51c42e6b00db7da3f78483d1f88982089
  serial\98-me\rdcuser.sys         74560  11b1c062005ede9ca7b06d1a76b29f7250223d6bdc4ec9cccf354dced207b2d8
  serial\98-me\rdcuser9.inf        11967  be452387abd43c3b7146c00a6e19a2f0a6ec32c455665de75c302f4ce85491a8
  serial\nt-x86\rdcuser.sys        74560  11b1c062005ede9ca7b06d1a76b29f7250223d6bdc4ec9cccf354dced207b2d8
  serial\nt-x86\rdcuser2.inf        2644  ff0f70ae7a2fe36980a84ab78930acf14364abb2347627d28e01a25f41783886
  storage\98-me\rdcumsc.inf         3899  40288e183280a36a272da93aac3dac75ce1e2611ade5e4c4fe03ecfff95f3d75
  storage\98-me\rdcumsc.sys       250816  7951168eb78ea708970947aefe7b118b250e59026a31a901ba8effbf6c19c6fa
  storage\98-me\rdcumsio.inf        2004  54636c823360e6bf163765981f6d8e484e4985d49f5829068cf566b2ab422b25
  storage\98-me\rdcumsio.pdr       15251  9a24bf93548b24fb0e1640da1101ceed81c7ff5b01894a05e3db3e61f918d8f6
  storage\98-me\rdcurtsm.inf        2692  1631c8e0b8a1fb0554b1c3a593d77b79ec68b03430875ceae9e08898b4cee2c1
  test\uac1\98-me\rdcuuac1.inf      4085  14567101828610367983bc00d5cce651b7f2239a02cbde73f4bf079c907544ce
  test\uac1\98-me\rdcuuac1.sys     68928  70b12d4ee3be37e4b6c99f11d6359ef29603c6fbcd55c70359b781289712e34e
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  73a19346fd705e45853f7e41f298b5ec7d36b8a695e13540c1283e6968467172
  uas\98-me\rdcuas.inf              5968  0295ca444c783ceab3a2954f63a987594dcc607f1d732e325d597780d71a8091
  uas\98-me\rdcuas.sys            193088  a7f42aad678036946ed87a4836ffa0d7260da983bb571f5b6c4c8de4446d6961
  uas\98-me\rdcuasio.inf            2089  8257eae1e821f9fd47522e331fb10a698f1aadc277b38c553ebc55886a98bf34
  uas\98-me\rdcuasio.pdr            7849  6f312fcf186703351c460a171fbfb1967cd652456f5232b2c0c9472506f55b88
  uas\nt-x64\rdcuas.cat             2373  2fe749828c4f9ceb877f08c3c63fac82b85991422ddf39e91b71204faf6d3a73
  uas\nt-x64\rdcuas.inf             5968  0295ca444c783ceab3a2954f63a987594dcc607f1d732e325d597780d71a8091
  uas\nt-x64\rdcuas.sys           142920  ed59f1a86c5e256ccaf52230cbbd55fc3fd72532057107cfb49c40620f2b726c
  uas\nt-x86\rdcuas.inf             5968  0295ca444c783ceab3a2954f63a987594dcc607f1d732e325d597780d71a8091
  uas\nt-x86\rdcuas.sys           193088  a7f42aad678036946ed87a4836ffa0d7260da983bb571f5b6c4c8de4446d6961
  video\98-me\rdcuvdu.sys          59808  3f3cafe9608e85c857e1e1611973d012fd73a70375aedf86a677319df38ab2d8
  video\nt-x86\rdcuvdu.sys         59808  3f3cafe9608e85c857e1e1611973d012fd73a70375aedf86a677319df38ab2d8

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
