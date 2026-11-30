/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

/* Exercise the same Win32 routines as View and Snapshot. */
#include "../../src/class/video/rdcucam.c"

typedef HRESULT (WINAPI *MAKE_PICTURE)(LPPICTDESC, REFIID, BOOL, LPVOID *);

static MAKE_PICTURE makePicture;

/* Synthetic 13x7 JPEG fixture with its Huffman tables removed. */
static const unsigned char jpegWithoutDht[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01,
    0x01, 0x01, 0x00, 0x60, 0x00, 0x60, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x43,
    0x00, 0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03, 0x03, 0x03, 0x03, 0x04,
    0x03, 0x03, 0x04, 0x05, 0x08, 0x05, 0x05, 0x04, 0x04, 0x05, 0x0a, 0x07,
    0x07, 0x06, 0x08, 0x0c, 0x0a, 0x0c, 0x0c, 0x0b, 0x0a, 0x0b, 0x0b, 0x0d,
    0x0e, 0x12, 0x10, 0x0d, 0x0e, 0x11, 0x0e, 0x0b, 0x0b, 0x10, 0x16, 0x10,
    0x11, 0x13, 0x14, 0x15, 0x15, 0x15, 0x0c, 0x0f, 0x17, 0x18, 0x16, 0x14,
    0x18, 0x12, 0x14, 0x15, 0x14, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x03, 0x04,
    0x04, 0x05, 0x04, 0x05, 0x09, 0x05, 0x05, 0x09, 0x14, 0x0d, 0x0b, 0x0d,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x07, 0x00, 0x0d, 0x03,
    0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xda, 0x00,
    0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0xfc,
    0xad, 0x9e, 0x79, 0x2e, 0x66, 0x92, 0x69, 0xa4, 0x69, 0x65, 0x91, 0x8b,
    0xbc, 0x8e, 0xc4, 0xb3, 0x31, 0x39, 0x24, 0x93, 0xd4, 0x9a, 0x65, 0x14,
    0x51, 0xb6, 0x88, 0x6d, 0xb9, 0x36, 0xdb, 0xbb, 0x67, 0xff, 0xd9,
};

static IPicture *IndexedPicture(LONG width, LONG height)
{
    static const IID pictureId = {0x7bf80980, 0xbf32, 0x101a,
        {0x8b, 0xbb, 0x00, 0xaa, 0x00, 0x30, 0x0c, 0xab}};
    struct {
        BITMAPINFOHEADER header;
        RGBQUAD palette[16];
    } info;
    PICTDESC desc;
    IPicture *picture = NULL;
    unsigned char *bits;

    ZeroMemory(&info, sizeof(info));
    info.header.biSize = sizeof(info.header);
    info.header.biWidth = width;
    info.header.biHeight = height;
    info.header.biPlanes = 1;
    info.header.biBitCount = 4;
    info.palette[1].rgbBlue = 255;
    info.palette[2].rgbGreen = 255;
    info.palette[3].rgbRed = 255;
    ZeroMemory(&desc, sizeof(desc));
    desc.cbSizeofstruct = sizeof(desc);
    desc.picType = PICTYPE_BITMAP;
    desc.bmp.hbitmap = CreateDIBSection(NULL, (BITMAPINFO *)&info, DIB_RGB_COLORS,
        (void **)&bits, NULL, 0);
    if (!desc.bmp.hbitmap) return NULL;
    if (width == 4 && height == 3) {
        /* The DIB starts at the bottom. Each row occupies four bytes. */
        bits[0] = bits[1] = 0x11;
        bits[4] = bits[5] = 0x22;
        bits[8] = bits[9] = 0x33;
    }
    if (FAILED(makePicture(&desc, &pictureId, TRUE, (void **)&picture))) {
        DeleteObject(desc.bmp.hbitmap);
        return NULL;
    }
    return picture;
}

static int CheckRender(LONG width, LONG height, BOOL withinLimit)
{
    IPicture *source = IndexedPicture(width, height);
    HBITMAP rendered;
    DIBSECTION dib;
    const char *error;
    const unsigned char *bits;
    int row, column;
    int ok = 0;

    if (!source) return 0;
    error = RenderJpeg(source, &rendered);
    IPicture_Release(source);
    if (!withinLimit) {
        ok = !rendered && error && !strcmp(error, "JPEG exceeds the 16 MiB decoded image limit.");
    } else if (!error && rendered &&
        GetObject(rendered, sizeof(dib), &dib) == sizeof(dib) &&
        dib.dsBm.bmWidth == width && dib.dsBmih.biHeight == height &&
        dib.dsBm.bmBitsPixel == 24 && dib.dsBm.bmWidthBytes == ((width * 3 + 3) & ~3) &&
        dib.dsBm.bmBits) {
        ok = 1;
        if (width == 4 && height == 3) {
            bits = dib.dsBm.bmBits;
            for (row = 0; row < 3; ++row) {
                for (column = 0; column < 12; ++column) {
                    if (bits[row * 12 + column] != (column % 3 == row ? 255 : 0))
                        ok = 0;
                }
            }
        }
    }
    if (rendered) DeleteObject(rendered);
    return ok;
}

static int ReadSavedBmp(const char *path, unsigned char *bytes, DWORD size)
{
    BITMAPFILEHEADER fileHeader;
    BITMAPINFOHEADER info;
    DWORD read;
    BOOL ok;
    HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileSize(file, NULL) == size && ReadFile(file, bytes, size, &read, NULL) && read == size;
    CloseHandle(file);
    if (!ok) return 0;
    CopyMemory(&fileHeader, bytes, sizeof(fileHeader));
    CopyMemory(&info, bytes + sizeof(fileHeader), sizeof(info));
    return fileHeader.bfType == 0x4d42 && fileHeader.bfSize == size &&
        fileHeader.bfOffBits == sizeof(fileHeader) + sizeof(info) &&
        info.biSize == sizeof(info) && info.biWidth == 13 && info.biHeight == 7 &&
        info.biPlanes == 1 && info.biBitCount == 24 && info.biCompression == BI_RGB &&
        info.biSizeImage == size - fileHeader.bfOffBits;
}

static int WriteFixture(const char *path, const unsigned char *bytes, DWORD size)
{
    BOOL ok;
    HANDLE file = CreateFile(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = WriteBytes(file, bytes, size);
    CloseHandle(file);
    return ok;
}

static int CheckSave(void)
{
    unsigned char jpeg[sizeof(jpegWithoutDht) + RDCUVW_JPEG_DHT_BYTES];
    unsigned char full[334], withoutDht[334];
    const char *jpegPath = "render-full.jpg";
    const char *noDhtPath = "render-no-dht.jpg";
    const char *fullBmp = "render-full.bmp";
    const char *noDhtBmp = "render-no-dht.bmp";
    DWORD jpegSize = RdcuVwJpeg(jpegWithoutDht, sizeof(jpegWithoutDht), jpeg, sizeof(jpeg));
    PICTURE picture;
    DIBSECTION dib;
    int ok = 0;

    if (jpegSize != sizeof(jpeg) ||
        !WriteFixture(jpegPath, jpeg, jpegSize) ||
        !WriteFixture(noDhtPath, jpegWithoutDht, sizeof(jpegWithoutDht)))
        return 0;
    if (SaveDecodedBmp(jpegPath, fullBmp) != sizeof(full) ||
        SaveDecodedBmp(noDhtPath, noDhtBmp) != sizeof(withoutDht) ||
        !ReadSavedBmp(fullBmp, full, sizeof(full)) ||
        !ReadSavedBmp(noDhtBmp, withoutDht, sizeof(withoutDht)) ||
        memcmp(full, withoutDht, sizeof(full)) ||
        LoadPictureFile(jpegPath, &picture))
        return 0;
    if (GetObject(picture.bitmap, sizeof(dib), &dib) == sizeof(dib) && dib.dsBm.bmBits &&
        dib.dsBm.bmWidthBytes == 40 && dib.dsBmih.biHeight == 7)
        ok = !memcmp(full + sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER),
            dib.dsBm.bmBits, 40 * 7);
    ReleasePicture(&picture);
    return ok;
}

static int Check(int ok, const char *label)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", label);
    return !ok;
}

int main(void)
{
    int failures = 0;

    if (InitPictureLoader())
        makePicture = (MAKE_PICTURE)GetProcAddress(pictureLibrary, "OleCreatePictureIndirect");
    if (makePicture) {
        failures += Check(CheckRender(4, 3, TRUE), "4-bit source renders in bottom-up row order");
        /* At 1365 pixels the 24-bit rows pad to 4096 bytes. */
        failures += Check(CheckRender(1365, 4096, TRUE), "exactly 16 MiB accepted");
        failures += Check(CheckRender(1365, 4097, FALSE), "padded rows above 16 MiB refused");
        failures += Check(CheckSave(), "JPEGs with and without DHT save identical 24-bit BMPs");
    } else {
        failures += Check(0, "OLE picture support");
    }
    if (pictureLibrary) FreeLibrary(pictureLibrary);
    if (oleInitialized) coUninitialize();
    if (ole) FreeLibrary(ole);
    return failures ? 1 : 0;
}
