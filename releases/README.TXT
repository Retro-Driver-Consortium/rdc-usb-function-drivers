RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.9.0), 2026-12-18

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
  audio\98-me\rdcuaud.inf          11763  e22957e6b4d146044b2da160e9342b296fc15cf3a9fcdcc550763e982927203d
  audio\98-me\rdcuaud.sys         134240  6a69a0cf283a3aa731e2ef712b9007bf34a132f510ac1b0607ce044bc2972666
  audio\nt-x64\rdcuaud.cat          2377  15be5bfec7aec1212199828fcf21b52bb541c5e715f96923e4b0ea6f72c96a52
  audio\nt-x64\rdcuaud.inf         11763  e22957e6b4d146044b2da160e9342b296fc15cf3a9fcdcc550763e982927203d
  audio\nt-x64\rdcuaud.sys        172616  877dab4395144dc741187e6314d605b85d5778f83f8e2a35cf1f1b580c303096
  audio\nt-x86\rdcuaud.inf         11763  e22957e6b4d146044b2da160e9342b296fc15cf3a9fcdcc550763e982927203d
  audio\nt-x86\rdcuaud.sys        134240  6a69a0cf283a3aa731e2ef712b9007bf34a132f510ac1b0607ce044bc2972666
  cdc\nt-x64\rdcucdc.inf            9625  ec84d5a20e309b73b0557d5caaa729282431afb83bb4efbc9ca51f7076742146
  cdc\nt-x86\rdcucdc.inf            9625  ec84d5a20e309b73b0557d5caaa729282431afb83bb4efbc9ca51f7076742146
  cdc\nt-x86\rdcucdcm.inf           8450  1a75bde22040b26909117940c1811cd26645202112d0dd997ba7a49e21bbb8ec
  floppy\98-me\rdcuflp9.inf         1332  e331962333c837f4098984702b0e39cb87803a828a6e2abcf2e38fb997f88a27
  floppy\98-me\rdcuflpm.inf         1240  c0fbbc532e0bec6b6a82126d04ffe36726392a7b314e77ebfa8e057b48d937f3
  floppy\nt-x64\rdcuflpn.inf        1291  ee194bc7cda3e738538e586f154529a6bb74c298da2073f3a1157232019cf0d6
  floppy\nt-x86\rdcuflpn.inf        1291  ee194bc7cda3e738538e586f154529a6bb74c298da2073f3a1157232019cf0d6
  gamepad\98-me\rdcupad.sys        27136  243acdf1f3eb9801136a86f12826d66de2ca53f769f8e12a07e2743ea8848861
  gamepad\98-me\rdcupad9.inf       11079  a831e0ba3ba57730e2a73025a39c1c6ba06b229143b71788b26a7f927112bea6
  gamepad\nt-x64\rdcupad.cat        2379  3d50a5ea5529eea02382d66f2cee653e531630e1b02ff6870992ea53f9062abc
  gamepad\nt-x64\rdcupad.sys       36936  257660d852eac5eb3fe0f646dddd74f15de5618c5dbe6cbd9f6fd6167bf29090
  gamepad\nt-x64\rdcupadx.inf       7889  05bd9ad544858764b3ebab81794cf79f524328cfb4fcf2e9c771ba53d21bc659
  gamepad\nt-x86\rdcupad.sys       27136  243acdf1f3eb9801136a86f12826d66de2ca53f769f8e12a07e2743ea8848861
  gamepad\nt-x86\rdcupad2.inf      11063  5e627df5bff27912f9ed3de3a343678dbf31f61eefb5b7b7dc3afd9406cbf90c
  gamepad\nt-x86\rdcupadx.inf       7889  05bd9ad544858764b3ebab81794cf79f524328cfb4fcf2e9c771ba53d21bc659
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  52225fdb29d828026632ee9d4f39038160b156c023f01ecef02fcb7f803dbc21
  midi\98-me\rdcumidi.sys          58944  186096577d59dcf039fd05c12ecb5553d0113380b7962c4212e4a48a508bc48f
  midi\nt-x64\rdcumidi.cat          2381  25f907264e979a58bd75382cbe10b0226cfbcc779541ab2737655b02f21ad671
  midi\nt-x64\rdcumidi.inf          5356  52225fdb29d828026632ee9d4f39038160b156c023f01ecef02fcb7f803dbc21
  midi\nt-x64\rdcumidi.sys         71752  2ff543bf030409c9218cda837623ac9ed5ee6a1cae089d188d0a19502853d382
  midi\nt-x86\rdcumidi.inf          5356  52225fdb29d828026632ee9d4f39038160b156c023f01ecef02fcb7f803dbc21
  midi\nt-x86\rdcumidi.sys         58944  186096577d59dcf039fd05c12ecb5553d0113380b7962c4212e4a48a508bc48f
  network\nt-x64\rdcurnds.inf       2873  964813e7ef5affc7a3fa4f7d314a88ca0180522c292dbbaa4fba878690b581ee
  network\nt-x86\rdcurnds.inf       2873  964813e7ef5affc7a3fa4f7d314a88ca0180522c292dbbaa4fba878690b581ee
  printer\98-me\rdcuprmn.dll       28672  ed84d7312a813775ee97c72303d9333c8a871c6368c751a69bf5c5a54296347d
  printer\98-me\rdcuprn.inf         2655  ae0ab63f7b0be92a7cf2dfe179d2b2de40df8f6ccd57b745c385ed5eb8785c9e
  printer\98-me\rdcuprn.sys        47968  70fcc016343e2d952b9551e8a39424c4bcf64733dd1cefcf37d5f415ae2c4860
  printer\98-me\rdcuprnm.inf        1114  3a8a677e599011d7285b10dc92798c261063753dc630b1b1e247b35615b42990
  ptp\98-me\rdcuptpm.inf            1965  c796250918fb94bf540b8b0be8c5fa86418888644695073b22bd75e164938a7d
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9698  87d64e798bb671f5117d92678785db28edecbf0f4ee291648a935b15fe11c207
  release-notes.md                 39449  dd4fc534efed374126a028b124b34cb1ac1b6d045a1938defa4504b94984f19d
  serial\98-me\rdcuser.sys         76256  47e18292856a8986e7518131a0ffb170e6906e29f05bc260d841f8be29b6616a
  serial\98-me\rdcuser9.inf        11967  b86b4cd003751bfdf4b225e4ca1305377a0468817cff7f54f96174bfaca386d6
  serial\nt-x86\rdcuser.sys        76256  47e18292856a8986e7518131a0ffb170e6906e29f05bc260d841f8be29b6616a
  serial\nt-x86\rdcuser2.inf        2644  6c455f0576182aed08079b81a9271cf06aa8b1b10a28e7b76ab5da84f8d46b2b
  storage\98-me\rdcumsc.inf         3899  f7edb5a3e456c225693a51f6158de29b0d3b29c78ea04ab0e6cce78e23c0eacb
  storage\98-me\rdcumsc.sys       253792  1c9b697d235a86bf4dd18f955d2f3524d547d61bb71911bcb037dac364494281
  storage\98-me\rdcumsio.inf        2004  4e86e6def19356bc002ccb10e88664c145cfbf1a4670f32d4a74d9683f6e6c6f
  storage\98-me\rdcumsio.pdr       15251  8b082f7e8274bdbc27123b4549c96b8a44a6b392a32144c5391290052922880a
  storage\98-me\rdcurtsm.inf        2692  9672099a615be0fd8dcf528050291ea78c07b9c036ea7cfc6799ca3e22a8867a
  test\uac1\98-me\rdcuuac1.inf      4085  6232ae02838f41aec28277de7dd68b77a788821e67cddcc90153bd753ab9c2b1
  test\uac1\98-me\rdcuuac1.sys     68928  5c9ebaec43b5f3b00f52aa800b92a36febf7982f3aa8d152c6314898d21f9fdf
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  20a98963655320259ac7977ce923df29f7a355f0d02e5497efe7056bd6479ab5
  uas\98-me\rdcuas.inf              5968  e8045a6448e6a4379eabea958079b25468dbf40224b05b4e2f314c41814971a7
  uas\98-me\rdcuas.sys            195168  f5bd30a5670f76ff7a055cd37d3bb47c39a9df50725aecc1a55668d5e738b484
  uas\98-me\rdcuasio.inf            2089  6253ba9a67a834c2058be130cd96f5934833c8f0bddbf93b4fa994cebaf33671
  uas\98-me\rdcuasio.pdr            7849  bc3570f50d7deb88ea56305af62c98066ad8d4dc318a6c178c2de4a21bc05d21
  uas\nt-x64\rdcuas.cat             2373  184fecca947f32ba65bd238fb120518a47d9369d9db9d4a1ca6a6d97c9c8e493
  uas\nt-x64\rdcuas.inf             5968  e8045a6448e6a4379eabea958079b25468dbf40224b05b4e2f314c41814971a7
  uas\nt-x64\rdcuas.sys           144968  db3f326c00723ff9eba6b38d4b49e963e4156474a1ad4f62d373415d57588cbd
  uas\nt-x86\rdcuas.inf             5968  e8045a6448e6a4379eabea958079b25468dbf40224b05b4e2f314c41814971a7
  uas\nt-x86\rdcuas.sys           195168  f5bd30a5670f76ff7a055cd37d3bb47c39a9df50725aecc1a55668d5e738b484
  video\98-me\rdcuvdu.sys          62208  48ba232cc4bb6ac1f4fedb8b4d3ad4abd1b6fd3f568d6b7c842cccd2840a7eb1
  video\nt-x86\rdcuvdu.sys         62208  48ba232cc4bb6ac1f4fedb8b4d3ad4abd1b6fd3f568d6b7c842cccd2840a7eb1

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
