/* hidclass.h - for the host test of the game pad driver (rdcupdwt.c).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#define HID_REVISION 1
#define HID_CTL_CODE(n) (0xB0003 + 4 * (n))
