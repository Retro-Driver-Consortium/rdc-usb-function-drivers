/* hidclass.h - for the host test of this project's HID minidriver
 * (tests/host/rdcuhmwt.c): what src/basic/hid/rdcuhdmw.c takes of the
 * kit's hidclass.h, by its documented meaning (WDK 7.1 inc/ddk/hidclass.h:
 * HID_REVISION 58, the request codes' form 47-54 and 87-96, HID_XFER_PACKET
 * 118-122). Not the kit's header and no text of it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef HMWDM_HIDCLASS_H
#define HMWDM_HIDCLASS_H

#define HID_REVISION 0x00000001UL
/* CTL_CODE(FILE_DEVICE_KEYBOARD 0x0B, id, method, FILE_ANY_ACCESS 0) */
#define HMWDM_CTL(id, m) ((0x0BUL << 16) | ((ULONG)(id) << 2) | (m))
#define HID_CTL_CODE(id) HMWDM_CTL(id, 3)
#define IOCTL_HID_SET_FEATURE HMWDM_CTL(100, 1)
#define IOCTL_HID_GET_FEATURE HMWDM_CTL(100, 2)
#define IOCTL_HID_GET_INPUT_REPORT HMWDM_CTL(104, 2)

typedef struct _HID_XFER_PACKET {
    PUCHAR reportBuffer;
    ULONG reportBufferLen;
    UCHAR reportId;
} HID_XFER_PACKET, *PHID_XFER_PACKET;

#endif
