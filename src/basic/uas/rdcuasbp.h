/* The pure policy layout and numbers of rdc-usb-windows src/include/rdcu_xfer.h.
   Kept outside rdcuasbr.h so the arrived helpers need only base types.
   Record 0046, section 4; context: pure, any, no lock.
   SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef RDCUASBP_H
#define RDCUASBP_H
#include "rdcuasiu.h"
/* rdc-usb-windows src/include/rdcu_xfer.h, pointer-free policy v1.
   Internal CTL_CODE(22h, F9Ah, METHOD_NEITHER, FILE_ANY_ACCESS). */
#define UAS_BR_POLICY_IOCTL 0x00223E6BUL
#define UAS_BR_POLICY_SIGNATURE 0x50383958UL
#define UAS_BR_POLICY_VERSION 1UL
#define UAS_BR_POLICY_MIN_BYTES 0x10000UL
#define UAS_BR_POLICY_MAX_BYTES 0x200000UL
#define UAS_BR_POLICY_STEP_BYTES 0x1000UL
#define UAS_BR_POLICY_DEFAULT_BYTES 0x100000UL
#define UAS_BR_POLICY_SUCCESS 0UL
#define UAS_BR_POLICY_INVALID 1UL
#define UAS_BR_TELE_SRC_BUS 1UL
#define UAS_BR_TELE_SRC_UNSUPPORTED 2UL
#define UAS_BR_TELE_SRC_MALFORMED 3UL
#define UAS_BR_TELE_SRC_TRANSPORT 4UL
#define UAS_BR_TELE_SRC_DEVICE 5UL
typedef struct _UAS_BR_POLICY {
    ULONG Signature, Version, Size, Status;
    ULONG CommandBytes, MinBytes, MaxBytes, StepBytes;
    ULONG Reserved[4];
} UAS_BR_POLICY;
typedef char UasBrPolicySize[(sizeof(UAS_BR_POLICY) == 48) ? 1 : -1];

#endif
