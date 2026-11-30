RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.1.0), 2026-11-30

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

The rdc-usb-windows 0.1.1.0 installer offers the audio driver in
USBDRV\audio with its option unticked.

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
  audio\98-me\rdcuaud.inf           8742  6fb585ac39336bd7ddf6dade56103103566228980170a34682b23c9bb1f99bd8
  audio\98-me\rdcuaud.sys         125376  bb3a8f977edebf9831c300f927c5f5c4d850bb9ee917d9b1e2d73c058c8fe700
  audio\nt-x64\rdcuaud.cat          2377  9f05b273668a037af134a5843ebaaf4768370c58b143d121ffbb0e3020d5f2be
  audio\nt-x64\rdcuaud.inf          8742  6fb585ac39336bd7ddf6dade56103103566228980170a34682b23c9bb1f99bd8
  audio\nt-x64\rdcuaud.sys        168008  1b86a6bbef9974a65369360e13276c06a99952fe91a4c659ae3997efc8b372e4
  audio\nt-x86\rdcuaud.inf          8742  6fb585ac39336bd7ddf6dade56103103566228980170a34682b23c9bb1f99bd8
  audio\nt-x86\rdcuaud.sys        125376  bb3a8f977edebf9831c300f927c5f5c4d850bb9ee917d9b1e2d73c058c8fe700
  cdc\nt-x64\rdcucdc.inf            8099  766407628bcac9b5d37cea8dcd54612565d70788df41631a9991f9504a27b232
  cdc\nt-x86\rdcucdc.inf            8099  766407628bcac9b5d37cea8dcd54612565d70788df41631a9991f9504a27b232
  cdc\nt-x86\rdcucdcm.inf           8450  592858efe3b256ef569f3fe45e4ed3c75c7944fd5ab34d3e99d8fe63f082eb6a
  floppy\98-me\rdcuflp9.inf         1332  a5e46e9fec7252ead22fd32aff931235ff6a35b051670119d27d31e28c50952a
  floppy\98-me\rdcuflpm.inf         1240  ef46785114a536677bf519181ca0782cac9288ca8bfbc51f28eead9beace7062
  floppy\nt-x64\rdcuflpn.inf        1291  1c06dac654c8aa73451a509e508b5e8db2fbbe88905eff8575d850059e3f3d51
  floppy\nt-x86\rdcuflpn.inf        1291  1c06dac654c8aa73451a509e508b5e8db2fbbe88905eff8575d850059e3f3d51
  gamepad\98-me\rdcupad.sys        27136  4445dcdd031f04bac2b84cf8847ac2acb11d1025432d976a293b68be5703f424
  gamepad\98-me\rdcupad9.inf       11079  f34d312fb5851a78a37844a37dcbf7a803449b56363b964e2a27cc5dbe6d8d07
  gamepad\nt-x64\rdcupad.cat        2379  a96d97f2b25e944dd9ff3090142b231144c6bb3497ff7227ba09039ddfed633e
  gamepad\nt-x64\rdcupad.sys       36936  9d9c3461ab2fa85728dd4bcf92621de03953a2cc2d3ad2c82d81d5011ed3bff7
  gamepad\nt-x64\rdcupadx.inf       7889  ad3d0ff7de741745f95cf1c2d44965223ed9a0e725c2c89f042f62bd8ebe3fe2
  gamepad\nt-x86\rdcupad.sys       27136  4445dcdd031f04bac2b84cf8847ac2acb11d1025432d976a293b68be5703f424
  gamepad\nt-x86\rdcupad2.inf      11063  352df37ffe6080cf3276d9dad8fda6b137f3bffb4066ac837b8330ac18590fd3
  gamepad\nt-x86\rdcupadx.inf       7889  ad3d0ff7de741745f95cf1c2d44965223ed9a0e725c2c89f042f62bd8ebe3fe2
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  f5439de791d490a483eb3953122cbcffceb4404bfdb22f45d802e6653c5f45f6
  midi\98-me\rdcumidi.sys          48928  633e8ee7848b3fef50dae45e28994127a06866a5b3e5d40d771ea9927bd3f44b
  midi\nt-x64\rdcumidi.cat          2381  0b734810d4b7dd5ae4c2bb792236d3bcac393993aa7869c54eea7a4153ba07dc
  midi\nt-x64\rdcumidi.inf          5356  f5439de791d490a483eb3953122cbcffceb4404bfdb22f45d802e6653c5f45f6
  midi\nt-x64\rdcumidi.sys         66120  602e66fb6d5ee87fcefdd71950bdc1826bc8d67430b64ba7a7bbb6898062d115
  midi\nt-x86\rdcumidi.inf          5356  f5439de791d490a483eb3953122cbcffceb4404bfdb22f45d802e6653c5f45f6
  midi\nt-x86\rdcumidi.sys         48928  633e8ee7848b3fef50dae45e28994127a06866a5b3e5d40d771ea9927bd3f44b
  network\nt-x64\rdcurnds.inf       2873  643517075727a38011292fd47f57e46986cad569ca3cc47a4192d001928d9024
  network\nt-x86\rdcurnds.inf       2873  643517075727a38011292fd47f57e46986cad569ca3cc47a4192d001928d9024
  printer\98-me\rdcuprmn.dll       28672  45f2894cb3ccf85cb39475cecff1f855bb35208386ea0096bc1f3fe0022c5e52
  printer\98-me\rdcuprn.inf         2655  fb4bc846480b5fd92285c68a3a7a97b1ab4f8afc040b0c77492d566e93c7a052
  printer\98-me\rdcuprn.sys        44448  6e6eebfdb55115316e4eada680801a061498c1379491323336ce0b18f077f720
  printer\98-me\rdcuprnm.inf        1114  903a7092a3a74f5984db5e3fcb8036c44f1256376220dfc4afcfef5f4edce1b2
  ptp\98-me\rdcuptpm.inf            1965  a56b91e7119fca625293b27db66ca182bfe0183eb44230f443835b8112b5eab7
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                        27066  ce652751261b778af9d03b1f6de0a2b55e52b45261f2dc8eb1020e03ff6252f0
  release-notes.md                 16350  c2e610cd1775abc83d35324eba8d5acca105e3625a3689f7f9f3cb1fbc44523a
  serial\98-me\rdcuser.sys         72480  76b429343435d98af50eddfa4b1840885b5bf4e2ee935bf52117bdf444059466
  serial\98-me\rdcuser9.inf        10877  730a83103bb7b9000c35fa51bd78487e6bbea85b9136849b1ab89874dee97f95
  serial\nt-x86\rdcuser.sys        72480  76b429343435d98af50eddfa4b1840885b5bf4e2ee935bf52117bdf444059466
  serial\nt-x86\rdcuser2.inf        2644  9e7f26f4a49601cacbd7331527115dd5da82ff469c7cf1f45edf67eedababbd5
  storage\98-me\rdcumsc.inf         3604  dabc6499b4f8f12ef4642e187ed9e38d148651fc875200b2037c1e62515391fa
  storage\98-me\rdcumsc.sys       171328  848310c18240de27f0fd9050d270fa3a30cc5a877aeab33ea271b18b701cd5ad
  storage\98-me\rdcumsio.inf        2004  5191bd9ced23cd7989c9616aa8bdc80a98ab3dbfecb7cf3280ea8c971f2e32b7
  storage\98-me\rdcumsio.pdr       14583  05a3441b1ab9ba097deb7324e63c7136c76f8bb9baa8a5291829b2b8ddc3cf7e
  storage\98-me\rdcurtsm.inf        2397  2be4be86f77625b8833511af3a1ee21fd893391e4ad92fb3c96b4c54169292ae
  test\uac1\98-me\rdcuuac1.inf      4085  b4f114df4722b7448c4de6f7ff1890b72fdf85ae27b1c912ed6f1953f97f00b0
  test\uac1\98-me\rdcuuac1.sys     68928  acc922033ad8461e9b182f77ae04f3090ff8bc8ba1e254537a5734003f05f5b7
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  701d23e2b92d63322fde3958f72afd0912b758319f79c2a10278cca25d2124fb
  uas\98-me\rdcuas.inf              4655  56e45d6323c3128fa796517737e6067d401e181cbc737c7b90f6db78a4febd24
  uas\98-me\rdcuas.sys            111136  69341399c1b6d8754ab51007d8c1fb58d4e86f4043d7ef6dfb1d4235a9579212
  uas\98-me\rdcuasio.inf            2089  e4e9fed604057e1c1a26d37dfb1cb3179af29817c9160b51b6e3c9aae993c9e9
  uas\98-me\rdcuasio.pdr            7037  5c3a7955580bc94fa6345a79e8437749fea8f7eb4dd623953df578778e4b082b
  uas\nt-x64\rdcuas.cat             2373  8c020486673013e21ca2650f35ab602c047020ff7b783dabde10bbdc87e23800
  uas\nt-x64\rdcuas.inf             4655  56e45d6323c3128fa796517737e6067d401e181cbc737c7b90f6db78a4febd24
  uas\nt-x64\rdcuas.sys           104520  ae839aa7a4000dc84c0a4e10076a577f3a5fa1f79e2d9a73dbe26d12d9378b6d
  uas\nt-x86\rdcuas.inf             4655  56e45d6323c3128fa796517737e6067d401e181cbc737c7b90f6db78a4febd24
  uas\nt-x86\rdcuas.sys           111136  69341399c1b6d8754ab51007d8c1fb58d4e86f4043d7ef6dfb1d4235a9579212
  video\98-me\rdcuvdu.sys          57600  1ce12d441c4614f29779d9bd817d42247f59bebd8c2f58a97239dab07fa7babc
  video\nt-x86\rdcuvdu.sys         57600  1ce12d441c4614f29779d9bd817d42247f59bebd8c2f58a97239dab07fa7babc

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
