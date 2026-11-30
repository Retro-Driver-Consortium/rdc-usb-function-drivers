/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <stdio.h>
#include "vidluma.h"

int main(void)
{
    static const unsigned long formats[] = {
        0x32595559UL, 0x59565955UL, 0x3231564eUL,
        0x30323449UL, 0x3032344dUL, 0x30303859UL
    };
    static const unsigned char frames[][16] = {
        {11, 91, 12, 92, 13, 93, 14, 94, 15, 95, 16, 96, 17, 97, 18, 98},
        {91, 11, 92, 12, 93, 13, 94, 14, 95, 15, 96, 16, 97, 17, 98, 18},
        {11, 12, 13, 14, 15, 16, 17, 18, 91, 92, 93, 94},
        {11, 12, 13, 14, 15, 16, 17, 18, 91, 93, 92, 94},
        {11, 12, 13, 14, 91, 92, 15, 16, 17, 18, 93, 94},
        {11, 12, 13, 14, 15, 16, 17, 18}
    };
    unsigned long i, p, offset;
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) {
        for (p = 0; p < 8; ++p) {
            offset = LumaOffset(p, 2, formats[i]);
            if (offset >= sizeof(frames[i]) || frames[i][offset] != 11 + p) {
                printf("FourCC %08lx pixel %lu: wrong luma offset %lu\n", formats[i], p, offset);
                return 1;
            }
        }
    }
    puts("test_vidluma: 48 checks, 0 failures");
    return 0;
}
