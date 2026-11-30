/*
 * rdcuvdio.h (WINUSB 1.4-pre's winusbioc.h, the video requests' part) - the structures and
 * constants of the cameras' requests: what the core lists, starts, stops and gives the frames of,
 * and the processing unit's controls (rdcuvdco.c).
 *
 * Changed on arrival in rdc-usb-function-drivers (design record 0041): the control device's names and
 * other requests and the video requests' IOCTL codes left out (the control device is the upper
 * side's; question 797), the non-UVC bridges' native four character codes left out (question 212),
 * a guard of this file's own in place of winusbioc.h's.
 */

#ifndef RDCUVDIO_H
#define RDCUVDIO_H

#include "rdcutypes.h"

#define WINUSB_MAX_CAMS          4
#define WINUSB_VID_FORMATS       8
#define WINUSB_VID_FRAMES        12
#define WINUSB_VID_INTERVALS     8

/* four character codes (little endian, as in AVI / BITMAPINFOHEADER) */
#define WINUSB_FOURCC(a, b, c, d) ((ULONG)(UCHAR)(a) | ((ULONG)(UCHAR)(b) << 8) | ((ULONG)(UCHAR)(c) << 16) | \
                                  ((ULONG)(UCHAR)(d) << 24))
#define WINUSB_FCC_YUY2          WINUSB_FOURCC('Y', 'U', 'Y', '2')
#define WINUSB_FCC_UYVY          WINUSB_FOURCC('U', 'Y', 'V', 'Y')
#define WINUSB_FCC_NV12          WINUSB_FOURCC('N', 'V', '1', '2')
#define WINUSB_FCC_I420          WINUSB_FOURCC('I', '4', '2', '0')
#define WINUSB_FCC_M420          WINUSB_FOURCC('M', '4', '2', '0')
#define WINUSB_FCC_MJPG          WINUSB_FOURCC('M', 'J', 'P', 'G')
#define WINUSB_FCC_RGB24         WINUSB_FOURCC('R', 'G', 'B', '3')   /* bottom-up BGR, as a DIB */
#define WINUSB_FCC_GREY          WINUSB_FOURCC('Y', '8', '0', '0')

typedef struct _WINUSB_VID_FRAME {
    USHORT  Width;
    USHORT  Height;
    ULONG   MaxFrameSize;           /* bytes */
    ULONG   NumIntervals;
    ULONG   Interval[WINUSB_VID_INTERVALS];  /* frame intervals in 100 ns units, shortest first */
} WINUSB_VID_FRAME;

typedef struct _WINUSB_VID_FORMAT {
    ULONG   FourCC;                 /* WINUSB_FCC_* */
    UCHAR   BitsPerPixel;           /* 0 for compressed formats */
    UCHAR   NumFrames;
    UCHAR   Pad[2];
    WINUSB_VID_FRAME Frame[WINUSB_VID_FRAMES];
} WINUSB_VID_FORMAT;

#define WINUSB_VCTL_BRIGHTNESS   0x02    /* UVC processing unit selectors */
#define WINUSB_VCTL_CONTRAST     0x03
#define WINUSB_VCTL_HUE          0x06
#define WINUSB_VCTL_SATURATION   0x07
#define WINUSB_VCTL_SHARPNESS    0x08
#define WINUSB_VCTL_GAMMA        0x09
#define WINUSB_VCTL_WB_TEMP      0x0A
#define WINUSB_VCTL_GAIN         0x04
#define WINUSB_VCTL_POWERLINE    0x05
#define WINUSB_VCTL_WB_TEMP_AUTO 0x0B    /* the automatic controls, 0 or 1 (UVC 1.5, Table A-13) */
#define WINUSB_VCTL_WB_COMP      0x0C    /* blue in bits 0-15 of a value, red in 16-31 */
#define WINUSB_VCTL_WB_COMP_AUTO 0x0D
#define WINUSB_VCTL_HUE_AUTO     0x10
#define WINUSB_VCTL_CONTRAST_AUTO 0x13   /* UVC 1.5 and later */

typedef struct _WINUSB_CAMERA {
    ULONG   Id;                     /* 0 = unused entry */
    UCHAR   DevIndex;               /* WINUSB_DEV_INFO index */
    UCHAR   NumFormats;
    UCHAR   Streaming;
    UCHAR   UvcMinor;               /* bcdUVC: 0x10 = 1.0, 0x11 = 1.1, 0x15 = 1.5 */
    ULONG   Controls;               /* bit n = processing unit selector n available */
    char    Name[48];
    WINUSB_VID_FORMAT Format[WINUSB_VID_FORMATS];
} WINUSB_CAMERA;

typedef struct _WINUSB_CAMERAS {
    ULONG   Version;                /* WINUSB_VIDEO_VERSION */
    ULONG   Count;
    WINUSB_CAMERA Cam[WINUSB_MAX_CAMS];
} WINUSB_CAMERAS;

#define WINUSB_VIDEO_VERSION     1

typedef struct _WINUSB_VID_START {   /* in */
    ULONG   Id;
    ULONG   Format;                 /* index into WINUSB_CAMERA.Format */
    ULONG   Frame;                  /* index into .Frame */
    ULONG   Interval;               /* 100 ns, 0 = fastest */
} WINUSB_VID_START;

typedef struct _WINUSB_VID_STATUS {  /* out of START */
    LONG    Result;                 /* 0 = streaming */
    ULONG   FourCC;
    USHORT  Width;
    USHORT  Height;
    ULONG   MaxFrameSize;
    ULONG   Interval;
} WINUSB_VID_STATUS;

typedef struct _WINUSB_VID_GET {     /* in of FRAME: wait for a frame newer than LastSequence */
    ULONG   Id;
    ULONG   LastSequence;
    ULONG   TimeoutMs;
} WINUSB_VID_GET;

typedef struct _WINUSB_VID_FRAME_HDR { /* start of the FRAME output buffer, image data follows */
    ULONG   Sequence;
    ULONG   Bytes;                  /* image bytes after the header */
    ULONG   FourCC;
    USHORT  Width;
    USHORT  Height;
    ULONG   TimeMs;
    ULONG   Flags;                  /* bit 0: the frame had errors; bit 2: still image */
} WINUSB_VID_FRAME_HDR;

#define WINUSB_VID_FRAME_HDR_STILL 4    /* Flags bit 2 (value 4): a still image (UVC 1.5, 2.4.3.3) */
typedef struct _WINUSB_VID_CONTROL { /* in and out */
    ULONG   Id;
    ULONG   Selector;               /* WINUSB_VCTL_* */
    ULONG   Set;                    /* 1 = set Value */
    LONG    Value;
    LONG    Min, Max, Def, Res;     /* out */
    ULONG   Info;                   /* out: GET_INFO's byte (UVC 1.5, Table 4-3) | WINUSB_VCTL_INFO_READ, 0 if refused */
} WINUSB_VID_CONTROL;

#define WINUSB_VCTL_INFO_READ    0x100   /* the camera answered GET_INFO */
#define WINUSB_VCTL_INFO_SET     0x02    /* GET_INFO D1: supports SET */

#endif
