/* Minimal USB request shape for the host test's null select.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSWDM_USBDI_H
#define MSWDM_USBDI_H

#define URB_FUNCTION_SELECT_CONFIGURATION 0
#define USBD_SUCCESS(s) ((LONG)(s) >= 0)

struct _URB_SELECT_CONFIGURATION {
    struct { USHORT Length, Function; ULONG Status; } Hdr;
    PVOID ConfigurationDescriptor;
};

#endif
