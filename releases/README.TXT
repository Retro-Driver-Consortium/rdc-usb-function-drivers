RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.6.0), 2026-12-11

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
  audio\98-me\rdcuaud.inf          11763  8cb175cdfe4702c1aa5c57984dc5f4473b237e2a19fd32fa15c2b734492f055e
  audio\98-me\rdcuaud.sys         131168  c1fd20972760b2f03aa4cec872f2742bf06d981c8638bbc4fd4c83c446f3aacc
  audio\nt-x64\rdcuaud.cat          2377  a806899d8620353c65ad697baa79ea3e65603a86b02eaeaf9f092729dad53c13
  audio\nt-x64\rdcuaud.inf         11763  8cb175cdfe4702c1aa5c57984dc5f4473b237e2a19fd32fa15c2b734492f055e
  audio\nt-x64\rdcuaud.sys        169032  507c44d155abbeeb46b281998ec3c617eaaab0017e2ebf6771cc5dcb5facd2bd
  audio\nt-x86\rdcuaud.inf         11763  8cb175cdfe4702c1aa5c57984dc5f4473b237e2a19fd32fa15c2b734492f055e
  audio\nt-x86\rdcuaud.sys        131168  c1fd20972760b2f03aa4cec872f2742bf06d981c8638bbc4fd4c83c446f3aacc
  cdc\nt-x64\rdcucdc.inf            9625  08133ad4904353ff3045ee29e7a39124c7fb767c3a9fa79c691e3502c7efe92a
  cdc\nt-x86\rdcucdc.inf            9625  08133ad4904353ff3045ee29e7a39124c7fb767c3a9fa79c691e3502c7efe92a
  cdc\nt-x86\rdcucdcm.inf           8450  c2e7b67a45fcd001504bdcc7d22ac65f252a95aefad3fd345c995a448c8d910b
  floppy\98-me\rdcuflp9.inf         1332  5215c6509eb983dd633feafb3daaafca25003b63899deabd79740450a1ffe0e1
  floppy\98-me\rdcuflpm.inf         1240  e1b380dd481f36e6e64063ba0bb525887c647d51a04f94ca7adf151f68bc7f0e
  floppy\nt-x64\rdcuflpn.inf        1291  2f67ee501462aef8267edb38a490268b640bbc24437ccb18d5bccb37ed8ce3ee
  floppy\nt-x86\rdcuflpn.inf        1291  2f67ee501462aef8267edb38a490268b640bbc24437ccb18d5bccb37ed8ce3ee
  gamepad\98-me\rdcupad.sys        27136  c375b994e0b6a048254fefdc257717a0b8ee72879bc9ce27e99f86e887cf232e
  gamepad\98-me\rdcupad9.inf       11079  c7e6e7d88b6ba29e7de270c21aacdc05560200b192178140d7b7a0389a90e028
  gamepad\nt-x64\rdcupad.cat        2379  0f7427d28f7afb1abfec70e8e2037209455b59e71c02830794bb85e7f89b232b
  gamepad\nt-x64\rdcupad.sys       36936  b7d01b207ba1c599cdf4335609dad05456f8d318dddfca08bf228d2c26974f8a
  gamepad\nt-x64\rdcupadx.inf       7889  8f85e552841a99ee2b0de532e23ca3a437125d71e33f254ba67d44122bf4fe90
  gamepad\nt-x86\rdcupad.sys       27136  c375b994e0b6a048254fefdc257717a0b8ee72879bc9ce27e99f86e887cf232e
  gamepad\nt-x86\rdcupad2.inf      11063  a9de62c13e88aaebf5427488780f33798f17f929de5fe6cc5b9c79bc54c7abbc
  gamepad\nt-x86\rdcupadx.inf       7889  8f85e552841a99ee2b0de532e23ca3a437125d71e33f254ba67d44122bf4fe90
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  444d723aedb288d1a3a21fe484f94171bc16319d35f139f7f51ea4024bc65177
  midi\98-me\rdcumidi.sys          56224  2492896e4a0b27fd0e74e901be1f54581e58d150747f9ab6a5fa27e944390369
  midi\nt-x64\rdcumidi.cat          2381  6630992c0c337a20d43c7beb1e177e804d4bf4275ea5520c1fe11557670827c6
  midi\nt-x64\rdcumidi.inf          5356  444d723aedb288d1a3a21fe484f94171bc16319d35f139f7f51ea4024bc65177
  midi\nt-x64\rdcumidi.sys         68168  f190b298d6f7c44d6ca5a5b5bd395795aee538be6272e052bc7bee6d3f736373
  midi\nt-x86\rdcumidi.inf          5356  444d723aedb288d1a3a21fe484f94171bc16319d35f139f7f51ea4024bc65177
  midi\nt-x86\rdcumidi.sys         56224  2492896e4a0b27fd0e74e901be1f54581e58d150747f9ab6a5fa27e944390369
  network\nt-x64\rdcurnds.inf       2873  37248bf9c67fadd2ac9639acf547f464eda771092faef83eddc150062a02db1c
  network\nt-x86\rdcurnds.inf       2873  37248bf9c67fadd2ac9639acf547f464eda771092faef83eddc150062a02db1c
  printer\98-me\rdcuprmn.dll       28672  97b55fe6b64d4014772c60f094eb10923c70f816249a8a1e407ddc78b6e0a789
  printer\98-me\rdcuprn.inf         2655  41cc8258bba2d5a998aea79ee9e4a45dd8d1f3311f156d00dd0a5122930bc754
  printer\98-me\rdcuprn.sys        46112  1bc4867e37bd92c7fa2286d8792aa48bebb860a48c1bd6cc103002bbaaedc94e
  printer\98-me\rdcuprnm.inf        1114  772e4ce635a9341be2ed6c9b8d441e480e6a54d07d0f1d314d2544635818b50f
  ptp\98-me\rdcuptpm.inf            1965  de9763860048a94a223be08fd40e4542e5e95b25e0b2e953761b704c79872650
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                        32768  147f4fc94d1d3cd4f8700411780750a955efb0bf6315dc34eb91c849577f6f8c
  release-notes.md                 25970  07338d2f21848d7f84a71f25b288d0d3aaface7519be675f9884b0e914937348
  serial\98-me\rdcuser.sys         74464  edf4cb31dc3c2cc6ab00d2dbd0171d9126d6424d8e84a0753db30eb771380278
  serial\98-me\rdcuser9.inf        11967  b9ecb6c85ef180196aeecdb0c91a4012357082778eccc27d84794e8bd6a6f1c1
  serial\nt-x86\rdcuser.sys        74464  edf4cb31dc3c2cc6ab00d2dbd0171d9126d6424d8e84a0753db30eb771380278
  serial\nt-x86\rdcuser2.inf        2644  65b7fe1535bd16ce0d675d0027881b02ff7a0c4284e395e5425cc8bff72d7298
  storage\98-me\rdcumsc.inf         3899  2196861420dae322208214ad5b99f85e9a8ad6abd13327f1cf5886b62d84e5db
  storage\98-me\rdcumsc.sys       246944  7093fd7459f8c15c82fb03412bc4b8c2f64c421110708a879bb1f79367e43842
  storage\98-me\rdcumsio.inf        2004  56b30af2477a29002fdf16aade772270fde7b20d959817a3b496cef1da5d609e
  storage\98-me\rdcumsio.pdr       15251  3d0d72feaafbfe85d165e11fb5f3652824408f27455a52ac8e27c82a1e77357f
  storage\98-me\rdcurtsm.inf        2692  ed1a51c611b4342dee417ea54c6983dc7224a4313eabd5dfb4f098639c572f15
  test\uac1\98-me\rdcuuac1.inf      4085  1035436d8d905349bbfe3cf8ad62f755155e8de957ce64a7f4ee0ccec70b0caa
  test\uac1\98-me\rdcuuac1.sys     68928  15a94110e4de4a3d4fba8dd1418995aeb48bbe5f136720fd09f37ce4ab7294ef
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  d84477e0fd8e98f5b601216ad49439a19192a169d8c85d82f8268cf1b3e6817d
  uas\98-me\rdcuas.inf              5968  73c0cbfcd3871809aff2a186f8e5bae78da8807bfc9bf3dedb1eec84db8a4ad0
  uas\98-me\rdcuas.sys            185376  f3860ed14f6e0c056ccfcbf2d10745137e38a602109921fd0f984b09d6b28e59
  uas\98-me\rdcuasio.inf            2089  81fba512836512967b7ecf53277faf93b1c499662854d484956dd0d66d94f231
  uas\98-me\rdcuasio.pdr            7849  3ea149ee2ce286c7f7d811740599685cd53c227160bb35d3c0dfc9e66d98a01e
  uas\nt-x64\rdcuas.cat             2373  6e09a762c84d8a3a66e1c65841026a3b6b72d236be0b3434a9bb425df73d121e
  uas\nt-x64\rdcuas.inf             5968  73c0cbfcd3871809aff2a186f8e5bae78da8807bfc9bf3dedb1eec84db8a4ad0
  uas\nt-x64\rdcuas.sys           142408  bb4b54d7a4a522cbf2ff6384d5e69e300f6f3af77ebfb389edfc3241e7300e94
  uas\nt-x86\rdcuas.inf             5968  73c0cbfcd3871809aff2a186f8e5bae78da8807bfc9bf3dedb1eec84db8a4ad0
  uas\nt-x86\rdcuas.sys           185376  f3860ed14f6e0c056ccfcbf2d10745137e38a602109921fd0f984b09d6b28e59
  video\98-me\rdcuvdu.sys          59712  8170b8ff7730a1859b3cc29a2aabc33777d0a93177ddb4111b66dea1fa17a21b
  video\nt-x86\rdcuvdu.sys         59712  8170b8ff7730a1859b3cc29a2aabc33777d0a93177ddb4111b66dea1fa17a21b

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
