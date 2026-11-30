/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Command boundary for the read-only probe image (record 0068).
 */
/* Ordinary START STOP UNIT (SBC-3): admit it locally, since sending a
   stop could flush the device's cache. LOEJ and power settings stay off. */
static int RdcuMsProbeLocalStartStop(const unsigned char *cdb, unsigned int size,
                                    unsigned int direction, unsigned long length)
{
    return size == 6 && cdb[0] == 0x1b && direction == RDCUMS_DIR_NONE &&
           length == 0 && cdb[3] == 0 && (cdb[4] & 0xfe) == 0;
}

static int RdcuMsProbeReadOnly(const unsigned char *cdb, unsigned int size,
                              unsigned int direction, unsigned long length)
{
    if (size == 0 || size > 16) {
        return 0;
    }
    if (cdb[0] == 0x00) {   /* SPC TEST UNIT READY */
        return size == 6 && direction == RDCUMS_DIR_NONE && length == 0;
    }
    if (direction != RDCUMS_DIR_IN || length == 0) {
        return 0;
    }
    switch (cdb[0]) {
    case 0x03:             /* SPC REQUEST SENSE */
    case 0x12:             /* SPC INQUIRY */
    case 0x1a:             /* SPC MODE SENSE(6) */
    case 0x08:             /* SBC READ(6) */
        return size == 6;
    case 0x25:             /* SBC READ CAPACITY(10) */
    case 0x28:             /* SBC READ(10) */
    case 0x43:             /* MMC READ TOC/PMA/ATIP */
    case 0x46:             /* MMC GET CONFIGURATION */
    case 0x5a:             /* SPC MODE SENSE(10) */
        return size == 10;
    case 0xa8:             /* SBC READ(12) */
        return size == 12;
    case 0x88:             /* SBC READ(16) */
        return size == 16;
    case 0x9e:             /* SBC SERVICE ACTION IN(16) */
        return size == 16 && cdb[1] == 0x10;   /* READ CAPACITY(16) */
    default:
        return 0;
    }
}
