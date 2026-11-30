# The USB Audio 1.0 driver for testing

`rdcuuac1.sys`, "USB Audio 1.0 for testing (RDC)", for Windows 98 Second Edition only (wording approved by the maintainers). The installer copies it to the install folder and does not install it; its `README.TXT` there says how to install it by hand and how to go back to Windows' own driver.

## Settings

In the device's driver key (`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\MEDIA\nnnn`). Names approved by the maintainers (roadmap question 1333). A DWORD may be a `REG_DWORD` or the 4-byte binary value a Windows 9x INF writes.

| Value | Written by | Default | What it does |
|---|---|---|---|
| `RdcUsbAudioQueueMs` | the INF, never over a value already there | 32 | The milliseconds of audio kept queued to the USB stack, 16 to 128; a value outside is taken as the nearer end |
| `RdcUsbAudioRealtime` | the INF, as above | 1 | 1 (or any value but 0): the stream's worker thread at the lowest real-time priority; 0: at a system thread's |
| `RdcUsbAudioVolAboveZero` | the INF, as above | 0 | 1: the device's whole volume range is offered; otherwise the range ends at the highest step at or below 0 dB |
| `RdcUsbAudioLevel`, `RdcUsbAudioLevelPnn` | the driver | none | The saved playback levels of the first endpoint pair and of pair nn (two hexadecimal digits); read at start when its length and version are the driver's |
| `RdcUsbAudioFailOnTimeout` | nothing | off | Read on Windows 2000 and later only, which this driver is not for; never read on Windows 98 |

Written by the driver for diagnosis: `RdcUsbAudioM0Stage`, `RdcUsbAudioM0Status`, `RdcUsbAudioM0Config`, `RdcUsbAudioM0Parse`, `RdcUsbAudioBuild`, `RdcUsbAudioUsbStats`, `RdcUsbAudioUsbStatsIn`, `RdcUsbAudioStreams`, `RdcUsbAudioWaits`, `RdcUsbAudioVolMap`, `RdcUsbAudioVolMapC`, `RdcUsbAudioVolMapCnn`, `RdcUsbAudioName`, `RdcUsbAudioNameStatus`, `RdcUsbAudioNameDevnode`; and `RdcUsbAudioFailed`, on Windows 2000 and later only, whose last value the driver reads to count.

A device is named by its own product string with " test (RDC)" after it, cut to 31 characters; one with no usable product string is "USB Audio 1.0 test (RDC)".
