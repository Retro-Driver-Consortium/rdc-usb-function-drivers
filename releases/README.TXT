RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.1.5.0), 2026-12-07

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
  audio\98-me\rdcuaud.inf          11763  e4acfb71c202fdcbca330970f35ea6e71e93f92b63bdc447f86c2b75e8a4eb9e
  audio\98-me\rdcuaud.sys         131136  0d1f12509e4671d002423d1fd2a58ce8415aae37f918246feee495cb0cb2687a
  audio\nt-x64\rdcuaud.cat          2377  016aab552a42963fcb6098edd9ca60fd1f2f63aadf6e035359e88bb995db481f
  audio\nt-x64\rdcuaud.inf         11763  e4acfb71c202fdcbca330970f35ea6e71e93f92b63bdc447f86c2b75e8a4eb9e
  audio\nt-x64\rdcuaud.sys        168520  533e7e4d7e7975e79ca97c0374da06ebd08264f9c8e70147972e35411c2deb6c
  audio\nt-x86\rdcuaud.inf         11763  e4acfb71c202fdcbca330970f35ea6e71e93f92b63bdc447f86c2b75e8a4eb9e
  audio\nt-x86\rdcuaud.sys        131136  0d1f12509e4671d002423d1fd2a58ce8415aae37f918246feee495cb0cb2687a
  cdc\nt-x64\rdcucdc.inf            9625  369854c833548aae94db9ac1294bad82fde5cd5f54eeb43829a723c81ff2e820
  cdc\nt-x86\rdcucdc.inf            9625  369854c833548aae94db9ac1294bad82fde5cd5f54eeb43829a723c81ff2e820
  cdc\nt-x86\rdcucdcm.inf           8450  d1a61b747fa66195225c7d9107c4813890b1cd41ad16d3437fccb2dcd494510b
  floppy\98-me\rdcuflp9.inf         1332  53288df30868ab3d0d944ffbe9adb976f3051200401c99e42271a080b8eec384
  floppy\98-me\rdcuflpm.inf         1240  85ebd9f7f6dabcf5477720bd9a2ab307fba15df9a1a282abfbdcaaf89822e6d2
  floppy\nt-x64\rdcuflpn.inf        1291  90eaa561a1773ec69b060865295e565e2cc59994c9779f353b0df019101ed5df
  floppy\nt-x86\rdcuflpn.inf        1291  90eaa561a1773ec69b060865295e565e2cc59994c9779f353b0df019101ed5df
  gamepad\98-me\rdcupad.sys        27136  f17a68ebebc7f3120e4ab0011c9ea75808171d915feb41cf6ac8e5902169f62b
  gamepad\98-me\rdcupad9.inf       11079  64e2d49e605c4c1bc6f8406a343090664c00a36657d66930f6dd445debb332a1
  gamepad\nt-x64\rdcupad.cat        2379  381ae6f41bc269b6dcf09452e0d452e72a4a7ffd8c22cc8cb5619216cdfaeb3f
  gamepad\nt-x64\rdcupad.sys       36936  817c43344da548291dbd64c399e191b1686ef3820abc91874fb52daf03b0c7bf
  gamepad\nt-x64\rdcupadx.inf       7889  1b52543ad2e8ceabb8e725a0750ed6986ee3ed73815dff8887379881d19b9a6f
  gamepad\nt-x86\rdcupad.sys       27136  f17a68ebebc7f3120e4ab0011c9ea75808171d915feb41cf6ac8e5902169f62b
  gamepad\nt-x86\rdcupad2.inf      11063  3d5657c984f066212fdca96dd2b854b048321e630e42d5d40beb241c80401eba
  gamepad\nt-x86\rdcupadx.inf       7889  1b52543ad2e8ceabb8e725a0750ed6986ee3ed73815dff8887379881d19b9a6f
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  c5924c1f2b12e08bf9e7bd2afb995263fd5ad9efdc45ce1eb6a1fea8d09ca6b9
  midi\98-me\rdcumidi.sys          56192  1b1f77c8a084b7f72399949c69810a60f0a20cafa8e911e5ebe1266c31934936
  midi\nt-x64\rdcumidi.cat          2381  6b7ddeab632d40b57f88fe786502769a078a5b591789d261b318bc2eb142e09c
  midi\nt-x64\rdcumidi.inf          5356  c5924c1f2b12e08bf9e7bd2afb995263fd5ad9efdc45ce1eb6a1fea8d09ca6b9
  midi\nt-x64\rdcumidi.sys         68168  1d3db774c2116e1cee7515da3b5aa553be035129d51f4e1ff475340ef0eada61
  midi\nt-x86\rdcumidi.inf          5356  c5924c1f2b12e08bf9e7bd2afb995263fd5ad9efdc45ce1eb6a1fea8d09ca6b9
  midi\nt-x86\rdcumidi.sys         56192  1b1f77c8a084b7f72399949c69810a60f0a20cafa8e911e5ebe1266c31934936
  network\nt-x64\rdcurnds.inf       2873  1a9b1a9f4d4ce23da1b7fc0d0f8f9708878e1dac3c38e39c618930f9f9133aea
  network\nt-x86\rdcurnds.inf       2873  1a9b1a9f4d4ce23da1b7fc0d0f8f9708878e1dac3c38e39c618930f9f9133aea
  printer\98-me\rdcuprmn.dll       28672  6696f39b0f9cd203ff19a6305b466339e8084db69d7debec8746f91db420a212
  printer\98-me\rdcuprn.inf         2655  1026f8242ef888cb6efb4dc0a0311f858a2139c58d52a3723ee336202129330e
  printer\98-me\rdcuprn.sys        46080  79d292e49e5a8815394449f0a5978ecca8a70a7b548778e4c87d6b37279a43c8
  printer\98-me\rdcuprnm.inf        1114  aaad37e7febbb61ec8b3da48b3b921cb900a46021be21217af3c3df543add3a6
  ptp\98-me\rdcuptpm.inf            1965  9e9e9e17b91bb38f590bdfa40410daeaaed605b6dae7b0d4c513d0bc2fdc7815
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                        32210  770198d0a5b19d6a59a65aba9b1a47710633e059ea1fc6f631e263dee2457051
  release-notes.md                 23687  646383f26b1d36b2072286b6413dee557413e6fd6e78b45762461c91f02ef636
  serial\98-me\rdcuser.sys         74432  30915d7f9992541c9cc4c4b757916da0da5f4f3c0f94224e34f00bd5770f5bb9
  serial\98-me\rdcuser9.inf        11967  72bc027ee77426337148ca2a8adac9008288e18d44287b4701e340d254018f16
  serial\nt-x86\rdcuser.sys        74432  30915d7f9992541c9cc4c4b757916da0da5f4f3c0f94224e34f00bd5770f5bb9
  serial\nt-x86\rdcuser2.inf        2644  603021d13597b836c305f4b8dd3941f002ad5121d741d58f4cbc115256f0d2d2
  storage\98-me\rdcumsc.inf         3899  254b264140bb41ab5157f3f7a655f31e2a4c413073cf5bf173ad1030b958aaba
  storage\98-me\rdcumsc.sys       246912  d6d5c6678d322ceaf4d6cd0aed6182bed80ca28203656711fc16137b3bb48ab3
  storage\98-me\rdcumsio.inf        2004  5aa22313e1a4ed326408502578ab05dc0d5609c35740d4e9f89a5b1735edd113
  storage\98-me\rdcumsio.pdr       15251  fdf467733bbb11494844a82c2a4d639fe1498eaa4b64e4f3877b06ddc1f2c9dd
  storage\98-me\rdcurtsm.inf        2692  b4c851076cbc080880d542a3ba17ff8cdfdb325936764b1756d28acaed311d3e
  test\uac1\98-me\rdcuuac1.inf      4085  aff981161f7386c3487425c2bb07a8791faefefdb290940f46b48481bd1571c7
  test\uac1\98-me\rdcuuac1.sys     68928  6ecd0f9d8e8a28b5f3f6795da9af5358f9145dea45166b4ef87d03c105f167ce
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  fbf666ab63c6dd14b323e865017a3f37e963a90eff426b7b7cc908bddc3d2b6d
  uas\98-me\rdcuas.inf              5968  91e0f66532d593816f0adbdffc6ecca5de755300125f7722c64872b39b953f3d
  uas\98-me\rdcuas.sys            185344  e5648314e32660eca7f2100907911ee678d581105079e23ff984e114728ddb20
  uas\98-me\rdcuasio.inf            2089  6c07002c83ada279256e8f2feb2c4365c9cbd8706b68bb19efe22a0063b5371b
  uas\98-me\rdcuasio.pdr            7849  62ee7a0288d2105e3b0dba8468534af0fc21852a331c1f9c131262dd9c3d039f
  uas\nt-x64\rdcuas.cat             2373  7f4e17f3a85efd929fb01c312be6d74829a6ca3f33ea67f75e04a84ca7a94e61
  uas\nt-x64\rdcuas.inf             5968  91e0f66532d593816f0adbdffc6ecca5de755300125f7722c64872b39b953f3d
  uas\nt-x64\rdcuas.sys           142408  e1a5ecbf719b3cf9ecac8617ad66ed183026b019f6bd325116458ee7edfdcde1
  uas\nt-x86\rdcuas.inf             5968  91e0f66532d593816f0adbdffc6ecca5de755300125f7722c64872b39b953f3d
  uas\nt-x86\rdcuas.sys           185344  e5648314e32660eca7f2100907911ee678d581105079e23ff984e114728ddb20
  video\98-me\rdcuvdu.sys          59264  5982aa3462f91280891391658a211546777adab4d8da6b327878c7a4b07d4409
  video\nt-x86\rdcuvdu.sys         59264  5982aa3462f91280891391658a211546777adab4d8da6b327878c7a4b07d4409

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
