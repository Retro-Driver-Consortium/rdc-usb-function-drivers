RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.4.0), 2026-12-06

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
  audio\98-me\rdcuaud.inf          11763  066ac63dfccf5e37046809c5174994dfcbf98cf93bedfd9b87b42656011184fd
  audio\98-me\rdcuaud.sys         130784  9a9f8d1071f18e861611d9ad854f399d87b3a5dc955e8906d2a9c1ca5cbcacda
  audio\nt-x64\rdcuaud.cat          2377  1006e5de051a32a30c4e8882702247b02783b781f92e1b2f5d106f5d9efc1933
  audio\nt-x64\rdcuaud.inf         11763  066ac63dfccf5e37046809c5174994dfcbf98cf93bedfd9b87b42656011184fd
  audio\nt-x64\rdcuaud.sys        168520  e1abcfe4c37acb8c890c6ab1fb4321cfd564a648c33bc16b165b39b3006d094d
  audio\nt-x86\rdcuaud.inf         11763  066ac63dfccf5e37046809c5174994dfcbf98cf93bedfd9b87b42656011184fd
  audio\nt-x86\rdcuaud.sys        130784  9a9f8d1071f18e861611d9ad854f399d87b3a5dc955e8906d2a9c1ca5cbcacda
  cdc\nt-x64\rdcucdc.inf            8099  0b55c3f330962e0e777525c421fdce889a35c2468d5fee16db5a390bfe40e1ea
  cdc\nt-x86\rdcucdc.inf            8099  0b55c3f330962e0e777525c421fdce889a35c2468d5fee16db5a390bfe40e1ea
  cdc\nt-x86\rdcucdcm.inf           8450  cff7400b001e49b619546e5cd6ff63359e1b336da7974b69b7b2565f238851be
  floppy\98-me\rdcuflp9.inf         1332  99e7d36ad98ed7079f018d8d9d91de1b3c00cd48c2ec6dbb827a4b9d8aa485b2
  floppy\98-me\rdcuflpm.inf         1240  3711dab2c6f73ef1240f4ab0c558f4ff8c818211ebfc047123960b90096eb3c7
  floppy\nt-x64\rdcuflpn.inf        1291  414517262c206577c380439493e773e4aad5d1a6684986897656aebc1c0108cc
  floppy\nt-x86\rdcuflpn.inf        1291  414517262c206577c380439493e773e4aad5d1a6684986897656aebc1c0108cc
  gamepad\98-me\rdcupad.sys        27136  7ff491c8daf40d9a3b148dae188cb9d4012b4ee4ac5b05bcddeac2b054ec371f
  gamepad\98-me\rdcupad9.inf       11079  e3b980f5c1a05b86611fe6d9d0f7823158177b1fdcfbcb854887e12d0af00e77
  gamepad\nt-x64\rdcupad.cat        2379  12c0b8cd53431a424958278e504ef1f96dfe56aebdc1f974fa53b8c291ba0f15
  gamepad\nt-x64\rdcupad.sys       36936  8447c5abb2e2d462848ff36c2268fa76a7c0f28e30905968c3d32a2c3e36eb13
  gamepad\nt-x64\rdcupadx.inf       7889  9806f1d4f4fdf513f1bf745cc9fca1b11eaabd49ac3eec59d0e0d7732dcd3c5f
  gamepad\nt-x86\rdcupad.sys       27136  7ff491c8daf40d9a3b148dae188cb9d4012b4ee4ac5b05bcddeac2b054ec371f
  gamepad\nt-x86\rdcupad2.inf      11063  c7883f48de6829fd01e847b4fdf80dd5f70b27266cc09bb4f208455d26cee317
  gamepad\nt-x86\rdcupadx.inf       7889  9806f1d4f4fdf513f1bf745cc9fca1b11eaabd49ac3eec59d0e0d7732dcd3c5f
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  ff2389cb68c94f747471e867779d33f7d459e5dc53f06226ed838acebf39dfee
  midi\98-me\rdcumidi.sys          55840  a8b62e586ad023ba8fd69b980550470eb6366983efe930e341a612a2cf64070c
  midi\nt-x64\rdcumidi.cat          2381  2461f8f5d81533cc042e4294f453a777c39c3f51d89c71de1d82bf207052683d
  midi\nt-x64\rdcumidi.inf          5356  ff2389cb68c94f747471e867779d33f7d459e5dc53f06226ed838acebf39dfee
  midi\nt-x64\rdcumidi.sys         67656  f604550d57ec6ded6d71600ce4294f2ce363a7f6f7e4f91fa84ffd1a9995bc95
  midi\nt-x86\rdcumidi.inf          5356  ff2389cb68c94f747471e867779d33f7d459e5dc53f06226ed838acebf39dfee
  midi\nt-x86\rdcumidi.sys         55840  a8b62e586ad023ba8fd69b980550470eb6366983efe930e341a612a2cf64070c
  network\nt-x64\rdcurnds.inf       2873  5546e0ef5e365707bc93be1bafdd38ed91a67d466e335c97426073ae800c4c4c
  network\nt-x86\rdcurnds.inf       2873  5546e0ef5e365707bc93be1bafdd38ed91a67d466e335c97426073ae800c4c4c
  printer\98-me\rdcuprmn.dll       28672  8b464205fd08646f60f6d9dc1b736838a992fda7d82e9506ec109369772ae6bb
  printer\98-me\rdcuprn.inf         2655  5e543d4c10bbdcaa3593a48f970aeaf7f5850154a6e5a6be7117c5c39e45ce18
  printer\98-me\rdcuprn.sys        45760  41cdfb3000bb182706a8b49186cdd6a720ba4968dc54544445b13b091fea0168
  printer\98-me\rdcuprnm.inf        1114  5079f426978131b7d30bbcfb3b0ecd40709d26109a253c5b0d33eca0d136bc92
  ptp\98-me\rdcuptpm.inf            1965  10392c136e1b672448487ef4d5d38b29501c00ba2c2063b2c489b77d5f8cd84c
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                        31745  a5bef4c8f4f19ae17ef7909052a490466951f13280b70f306c166a4d6890c2b2
  release-notes.md                 22221  20a12159ff5923058d169445ca031f73b98638d7a747b40dd4d37961659621b7
  serial\98-me\rdcuser.sys         73824  2fbadef0be13e9f2f071e59684bb4f9c2197a83856ccf89814d6979e8028e84b
  serial\98-me\rdcuser9.inf        10877  7a5a73753c83d49d3ed503f51625a07ade5267df7eaafebd4fa8c3a85620508e
  serial\nt-x86\rdcuser.sys        73824  2fbadef0be13e9f2f071e59684bb4f9c2197a83856ccf89814d6979e8028e84b
  serial\nt-x86\rdcuser2.inf        2644  e5a762f8f8ec5d3469562eff70b1b694a7f47bb5939ce7a385af5061b9e1576a
  storage\98-me\rdcumsc.inf         3899  305119a8e93aa87520132766871fe516b390eac04ba11f5dbab9d7c91afce8e5
  storage\98-me\rdcumsc.sys       245856  44db191ad17abba334c00ebc738849ca2336a0a7d6ac4b3258264ce14cd1d174
  storage\98-me\rdcumsio.inf        2004  2d963ab128974bf99efe904e1d6ede040feaf319c5c6f0690cbfc749b605b980
  storage\98-me\rdcumsio.pdr       15251  7e67044038647cd36bb9ba80d7f735eeb02d6f708b6cb1a81b8fe7a24de070f1
  storage\98-me\rdcurtsm.inf        2692  f4ab574d5566fe37e002d11114a8fd514bf0071df7ac156fe7728a15534c4678
  test\uac1\98-me\rdcuuac1.inf      4085  b0ff96b74952ed2916f0afe8d461f5983983708e7e602802a88deb1e94361cbf
  test\uac1\98-me\rdcuuac1.sys     68928  be869de79f786172399ee5c97e44a5ddee9ff964db48c28aea7a9995d449adf1
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  05525f875d05354579c4be6e7cd531a99e57d822b7ceccafe59dbf8dbd3dc77d
  uas\98-me\rdcuas.inf              5968  908d05d7eaff1cac9fbdc849422cfead3cacc559913b5d465552b8ae3c1be8fe
  uas\98-me\rdcuas.sys            184320  f118165f9db1774ed6229ded12e9eccd2ed4f11f9131fbbb7c93a26468acb7d2
  uas\98-me\rdcuasio.inf            2089  419e09d0146603f41ea622e435c037a4e8db060f06e363c1883abe2cb7fb5ce6
  uas\98-me\rdcuasio.pdr            7849  624c460fd39269e9e3f3d09dee39e5858914a90cc93c6df9513af334e4faad33
  uas\nt-x64\rdcuas.cat             2373  42bc7de9b1b499e85990aa8c580f5b4572423dfecc29c52f4d6b8bad2912a66d
  uas\nt-x64\rdcuas.inf             5968  908d05d7eaff1cac9fbdc849422cfead3cacc559913b5d465552b8ae3c1be8fe
  uas\nt-x64\rdcuas.sys           141896  48fbec62f8313a4a2d0438ef8045b50f98ddab527ea90965b6b06ae1daf9a0dd
  uas\nt-x86\rdcuas.inf             5968  908d05d7eaff1cac9fbdc849422cfead3cacc559913b5d465552b8ae3c1be8fe
  uas\nt-x86\rdcuas.sys           184320  f118165f9db1774ed6229ded12e9eccd2ed4f11f9131fbbb7c93a26468acb7d2
  video\98-me\rdcuvdu.sys          58976  aec04fe4879c25cd2e8ff03924c23f4ba7e1fcda84d8b11a3745ab3ffe97c9ef
  video\nt-x86\rdcuvdu.sys         58976  aec04fe4879c25cd2e8ff03924c23f4ba7e1fcda84d8b11a3745ab3ffe97c9ef

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
