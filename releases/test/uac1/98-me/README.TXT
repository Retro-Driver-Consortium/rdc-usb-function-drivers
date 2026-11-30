USB Audio 1.0 for testing (RDC)
===============================

Drivers for testing. The installer copies them and does not install them.

What this is
    A driver for USB Audio Class 1.0 sound devices (sound cards, headsets
    and microphones), for Windows 98 Second Edition only. It is for running
    Windows 98 Second Edition in QEMU, where Windows' own USB audio driver
    stops Windows as soon as it plays to QEMU's USB audio device. On a real
    PC keep Windows' own driver, "USB Audio Device".

To install it
    In Device Manager open the USB audio device, choose Driver, Update
    Driver, and point Windows at this folder. If no WDM sound device was
    installed before, Windows sets up its own audio parts once and may ask
    for the Windows 98 Second Edition CD: point it at the \WIN98 folder.
    USB Audio 1.0 devices plugged in for the first time after that get this
    driver too.

To go back to Windows' own driver
    Update Driver again, show a list of drivers, and choose Windows' own
    "USB Audio Device".

Before you unplug
    Stop playback and recording first: unplugging while the device is in
    use can stop Windows, and a recording program can stay stuck until a
    restart.

This driver is free software: GPL-2.0-or-later.
Copyright (C) 2026 Yeo Kheng Meng
