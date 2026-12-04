RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1, version 0.1.3.0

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
  audio\98-me\rdcuaud.inf          11763  6d057baf40521d7c2e3c5a25f21c98e9965e0c4c851c0571614e14a815dab9fb
  audio\98-me\rdcuaud.sys         130528  e058648807081cac397b5392e733617513d09e0d3f3504589467b3628a72e42e
  audio\nt-x64\rdcuaud.cat          2377  ad5ae928059760df6f73f1a4a2213e198b755003dcad75805185758555d61a74
  audio\nt-x64\rdcuaud.inf         11763  6d057baf40521d7c2e3c5a25f21c98e9965e0c4c851c0571614e14a815dab9fb
  audio\nt-x64\rdcuaud.sys        168520  cb44027aeda528bcc49b44b4bace86586cfbe49ca926c9e5de60f5502e13c313
  audio\nt-x86\rdcuaud.inf         11763  6d057baf40521d7c2e3c5a25f21c98e9965e0c4c851c0571614e14a815dab9fb
  audio\nt-x86\rdcuaud.sys        130528  e058648807081cac397b5392e733617513d09e0d3f3504589467b3628a72e42e
  cdc\nt-x64\rdcucdc.inf            8099  2a9793e0d1e30729ca2c984ae07e80089894a67e45b4452fe824f543dec1dc95
  cdc\nt-x86\rdcucdc.inf            8099  2a9793e0d1e30729ca2c984ae07e80089894a67e45b4452fe824f543dec1dc95
  cdc\nt-x86\rdcucdcm.inf           8450  0a99f451d9418619d72b8cbcbf43847aec04ebee611aefc6b9b498874f7377ef
  floppy\98-me\rdcuflp9.inf         1332  2bc7cc8a281468a823f46f40307caaf5d80ca5d59510463ecab0f4fc8fac3190
  floppy\98-me\rdcuflpm.inf         1240  566af1144857fcedaf8395b39def413a792d6f9a867d8cf6b7bb9290b1ba5246
  floppy\nt-x64\rdcuflpn.inf        1291  b79a97a072bdf186825af43b3949ec1195116c2de6c1ef94835f883b3fc76afe
  floppy\nt-x86\rdcuflpn.inf        1291  b79a97a072bdf186825af43b3949ec1195116c2de6c1ef94835f883b3fc76afe
  gamepad\98-me\rdcupad.sys        27136  298c556776ca5fc1a3a050eb1fe086f1084f0c62e137cfa9aa1caf3f92e04e3d
  gamepad\98-me\rdcupad9.inf       11079  4c4d1a1867407004f93603980f2cd3e033f744061714dc767780f55b34fd758b
  gamepad\nt-x64\rdcupad.cat        2379  6338084aba4161ffbc76bdd5e88ff924390ea1f1b22d60713ad6cbe1b7283c6a
  gamepad\nt-x64\rdcupad.sys       36936  524625116cbab7ffc87ca8a042e14128af61b893a03686e573a6db7599372acb
  gamepad\nt-x64\rdcupadx.inf       7889  6675e8a8942b1ccf2acda5603abe8b524a95eec097358e0f99b13c6616084881
  gamepad\nt-x86\rdcupad.sys       27136  298c556776ca5fc1a3a050eb1fe086f1084f0c62e137cfa9aa1caf3f92e04e3d
  gamepad\nt-x86\rdcupad2.inf      11063  4d2db6c6bb4e975b4f05cee391ac78d6d173d0768b1703de862330967162abd3
  gamepad\nt-x86\rdcupadx.inf       7889  6675e8a8942b1ccf2acda5603abe8b524a95eec097358e0f99b13c6616084881
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  09b813efe2c818d03c079386a3ef1a524cee6462c7bd3b8656582f4a716e25b6
  midi\98-me\rdcumidi.sys          55584  9abbc29359909a75577d2c178112534880c34414fe014f221e90c0bcfaa5754c
  midi\nt-x64\rdcumidi.cat          2381  4816e23c48017581b20c4a025cf058add40f89925125041c1ba6155075b5eee2
  midi\nt-x64\rdcumidi.inf          5356  09b813efe2c818d03c079386a3ef1a524cee6462c7bd3b8656582f4a716e25b6
  midi\nt-x64\rdcumidi.sys         67656  e6c3922730a600d2479b50d1cbb4952a8236d40acea6798f2b427f121020213f
  midi\nt-x86\rdcumidi.inf          5356  09b813efe2c818d03c079386a3ef1a524cee6462c7bd3b8656582f4a716e25b6
  midi\nt-x86\rdcumidi.sys         55584  9abbc29359909a75577d2c178112534880c34414fe014f221e90c0bcfaa5754c
  network\nt-x64\rdcurnds.inf       2873  8fdc47920731d8bfb3756d1cec443055689df6b9ce5c52b40d73702f2aa4ae3e
  network\nt-x86\rdcurnds.inf       2873  8fdc47920731d8bfb3756d1cec443055689df6b9ce5c52b40d73702f2aa4ae3e
  printer\98-me\rdcuprmn.dll       28672  20d817a2dde385eb6fe727e1faff6c1b4b2445918b6d5f59f21e1a7f179733d6
  printer\98-me\rdcuprn.inf         2655  d1b5e0b17026690785d92fad7412108a29892f022fd5275742ecd12fdbfd0d91
  printer\98-me\rdcuprn.sys        45504  7014fdaf7c20e2cbc69ac1c4ad4fa655453d92f38b644e550377bb0e5780d04b
  printer\98-me\rdcuprnm.inf        1114  1831bd95c7f09486272da58c29ad2f3ae8c6743a8be84c10df58efcc2c82e6f5
  ptp\98-me\rdcuptpm.inf            1965  4e090101ff856db0cb8c60af695dcf0c982132fe0b82155e35f47cdaa70ceec3
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                        30858  eb3be125c6ade322569fe884a7b8be85860d8d814c8728b6043e081d1face973
  release-notes.md                 19884  ba74d150a6918afd200e87d59b27f320f162103232a19c356eba78dbb406efa7
  serial\98-me\rdcuser.sys         73568  14b7608d506198174dbb8ce998beaafa0c7ca3e9779d6495febf54cafe584645
  serial\98-me\rdcuser9.inf        10877  b28ad00f7c9dc37644c8202b172406f7e6a40382990ace22e8cb3b6ab9a0303d
  serial\nt-x86\rdcuser.sys        73568  14b7608d506198174dbb8ce998beaafa0c7ca3e9779d6495febf54cafe584645
  serial\nt-x86\rdcuser2.inf        2644  cdb774819bf195187751b871e11664579c682efcecb115d009b59f7f484efcd0
  storage\98-me\rdcumsc.inf         3604  1cd9400cbf868f33f0e94654e3ba7958f6dfa241abba40c22f0b9511d798f056
  storage\98-me\rdcumsc.sys       215776  54b12c4fa43fed1150c6f0eeee28599f0843ee682955175001b36a43a6e96eb7
  storage\98-me\rdcumsio.inf        2004  933e2138396952e7c61726321b5f548a5f94a57fa37f52bc53400aed4b4f3c3e
  storage\98-me\rdcumsio.pdr       15251  ede75259853cb764adddd856e2812083f8dd06eb1b7d8dbecacf877b1aa11721
  storage\98-me\rdcurtsm.inf        2397  7ccedb3e741be475a5f7012417aa7987ff8fbd5ddb8894fca2fce77c1d80b87b
  test\uac1\98-me\rdcuuac1.inf      4085  6f6e0ca2cffaf61133dc7b4cb1fb58d51dc86a0bc5a53421841146a3d7074c7b
  test\uac1\98-me\rdcuuac1.sys     68928  a8c9f27e515ab16d95f2c594e32e8ad531c290a8de51c56c25e60c3e32c57517
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  6fa81bc443f36684e752e78bd86a23de825a3108a515952b2ac895c87112229f
  uas\98-me\rdcuas.inf              5625  232523dcccbd87829d39f3848863b8aab5e823a1eb7a3622b3cb81d58097f21e
  uas\98-me\rdcuas.sys            160224  6d53fc35e9133825a45497f358cdcfb7f8e7135966d491f474f993bff71ef1ac
  uas\98-me\rdcuasio.inf            2089  810cee99b9b8dcf92fa71ffa04de65fde8bde5eeaa3af3047909403063bd49a2
  uas\98-me\rdcuasio.pdr            7849  0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44
  uas\nt-x64\rdcuas.cat             2373  8d5f1928a1ab5ebd0e67bc41d515332792377572331785dc1705691b6823db5f
  uas\nt-x64\rdcuas.inf             5625  232523dcccbd87829d39f3848863b8aab5e823a1eb7a3622b3cb81d58097f21e
  uas\nt-x64\rdcuas.sys           141384  28b218a9d3d64a946ee1f7ba91824af35fa015c5cc479b0c356665f1d4a6bb53
  uas\nt-x86\rdcuas.inf             5625  232523dcccbd87829d39f3848863b8aab5e823a1eb7a3622b3cb81d58097f21e
  uas\nt-x86\rdcuas.sys           160224  6d53fc35e9133825a45497f358cdcfb7f8e7135966d491f474f993bff71ef1ac
  video\98-me\rdcuvdu.sys          58688  36d78c3780963105fc687b1177008f6983100cdc4cfb94f724e65543c1b28bd2
  video\nt-x86\rdcuvdu.sys         58688  36d78c3780963105fc687b1177008f6983100cdc4cfb94f724e65543c1b28bd2

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
