RDC USB function drivers (rdc-usb-function-drivers), Retro Driver Consortium
Release 1 (0.2.1.0), 2026-12-23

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
  audio\98-me\rdcuaud.inf          11763  ca78bceb30299bf1d225e9254579c138e20156b6846d023f4d8630d61a576b4c
  audio\98-me\rdcuaud.sys         134848  af7d8069806af515e4c06d35078dd68e9c70dc6c7797f3f174f36b29f6e4757a
  audio\nt-x64\rdcuaud.cat          2377  787fbd1e2b3bf9ef8243a852b2d9aaa4e469b2a24e849ae8725429faa72a7d3b
  audio\nt-x64\rdcuaud.inf         11763  ca78bceb30299bf1d225e9254579c138e20156b6846d023f4d8630d61a576b4c
  audio\nt-x64\rdcuaud.sys        173128  50b24c67fcf50903565fa250ffd5ddae847cc08242cf2e482ab872b9d52e28fe
  audio\nt-x86\rdcuaud.inf         11763  ca78bceb30299bf1d225e9254579c138e20156b6846d023f4d8630d61a576b4c
  audio\nt-x86\rdcuaud.sys        134848  af7d8069806af515e4c06d35078dd68e9c70dc6c7797f3f174f36b29f6e4757a
  cdc\nt-x64\rdcucdc.inf            9625  5377dc0946afa48590dcc6ddab2c76ca4d243f3646e0f2a1e459b1871272066f
  cdc\nt-x86\rdcucdc.inf            9625  5377dc0946afa48590dcc6ddab2c76ca4d243f3646e0f2a1e459b1871272066f
  cdc\nt-x86\rdcucdcm.inf           8450  6c2018d0a285b45536bf73f304ee7e3d186e3496c80d426416031752a59c469a
  floppy\98-me\rdcuflp9.inf         1332  37872c8afe32607ce0a760128c9fbc4bbb8906b1c7f59f2f2a2ab67ff549b390
  floppy\98-me\rdcuflpm.inf         1240  9a4392b6769dc0dd0b268b11f84cab59e46530894bfaf8d0c7969f93209cd7d8
  floppy\nt-x64\rdcuflpn.inf        1291  4498f0e6c29e5ce926a66338e7900e3f9d040f3f485a8a8ce997c14ed8ed49dc
  floppy\nt-x86\rdcuflpn.inf        1291  4498f0e6c29e5ce926a66338e7900e3f9d040f3f485a8a8ce997c14ed8ed49dc
  gamepad\98-me\rdcupad.sys        27136  16d41b68695854cfb10d14193e4f04fb98323a384584bc94a933ab1db1363c9a
  gamepad\98-me\rdcupad9.inf       11079  0ce7bfa7b6ce8ca5b37a46b822c6523dc1e1195783666c8c357b38b54c3e10d1
  gamepad\nt-x64\rdcupad.cat        2379  71fbdf2e1227ce3e1531d4c7396be64d02591e3dee863c8a63afa8671b18a8e7
  gamepad\nt-x64\rdcupad.sys       36936  2061e184d781c5886ffb0d48a96b351e45b59f3a0aa4a338f27aea49a2fb3663
  gamepad\nt-x64\rdcupadx.inf       7889  3432ae4a92dc0170750b4a390411f29ac2bfd46143b50585ef7bf685cafa33d9
  gamepad\nt-x86\rdcupad.sys       27136  16d41b68695854cfb10d14193e4f04fb98323a384584bc94a933ab1db1363c9a
  gamepad\nt-x86\rdcupad2.inf      11063  f3ac6452a08f251c3f79cdebedd81abcb59fdcced6e91b2a653a34da8b0a62bd
  gamepad\nt-x86\rdcupadx.inf       7889  3432ae4a92dc0170750b4a390411f29ac2bfd46143b50585ef7bf685cafa33d9
  LICENSE                          18431  189b1af95d661151e054cea10c91b3d754e4de4d3fecfb074c1fb29476f7167b
  LICENSE-docs.md                   1705  7732c021c65850fa5eacc828dca5987004720bb7df4038a12b6c5f251e759946
  midi\98-me\rdcumidi.inf           5356  129da5885eea442c868ef7d3f4d1f8cca100555da7ad58299f23381a8d3e42f2
  midi\98-me\rdcumidi.sys          58944  ac049ecfe14504582a9f034b9a3e86e10dd526179b93396dd993d3d068b667f0
  midi\nt-x64\rdcumidi.cat          2381  36feec8437af8b2ff8cc976ac9586e1c28a6ec087b268a3a44be8c7bd7864604
  midi\nt-x64\rdcumidi.inf          5356  129da5885eea442c868ef7d3f4d1f8cca100555da7ad58299f23381a8d3e42f2
  midi\nt-x64\rdcumidi.sys         71752  6f35fb542ee73ba3467d3102e410ffb613afe273c1bc2f4239b9bf3b600d221c
  midi\nt-x86\rdcumidi.inf          5356  129da5885eea442c868ef7d3f4d1f8cca100555da7ad58299f23381a8d3e42f2
  midi\nt-x86\rdcumidi.sys         58944  ac049ecfe14504582a9f034b9a3e86e10dd526179b93396dd993d3d068b667f0
  network\nt-x64\rdcurnds.inf       2873  008b534ae8d061587b26e9d201d0352dcfdac2c6426828f3b1d12e8d605357bc
  network\nt-x86\rdcurnds.inf       2873  008b534ae8d061587b26e9d201d0352dcfdac2c6426828f3b1d12e8d605357bc
  printer\98-me\rdcuprmn.dll       28672  fe9caf6d3e7079aee94c417c4857997bbc30072d8d70aa3386ba594cf4a294a1
  printer\98-me\rdcuprn.inf         2655  b1df8c358ec6a14bfe2e2dd1d15b24bda96b7ee1e78ab9fdcc19a85a603cc060
  printer\98-me\rdcuprn.sys        48000  066d19388b72aa6542a40c398f9a96cd348d8667d98fedaa83d9f19acfef33c3
  printer\98-me\rdcuprnm.inf        1114  40d9fc1f1b254fc4de87e060032b46942e8b94a38c5ee29e3738f344337cb83b
  ptp\98-me\rdcuptpm.inf            1965  056c68efa6e560486690058d03faed49eae2abe40d07d8234d001ff8d145c08f
  rdc-usb-function-drivers.cer       936  f1184b06ba9b03804bcb20a1df0a4519831e3a20f03524665face9be7fdd1904
  README.md                         9921  efc1ebb31ace20148da50d0ba7c21dc3a8cbc853257016d048aa336cf6766a5f
  release-notes.md                 42388  260606a3a5ba1517948adf8ef87ac992a7dcedb7cc6ef70121b5eddf2c5999cc
  serial\98-me\rdcuser.sys        127840  2cbd081f5d6ab7fff6c6a8861110422114239c7d347e34eab37607ec9dae89b9
  serial\98-me\rdcuser9.inf        15072  405e02179bd133c358434dc2bc0add42c6637bf425b3dfcfab884ea225ab801a
  serial\98-me\rdcusrpd.vxd         6821  56afa1841e206e58e07e2f06290fb75314db85f62718d4b1445412b5e569d127
  serial\nt-x64\rdcuser.cat         2703  ad0bfcc8a468b34e1e1fa4160266ed28102827833d2230853f88ca22bfb9a202
  serial\nt-x64\rdcuser.sys       142920  7df0137ce3529c1154b17fd576035c08e6743c6d7af32dd6b8070c425bc5c1d1
  serial\nt-x64\rdcuser2.inf        3404  8ac59dc1d5cdffe07623d06d7dc476cd2f91dd8877a727e8e476629d5458d55e
  serial\nt-x64\rdcuserc.inf        1602  6b7277074f8b5cf64ad6b148402f8cc83744a9ddb1a1583d738acaf18a15429b
  serial\nt-x86\rdcuser.sys       127840  2cbd081f5d6ab7fff6c6a8861110422114239c7d347e34eab37607ec9dae89b9
  serial\nt-x86\rdcuser2.inf        3404  8ac59dc1d5cdffe07623d06d7dc476cd2f91dd8877a727e8e476629d5458d55e
  serial\nt-x86\rdcuserc.inf        1602  6b7277074f8b5cf64ad6b148402f8cc83744a9ddb1a1583d738acaf18a15429b
  storage\98-me\rdcumsc.inf         3899  0fe152b4362a11cdb8ebba2b8348e7d8ca80cb40667156b51c5ab7e6781920cb
  storage\98-me\rdcumsc.sys       260224  19e0a3d629fb1a96ca6af310b6bbf737352cccb82923d037a513e3aed293fdf3
  storage\98-me\rdcumsio.inf        2004  e3dceed218c0387ad7a00a565a0f08663f288dc6012501fb44f5451448a66fae
  storage\98-me\rdcumsio.pdr       15251  b63fece66f1a679bddb8c5ec62981489a9ae853df675c491d012de61491d8d18
  storage\98-me\rdcurtsm.inf        2692  2f1676055a247c5cc7ab545031dbc9378577bac34cae25a4f5d1dfb55f8160a7
  test\uac1\98-me\rdcuuac1.inf      4085  315ba8502235b3f652427b11f76ce81a6fc254256ba3ce3740d478744d2f3dd0
  test\uac1\98-me\rdcuuac1.sys     68928  57c6b2f855ce4af976bcf11c34d747d5b4052cde9600eab7e3550a629bb9f439
  test\uac1\98-me\README.TXT        1330  7a6ee9402a5f10010a28c92a88599a5fd7bb9ec3bf2fbb9151b38134553f006c
  tools\rdcucam.exe                28672  d219a314059d7942003bd05bd742b754369490408fe28498f1cb36212d7050b8
  uas\98-me\rdcuas.inf              5968  07b13fe261b77b285594d27bee76261c45a9fe3ee34463a30504677824e4b912
  uas\98-me\rdcuas.sys            195296  d6b6fc71059ae9b139c06eedcc3896af8be1a3c4247144b2ba89abf0b5dfc670
  uas\98-me\rdcuasio.inf            2089  252603a0b753c4ad2fff2dc3e5471b9a3c093b88aac8f6f27d8bc0c995f28284
  uas\98-me\rdcuasio.pdr            7849  ede839b20987085aa4e397c69b8e5697a60f59e7ab4a7462bf0834b1beecc222
  uas\nt-x64\rdcuas.cat             2373  8d5ae3aa665517e2dcc7b1dca83d36439d420f648fcd2cdf690b2bdfdf8237ed
  uas\nt-x64\rdcuas.inf             5968  07b13fe261b77b285594d27bee76261c45a9fe3ee34463a30504677824e4b912
  uas\nt-x64\rdcuas.sys           144968  4258f5c6fa29bd5a4954aad9a86119d5c8c1f5dc86f952de5467ef67963da382
  uas\nt-x86\rdcuas.inf             5968  07b13fe261b77b285594d27bee76261c45a9fe3ee34463a30504677824e4b912
  uas\nt-x86\rdcuas.sys           195296  d6b6fc71059ae9b139c06eedcc3896af8be1a3c4247144b2ba89abf0b5dfc670
  video\98-me\rdcuvdu.sys          66016  39f156348d79a62682d32d65e1f035151f8374ab6d2b48fe05d04b40d4d5a4c9
  video\nt-x86\rdcuvdu.sys         66016  39f156348d79a62682d32d65e1f035151f8374ab6d2b48fe05d04b40d4d5a4c9

Copyright (c) 2026 Retro Driver Consortium. GPL-2.0-or-later; documents CC BY 4.0 (LICENSE, LICENSE-docs.md).
