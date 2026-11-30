/* usbioctl.h - the internal requests the URB adapter's kernel part sends,
 * for its host test (tests/host/rdcuclwx.c): the names of the published
 * interface, the values the test's own.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef URBWDM_USBIOCTL_H
#define URBWDM_USBIOCTL_H
#define IOCTL_INTERNAL_USB_SUBMIT_URB   0x220003UL
#define IOCTL_INTERNAL_USB_RESET_PORT   0x220007UL
#define IOCTL_INTERNAL_USB_CYCLE_PORT   0x22001FUL
#endif
