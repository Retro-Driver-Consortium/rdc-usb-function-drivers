/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef VIDLUMA_H
#define VIDLUMA_H

static unsigned long LumaOffset(unsigned long pixel, unsigned long width, unsigned long fourcc)
{
    if (fourcc == 0x32595559) return pixel * 2;       /* YUY2 */
    if (fourcc == 0x59565955) return pixel * 2 + 1;   /* UYVY */
    if (fourcc == 0x3032344D) return pixel + pixel / (2 * width) * width; /* M420 */
    return pixel;                                  /* NV12, I420, Y800 */
}

#endif
