/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Adapted here for the RDC camera viewer.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Original VfW preview/check utility from documented AVICap APIs and vfw.h.
 * Built to subsystem 4.0 with no C runtime.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <vfw.h>
#include <olectl.h>
#include "rdcuvwjp.h"

#define VIEWER_TITLE "RDC Camera Viewer"
#define VIEWER_CLASS "RdcuCam"
#define PICTURE_CLASS "RdcuCamPicture"
#define MAX_FRAME (8UL * 1024 * 1024)
#define MAX_PICTURE (16UL * 1024 * 1024)
#define MJPG mmioFOURCC('M', 'J', 'P', 'G')
#define CAMERA_ERROR (WM_APP + 1)
#define TEST_BEGIN (WM_APP + 2)

enum { SelectCamera=100, Refresh, Preview, Stop, Format, Source, Snapshot, View, Capture=200 };
enum { Interactive, Test, List, ViewFile };
enum { Bmp, Jpeg };

typedef struct {
    HBITMAP bitmap;
    LONG width, height;
    WORD bits;
    int kind;
} PICTURE;

typedef struct {
    RDCUVW_SNAPSHOT_OUTCOME outcome;
    DWORD jpegBytes;
    const char *jpegNote;
} SNAPSHOT;

typedef HRESULT (WINAPI *CO_INIT)(LPVOID);
typedef void (WINAPI *CO_UNINIT)(void);
typedef HRESULT (WINAPI *MAKE_STREAM)(HGLOBAL, BOOL, LPSTREAM *);
typedef HRESULT (WINAPI *LOAD_PICTURE)(LPSTREAM, LONG, BOOL, REFIID, LPVOID *);

static HINSTANCE appInstance;
static HWND mainWindow, cameras, capture, statusWindow, pictureWindow;
static int connected, cameraFault, holdStatus, suppressErrors;
static DWORD frames, lastBytes, frameSize, frameCapacity;
static BOOL frameAllocFailed;
static const char frameAllocNote[] = "Frame buffer allocation failed";
static CRITICAL_SECTION errorLock;
static char cameraError[256];
static unsigned char *frameCopy;
static BITMAPINFOHEADER videoFormat;
static PICTURE displayed;
static HMODULE ole, pictureLibrary;
static CO_UNINIT coUninitialize;
static MAKE_STREAM makeStream;
static LOAD_PICTURE loadPicture;
static int triedOle, oleInitialized;

static int mode, testPreview, logFailed, testFinished, testExitCode = 1;
static UINT testDevice;
static DWORD testFrames, testStart;
static HANDLE logFile = INVALID_HANDLE_VALUE;
static char inputPath[MAX_PATH], logPath[MAX_PATH];

static void Status(const char *text)
{
    SetWindowText(statusWindow, text);
}

static LRESULT CALLBACK CameraError(HWND window, int id, LPCSTR description)
{
    (void)window;
    if (!id) return (LRESULT)TRUE; /* AVICap clears the prior error with ID0. */
    EnterCriticalSection(&errorLock);
    if (suppressErrors) {
        LeaveCriticalSection(&errorLock);
        return (LRESULT)TRUE;
    }
    wsprintf(cameraError, "Camera error %d: ", id);
    lstrcpyn(cameraError+lstrlen(cameraError), description ? description : "",
        sizeof(cameraError)-lstrlen(cameraError));
    LeaveCriticalSection(&errorLock);
    PostMessage(mainWindow, CAMERA_ERROR, 0, 0);
    return (LRESULT)TRUE;
}

static LRESULT CALLBACK Frame(HWND window, LPVIDEOHDR header)
{
    (void)window;
    if (header && header->lpData && header->dwBytesUsed) {
        EnterCriticalSection(&errorLock);
        frames++;
        lastBytes = header->dwBytesUsed;
        frameSize = 0;
        if (lastBytes <= frameCapacity && lastBytes <= header->dwBufferLength) {
            CopyMemory(frameCopy, header->lpData, lastBytes);
            frameSize = lastBytes;
        }
        LeaveCriticalSection(&errorLock);
    }
    return (LRESULT)TRUE;
}

static void FrameCounts(DWORD *count, DWORD *last)
{
    EnterCriticalSection(&errorLock);
    *count = frames;
    *last = lastBytes;
    LeaveCriticalSection(&errorLock);
}

/* An in-flight callback sees either the old buffer or the new one. */
static void ReplaceFrameBuffer(DWORD capacity)
{
    unsigned char *old, *next = NULL;
    if (capacity > MAX_FRAME) capacity = MAX_FRAME;
    if (capacity) next = HeapAlloc(GetProcessHeap(), 0, capacity);
    frameAllocFailed = capacity && !next;
    EnterCriticalSection(&errorLock);
    old = frameCopy;
    frameCopy = next;
    frameCapacity = next ? capacity : 0;
    frames = lastBytes = frameSize = 0;
    LeaveCriticalSection(&errorLock);
    if (old) HeapFree(GetProcessHeap(), 0, old);
}

static void Buttons(void)
{
    CAPDRIVERCAPS caps;
    ZeroMemory(&caps, sizeof(caps));
    if (connected) capDriverGetCaps(capture, &caps, sizeof(caps));
    EnableWindow(cameras, !connected);
    EnableWindow(GetDlgItem(mainWindow, Refresh), !connected);
    EnableWindow(GetDlgItem(mainWindow, Preview), capture && (connected || SendMessage(cameras, CB_GETCOUNT, 0, 0)>0));
    EnableWindow(GetDlgItem(mainWindow, Stop), connected);
    EnableWindow(GetDlgItem(mainWindow, Snapshot), connected);
    EnableWindow(GetDlgItem(mainWindow, Format), connected && caps.fHasDlgVideoFormat);
    EnableWindow(GetDlgItem(mainWindow, Source), connected && caps.fHasDlgVideoSource);
}

static void Enumerate(void)
{
    UINT i;
    char name[128], version[128], line[272];
    SendMessage(cameras, CB_RESETCONTENT, 0, 0);
    for (i=0; i<10; i++) {
        if (capGetDriverDescription(i, name, sizeof(name), version, sizeof(version))) {
            LRESULT row;
            name[sizeof(name) - 1] = version[sizeof(version) - 1] = 0;
            wsprintf(line, "%u: %s (%s)", i, name, version);
            row=SendMessage(cameras, CB_ADDSTRING, 0, (LPARAM)line);
            if (row!=CB_ERR && row!=CB_ERRSPACE)
                SendMessage(cameras, CB_SETITEMDATA, (WPARAM)row, i);
        }
    }
    if (SendMessage(cameras, CB_GETCOUNT, 0, 0)>0) {
        SendMessage(cameras, CB_SETCURSEL, 0, 0);
        Status("Select a camera and press Preview. Live images appear below.");
    } else Status("No VfW capture device found. Install the camera driver, then Refresh.");
    Buttons();
}

static BOOL ReadFormat(BITMAPINFOHEADER *header)
{
    DWORD size, read;
    BITMAPINFOHEADER *format;
    BOOL valid;
    size = capGetVideoFormatSize(capture);
    if (size < sizeof(*format) || size > 1024UL * 1024) return FALSE;
    format = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!format) return FALSE;
    read = capGetVideoFormat(capture, format, size);
    valid = read >= sizeof(*format) && read <= size &&
        format->biSize >= sizeof(*format) && format->biSize <= read;
    if (valid) *header = *format;
    HeapFree(GetProcessHeap(), 0, format);
    return valid;
}

static void RefreshFormat(void)
{
    ZeroMemory(&videoFormat, sizeof(videoFormat));
    ReadFormat(&videoFormat);
    ReplaceFrameBuffer(videoFormat.biSizeImage);
}

static const char *Fourcc(DWORD compression, char code[5])
{
    unsigned int i;
    if (compression == BI_RGB) return "RGB";
    for (i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)(compression >> (i * 8));
        code[i] = (c >= 32 && c < 127) ? (char)c : '.';
    }
    code[4] = 0;
    return code;
}

static void Describe(void)
{
    CAPSTATUS status;
    DWORD count, last;
    char line[384], code[5];
    if (!videoFormat.biSize) {
        Status("Connected; unable to read the camera format.");
        return;
    }
    ZeroMemory(&status, sizeof(status));
    capGetStatus(capture, &status, sizeof(status));
    FrameCounts(&count, &last);
    wsprintf(line, "%ld x %ld, %u bits, %s (0x%08lX)\r\n"
        "Preview=%s; frames observed=%lu; last buffer=%lu bytes%s%s",
        videoFormat.biWidth, videoFormat.biHeight, videoFormat.biBitCount,
        Fourcc(videoFormat.biCompression, code), videoFormat.biCompression,
        status.fLiveWindow ? "on" : "off", count, last,
        frameAllocFailed ? "\r\n" : "", frameAllocFailed ? frameAllocNote : "");
    Status(line);
}

static void Disconnect(void)
{
    if (!connected) return;
    capPreview(capture, FALSE);
    if (capDriverDisconnect(capture)) {
        connected = 0;
        ReplaceFrameBuffer(0);
        Status("Preview stopped; camera disconnected.");
    } else Status("Camera disconnect failed. Close " VIEWER_TITLE " to release the capture window.");
    Buttons();
}

static BOOL StartPreview(void)
{
    BOOL rate;
    holdStatus = 0;
    rate = capPreviewRate(capture, 66);
    if (!capPreview(capture, TRUE)) {
        cameraFault = 1;
        Status("Connected, but preview could not start. Choose Format or Source, then retry Preview.");
        return FALSE;
    }
    cameraFault = 0;
    if (rate) Describe();
    else Status("Preview started using the driver's default preview interval.");
    return TRUE;
}

static BOOL ConnectDevice(UINT index)
{
    if (!capture || !capDriverConnect(capture, index)) {
        Status("Camera connection failed. Check its driver and whether the camera is available.");
        return FALSE;
    }
    connected = 1;
    capPreviewScale(capture, TRUE);
    RefreshFormat();
    Buttons();
    return TRUE;
}

static void Connect(void)
{
    LRESULT row, index;
    if (!connected) {
        row = SendMessage(cameras, CB_GETCURSEL, 0, 0);
        if (row == CB_ERR) return;
        index = SendMessage(cameras, CB_GETITEMDATA, (WPARAM)row, 0);
        if (index < 0 || index > 9 || !ConnectDevice((UINT)index)) return;
    }
    StartPreview();
}

static BOOL InitPictureLoader(void)
{
    CO_INIT initialize;
    if (triedOle) return oleInitialized && loadPicture != NULL;
    triedOle = 1;
    ole = LoadLibrary("OLE32.DLL");
    if (!ole) return FALSE;
    initialize = (CO_INIT)GetProcAddress(ole, "CoInitialize");
    coUninitialize = (CO_UNINIT)GetProcAddress(ole, "CoUninitialize");
    makeStream = (MAKE_STREAM)GetProcAddress(ole, "CreateStreamOnHGlobal");
    if (!initialize || !coUninitialize || !makeStream || FAILED(initialize(NULL))) return FALSE;
    oleInitialized = 1;
    pictureLibrary = LoadLibrary("OLEAUT32.DLL");
    if (pictureLibrary) loadPicture = (LOAD_PICTURE)GetProcAddress(pictureLibrary, "OleLoadPicture");
    if (!loadPicture) {
        if (pictureLibrary) FreeLibrary(pictureLibrary);
        pictureLibrary = LoadLibrary("OLEPRO32.DLL");
        if (pictureLibrary) loadPicture = (LOAD_PICTURE)GetProcAddress(pictureLibrary, "OleLoadPicture");
    }
    return loadPicture != NULL;
}

static void ReleasePicture(PICTURE *picture)
{
    if (picture->bitmap) DeleteObject(picture->bitmap);
    ZeroMemory(picture, sizeof(*picture));
}

static const char *RenderJpeg(IPicture *picture, HBITMAP *result)
{
    short type;
    OLE_HANDLE source;
    BITMAP size;
    LONG widthHm, heightHm;
    DWORD row;
    BITMAPINFO info;
    HDC dc;
    HBITMAP dib;
    const char *renderError = "Unable to render the JPEG.";
    HGDIOBJ previous;
    void *pixels;

    *result = NULL;
    if (FAILED(IPicture_get_Type(picture, &type)) || type != PICTYPE_BITMAP ||
        FAILED(IPicture_get_Handle(picture, &source)) ||
        GetObject((HBITMAP)source, sizeof(size), &size) != sizeof(size) ||
        size.bmWidth <= 0 || size.bmHeight <= 0) return renderError;
    if (size.bmWidth > (LONG)(MAX_PICTURE / 3))
        return "JPEG exceeds the 16 MiB decoded image limit.";
    row = ((DWORD)size.bmWidth * 3 + 3) & ~3UL;
    if ((DWORD)size.bmHeight > MAX_PICTURE / row)
        return "JPEG exceeds the 16 MiB decoded image limit.";
    if (FAILED(IPicture_get_Width(picture, &widthHm)) || widthHm <= 0 ||
        FAILED(IPicture_get_Height(picture, &heightHm)) || heightHm <= 0) return renderError;

    /* OLE decodes at the display depth on low-colour displays.
     * The 24-bit DIB keeps the colours OLE decoded. */
    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size.bmWidth;
    info.bmiHeader.biHeight = size.bmHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    info.bmiHeader.biSizeImage = row * size.bmHeight;
    dc = CreateCompatibleDC(NULL);
    if (!dc) return renderError;
    dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (dib) {
        previous = SelectObject(dc, dib);
        if (previous && previous != HGDI_ERROR) {
            /* The HIMETRIC source starts at its lower edge. */
            if (SUCCEEDED(IPicture_Render(picture, dc, 0, 0, size.bmWidth, size.bmHeight,
                0, heightHm, widthHm, -heightHm, NULL)) && GdiFlush()) *result = dib;
            SelectObject(dc, previous);
        }
    }
    DeleteDC(dc);
    if (dib && !*result) DeleteObject(dib);
    return *result ? NULL : renderError;
}

static const char *DecodeJpeg(const unsigned char *source, DWORD bytes, PICTURE *picture)
{
    static const IID pictureId = {0x7bf80980, 0xbf32, 0x101a,
        {0x8b, 0xbb, 0x00, 0xaa, 0x00, 0x30, 0x0c, 0xab}};
    HGLOBAL memory;
    unsigned char *target;
    LPSTREAM stream = NULL;
    IPicture *olePicture = NULL;
    DWORD capacity = bytes + RDCUVW_JPEG_DHT_BYTES;
    const char *error = "The OLE picture library could not decode the JPEG.";
    if (!InitPictureLoader()) return "OLE JPEG picture support is unavailable.";
    memory = GlobalAlloc(GMEM_MOVEABLE, capacity);
    if (!memory) return "Unable to allocate a JPEG stream.";
    target = GlobalLock(memory);
    if (!target) {
        GlobalFree(memory);
        return "Unable to lock the JPEG stream.";
    }
    bytes = RdcuVwJpeg(source, bytes, target, capacity);
    GlobalUnlock(memory);
    if (!bytes || FAILED(makeStream(memory, TRUE, &stream))) {
        GlobalFree(memory);
        return bytes ? "Unable to create a JPEG stream." : "Invalid or incomplete JPEG.";
    }
    /* The stream owns the HGLOBAL from here. */
    if (SUCCEEDED(loadPicture(stream, bytes, FALSE, &pictureId, (void **)&olePicture)) && olePicture)
        error = RenderJpeg(olePicture, &picture->bitmap);
    if (olePicture) IPicture_Release(olePicture);
    IStream_Release(stream);
    return error;
}

static const char *LoadPictureFile(const char *path, PICTURE *picture)
{
    unsigned char signature[2], *data;
    DWORD bytes, read;
    BITMAP info;
    const char *error = NULL;
    HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ZeroMemory(picture, sizeof(*picture));
    if (file == INVALID_HANDLE_VALUE) return "Unable to open the picture file.";
    if (!ReadFile(file, signature, sizeof(signature), &read, NULL) || read != sizeof(signature)) {
        CloseHandle(file);
        return "Unable to read the picture file.";
    }
    if (signature[0] == 'B' && signature[1] == 'M') {
        CloseHandle(file);
        picture->kind = Bmp;
        picture->bitmap = (HBITMAP)LoadImage(NULL, path, IMAGE_BITMAP, 0, 0,
            LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    } else if (signature[0] == 0xff && signature[1] == 0xd8) {
        picture->kind = Jpeg;
        bytes = GetFileSize(file, NULL);
        if (bytes <= sizeof(signature) || bytes > MAX_PICTURE) {
            CloseHandle(file);
            return bytes > MAX_PICTURE ? "JPEG exceeds the 16 MiB file size limit."
                : "Invalid or incomplete JPEG.";
        }
        data = HeapAlloc(GetProcessHeap(), 0, bytes);
        if (data) {
            CopyMemory(data, signature, sizeof(signature));
            if (ReadFile(file, data + 2, bytes - 2, &read, NULL) && read == bytes - 2)
                error = DecodeJpeg(data, bytes, picture);
            else error = "Unable to read the JPEG file.";
            HeapFree(GetProcessHeap(), 0, data);
        } else error = "Unable to allocate the JPEG input buffer.";
        CloseHandle(file);
    } else {
        CloseHandle(file);
        return "The picture must be a BMP or JPEG file.";
    }
    if (!error && picture->bitmap && GetObject(picture->bitmap, sizeof(info), &info) == sizeof(info) &&
        info.bmWidth > 0 && info.bmHeight > 0 && info.bmBitsPixel && info.bmPlanes) {
        picture->width = info.bmWidth;
        picture->height = info.bmHeight;
        picture->bits = (WORD)(info.bmBitsPixel * info.bmPlanes);
        return NULL;
    }
    ReleasePicture(picture);
    return error ? error : "Unable to load the picture bitmap.";
}

static LRESULT CALLBACK PictureProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    PAINTSTRUCT paint;
    RECT area;
    HDC dc, memory;
    HGDIOBJ previous;
    int width, height, drawWidth, drawHeight;
    if (message == WM_PAINT) {
        dc = BeginPaint(window, &paint);
        GetClientRect(window, &area);
        width = area.right;
        height = area.bottom;
        if (displayed.bitmap && width > 0 && height > 0) {
            drawWidth = width;
            drawHeight = MulDiv(width, displayed.height, displayed.width);
            if (drawHeight < 0 || drawHeight > height) {
                drawHeight = height;
                drawWidth = MulDiv(height, displayed.width, displayed.height);
            }
            if (drawWidth < 1) drawWidth = 1;
            if (drawHeight < 1) drawHeight = 1;
            memory = CreateCompatibleDC(dc);
            if (memory) {
                previous = SelectObject(memory, displayed.bitmap);
                if (previous) {
                    SetStretchBltMode(dc, COLORONCOLOR);
                    StretchBlt(dc, (width - drawWidth) / 2, (height - drawHeight) / 2,
                        drawWidth, drawHeight, memory, 0, 0, displayed.width, displayed.height, SRCCOPY);
                    SelectObject(memory, previous);
                }
                DeleteDC(memory);
            }
        }
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_DESTROY) {
        pictureWindow = NULL;
        holdStatus = 0;
        ReleasePicture(&displayed);
        return 0;
    }
    return DefWindowProc(window, message, w, l);
}

static BOOL PickFile(char path[MAX_PATH], BOOL save)
{
    static const char bmpFilter[] = "Bitmap files (*.bmp)\0*.bmp\0";
    static const char pictureFilter[] =
        "Bitmap and JPEG files\0*.bmp;*.jpg;*.jpeg;*.mjpg;*.mjpeg\0"
        "Bitmap files (*.bmp)\0*.bmp\0"
        "JPEG files\0*.jpg;*.jpeg;*.mjpg;*.mjpeg\0"
        "All files (*.*)\0*.*\0";
    OPENFILENAME dialog;
    ZeroMemory(&dialog, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = mainWindow;
    dialog.lpstrFilter = save ? bmpFilter : pictureFilter;
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = save ? "bmp" : NULL;
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (save) {
        dialog.Flags |= OFN_OVERWRITEPROMPT;
        return GetSaveFileName(&dialog);
    }
    dialog.Flags |= OFN_FILEMUSTEXIST;
    return GetOpenFileName(&dialog);
}

static void OpenView(void)
{
    PICTURE picture;
    const char *error;
    char path[MAX_PATH] = "", title[96];
    RECT area;
    if (!PickFile(path, FALSE)) return;
    error = LoadPictureFile(path, &picture);
    if (error) {
        holdStatus = 0;
        Status(error);
        return;
    }
    if (pictureWindow) DestroyWindow(pictureWindow);
    GetWindowRect(mainWindow, &area);
    wsprintf(title, "%s - %s %ld x %ld, %u bits", VIEWER_TITLE,
        picture.kind == Bmp ? "BMP" : "JPEG", picture.width, picture.height, picture.bits);
    displayed = picture;
    pictureWindow = CreateWindow(PICTURE_CLASS, title, WS_OVERLAPPEDWINDOW,
        area.left, area.top, area.right - area.left, area.bottom - area.top,
        mainWindow, NULL, appInstance, NULL);
    holdStatus = pictureWindow != NULL;
    if (pictureWindow) {
        ShowWindow(pictureWindow, SW_SHOW);
        Status(title);
    } else {
        ReleasePicture(&displayed);
        Status("Unable to open the picture window.");
    }
}

static BOOL WriteBytes(HANDLE file, const void *data, DWORD bytes)
{
    DWORD written;
    return WriteFile(file, data, bytes, &written, NULL) && written == bytes;
}

static DWORD FileBytes(const char *path)
{
    DWORD bytes;
    HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    bytes = GetFileSize(file, NULL);
    CloseHandle(file);
    return bytes == INVALID_FILE_SIZE ? 0 : bytes;
}

static BOOL JpegPath(const char *bmpPath, char path[MAX_PATH])
{
    const char *p, *stem = bmpPath, *extension = NULL;
    int end;
    for (p = bmpPath; *p; p = CharNext(p)) {
        if (*p == '\\' || *p == '/' || *p == ':') {
            stem = p + 1;
            extension = NULL;
        } else if (*p == '.' && p != stem) extension = p;
    }
    end = (int)((extension ? extension : p) - bmpPath);
    if (end > MAX_PATH - 5) return FALSE;
    lstrcpyn(path, bmpPath, end + 1);
    lstrcpy(path + end, ".jpg");
    return lstrcmpi(bmpPath, path) != 0;
}

static void SaveJpeg(const char *path, SNAPSHOT *result)
{
    unsigned char *raw, *jpeg;
    DWORD bytes, capacity, create = CREATE_NEW;
    HANDLE file;
    result->jpegNote = frameAllocFailed ? frameAllocNote : "no complete JPEG frame";
    if (!frameCapacity) return;
    raw = HeapAlloc(GetProcessHeap(), 0, frameCapacity);
    if (!raw) {
        result->jpegNote = "JPEG buffer allocation failed";
        return;
    }
    EnterCriticalSection(&errorLock);
    bytes = frameSize;
    if (bytes) CopyMemory(raw, frameCopy, bytes);
    LeaveCriticalSection(&errorLock);
    if (!bytes) {
        HeapFree(GetProcessHeap(), 0, raw);
        return;
    }
    capacity = bytes + RDCUVW_JPEG_DHT_BYTES;
    jpeg = HeapAlloc(GetProcessHeap(), 0, capacity);
    if (jpeg) bytes = RdcuVwJpeg(raw, bytes, jpeg, capacity);
    HeapFree(GetProcessHeap(), 0, raw);
    if (!jpeg) {
        result->jpegNote = "JPEG buffer allocation failed";
        return;
    }
    if (bytes) {
        if (mode == Test) create = CREATE_ALWAYS;
        else if (GetFileAttributes(path) != (DWORD)-1) {
            if (MessageBox(mainWindow, "Replace the existing JPEG snapshot?", VIEWER_TITLE,
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) create = CREATE_ALWAYS;
            else {
                result->jpegNote = "JPEG replacement declined";
                HeapFree(GetProcessHeap(), 0, jpeg);
                return;
            }
        }
        file = CreateFile(path, GENERIC_WRITE, 0, NULL, create, FILE_ATTRIBUTE_NORMAL, NULL);
        result->jpegNote = "JPEG write failed";
        if (file != INVALID_HANDLE_VALUE) {
            if (WriteBytes(file, jpeg, bytes)) {
                result->jpegBytes = bytes;
                result->jpegNote = NULL;
            }
            CloseHandle(file);
            if (!result->jpegBytes) DeleteFile(path);
        }
    }
    HeapFree(GetProcessHeap(), 0, jpeg);
}

/* Some AVICap drivers cannot turn a JPEG capture into a readable DIB. */
static DWORD SaveDecodedBmp(const char *jpegPath, const char *bmpPath)
{
    PICTURE picture;
    DIBSECTION dib;
    BITMAPFILEHEADER header;
    DWORD bytes, written = 0;
    HANDLE file;
    if (LoadPictureFile(jpegPath, &picture)) return 0;
    /* The fallback takes a written JPEG sidecar. Only its 24-bit DIB
     * has the pixel layout this writer expects. */
    if (picture.kind == Jpeg && GetObject(picture.bitmap, sizeof(dib), &dib) == sizeof(dib)) {
        bytes = (DWORD)dib.dsBm.bmWidthBytes * picture.height;
        dib.dsBmih.biSizeImage = bytes;
        ZeroMemory(&header, sizeof(header));
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof(header) + sizeof(dib.dsBmih);
        header.bfSize = header.bfOffBits + bytes;
        file = CreateFile(bmpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            if (WriteBytes(file, &header, sizeof(header)) &&
                WriteBytes(file, &dib.dsBmih, sizeof(dib.dsBmih)) &&
                WriteBytes(file, dib.dsBm.bmBits, bytes)) written = header.bfSize;
            CloseHandle(file);
            if (!written) DeleteFile(bmpPath);
        }
    }
    ReleasePicture(&picture);
    return written;
}

static BOOL RgbFormat(void)
{
    return videoFormat.biCompression == BI_RGB || videoFormat.biCompression == BI_BITFIELDS;
}

static void TakeSnapshot(const char *path, SNAPSHOT *result)
{
    char jpeg[MAX_PATH];
    PICTURE picture;
    RDCUVW_SNAPSHOT_INPUT input;
    ZeroMemory(result, sizeof(*result));
    ZeroMemory(&input, sizeof(input));
    input.rgb = RgbFormat();
    input.mjpeg = videoFormat.biCompression == MJPG;
    result->jpegNote = "not needed";
    EnterCriticalSection(&errorLock);
    suppressErrors = 1;
    LeaveCriticalSection(&errorLock);
    input.grabbed = capGrabFrameNoStop(capture);
    if (input.grabbed) input.saved = capFileSaveDIB(capture, path);
    EnterCriticalSection(&errorLock);
    suppressErrors = 0;
    LeaveCriticalSection(&errorLock);

    if (input.saved || !input.rgb) {
        if (!LoadPictureFile(path, &picture)) {
            input.readable = picture.kind == Bmp;
            ReleasePicture(&picture);
        }
    }
    if (input.saved && input.readable) input.savedBytes = FileBytes(path);
    RdcuVwSnapshot(&input, &result->outcome);
    if (!result->outcome.trySidecar) return;

    if (!JpegPath(path, jpeg)) result->jpegNote = "invalid JPEG sidecar path";
    else if (mode == Test && !lstrcmpi(jpeg, logPath))
        result->jpegNote = "JPEG sidecar path matches the test log";
    else {
        SaveJpeg(jpeg, result);
        input.jpegBytes = result->jpegBytes;
        RdcuVwSnapshot(&input, &result->outcome);
        if (result->outcome.tryDecode) {
            input.decodedBytes = SaveDecodedBmp(jpeg, path);
            RdcuVwSnapshot(&input, &result->outcome);
        }
    }
}

static void SnapshotDialog(void)
{
    char path[MAX_PATH] = "rdcusnap.bmp", line[160], jpeg[80];
    SNAPSHOT result;
    if (!PickFile(path, TRUE)) return;
    TakeSnapshot(path, &result);
    holdStatus = 1;
    if (result.outcome.bmpBytes) wsprintf(line, "Saved BMP (%lu bytes).", result.outcome.bmpBytes);
    else wsprintf(line, "%s.", result.outcome.bmpError);
    if (result.jpegBytes) wsprintf(jpeg, " Saved JPEG (%lu bytes).", result.jpegBytes);
    else if (result.outcome.trySidecar)
        wsprintf(jpeg, " JPEG: %s.", result.jpegNote);
    else jpeg[0] = 0;
    lstrcat(line, jpeg);
    Status(line);
}

static void Log(char *line)
{
    int i;
    for (i = 0; line[i]; i++) {
        unsigned char c = (unsigned char)line[i];
        if (c < 32 || c > 126) line[i] = '?';
    }
    if (!WriteBytes(logFile, line, i) || !WriteBytes(logFile, "\r\n", 2)) logFailed = 1;
}

static void LogDevices(void)
{
    UINT i;
    char name[128], version[128], line[1400] = "devices=", entry[144];
    for (i = 0; i < 10; i++) {
        if (capGetDriverDescription(i, name, sizeof(name), version, sizeof(version))) {
            name[sizeof(name) - 1] = 0;
            wsprintf(entry, "%s%u:%s", line[8] ? ", " : "", i, name);
            lstrcat(line, entry);
        }
    }
    Log(line);
}

static void LogView(const PICTURE *picture)
{
    char line[80];
    if (picture) wsprintf(line, "view=%ldx%ldx%u", picture->width, picture->height, picture->bits);
    else lstrcpy(line, "view=fail");
    Log(line);
}

static int LogResult(const char *reason)
{
    char line[160];
    lstrcpy(line, reason ? "result=FAIL" : "result=PASS");
    Log(line);
    if (reason) {
        wsprintf(line, "reason=%s", reason);
        Log(line);
    }
    return reason || logFailed ? 1 : 0;
}

static void FinishTest(const char *reason, BOOL snapshot)
{
    SNAPSHOT result;
    PICTURE picture;
    DWORD count, last;
    int viewed = 0;
    char line[MAX_PATH + 64], code[5];
    if (testFinished) return;
    testFinished = 1;
    if (mainWindow) KillTimer(mainWindow, 1);
    FrameCounts(&count, &last);
    ZeroMemory(&result, sizeof(result));
    if (snapshot) TakeSnapshot(inputPath, &result);
    if (result.outcome.bmpBytes && !LoadPictureFile(inputPath, &picture)) {
        viewed = picture.kind == Bmp;
        if (!viewed) ReleasePicture(&picture);
    }
    wsprintf(line, "connect=%s", connected ? "ok" : "fail");
    Log(line);
    wsprintf(line, "preview=%s", testPreview ? "ok" : "fail");
    Log(line);
    if (videoFormat.biSize)
        wsprintf(line, "format=%ldx%ld %u %s", videoFormat.biWidth, videoFormat.biHeight,
            videoFormat.biBitCount, Fourcc(videoFormat.biCompression, code));
    else lstrcpy(line, "format=unknown");
    Log(line);
    wsprintf(line, "frames=%lu", count);
    Log(line);
    wsprintf(line, "lastbytes=%lu", last);
    Log(line);
    if (frameAllocFailed) {
        wsprintf(line, "framebuffer=%s", frameAllocNote);
        Log(line);
    }
    wsprintf(line, "snapshot=%s bytes=%lu", inputPath, result.outcome.bmpBytes);
    Log(line);
    LogView(viewed ? &picture : NULL);
    if (viewed) ReleasePicture(&picture);
    if (result.jpegBytes) wsprintf(line, "jpeg=ok bytes=%lu", result.jpegBytes);
    else wsprintf(line, "jpeg=%s", result.jpegNote ? result.jpegNote : "not attempted");
    Log(line);
    if (!reason) {
        if (!result.outcome.bmpBytes) reason = result.outcome.bmpError;
        else if (!viewed) reason = "Saved BMP could not be loaded";
        else if (result.outcome.jpegRequiredMissing) reason = result.jpegNote;
    }
    testExitCode = LogResult(reason);
    if (mainWindow) DestroyWindow(mainWindow);
}

static void CheckTest(void)
{
    DWORD count, last;
    FrameCounts(&count, &last);
    if (count >= testFrames) FinishTest(NULL, TRUE);
    else if (GetTickCount() - testStart >= 60000UL)
        FinishTest("Timed out waiting for preview frames", TRUE);
}

static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == TEST_BEGIN) {
        if (!ConnectDevice(testDevice)) FinishTest("Camera connection failed", FALSE);
        else if (!(testPreview = StartPreview())) FinishTest("Could not start preview", FALSE);
        else {
            testStart = GetTickCount();
            if (!SetTimer(window, 1, 50, NULL)) FinishTest("Could not start frame timer", FALSE);
        }
        return 0;
    }
    if (message == WM_COMMAND && mode == Interactive) {
        switch (LOWORD(w)) {
        case Refresh: if (!connected) Enumerate(); break;
        case Preview: Connect(); break;
        case Stop: Disconnect(); break;
        case Format:
        case Source:
            if (connected) {
                capPreview(capture, FALSE);
                if (LOWORD(w) == Format) capDlgVideoFormat(capture);
                else capDlgVideoSource(capture);
                RefreshFormat();
                StartPreview();
            }
            break;
        case Snapshot: if (connected) SnapshotDialog(); break;
        case View: OpenView(); break;
        }
        return 0;
    }
    if (message == WM_TIMER) {
        if (mode == Test) CheckTest();
        else if (connected && !cameraFault && !holdStatus) Describe();
        return 0;
    }
    if (message == CAMERA_ERROR) {
        char error[256];
        EnterCriticalSection(&errorLock);
        lstrcpy(error, cameraError);
        LeaveCriticalSection(&errorLock);
        cameraFault = 1;
        Status(error);
        return 0;
    }
    if (message == WM_SIZE && cameras && statusWindow) {
        int width = LOWORD(l), height = HIWORD(l);
        int i, buttonWidth = (width - 40) / 7;
        const int ids[] = {Preview, Stop, Refresh, Format, Source, Snapshot, View};
        if (buttonWidth < 1) buttonWidth = 1;
        MoveWindow(cameras, 8, 8, width > 16 ? width - 16 : 1, 240, TRUE);
        for (i = 0; i < 7; i++)
            MoveWindow(GetDlgItem(window, ids[i]), 8 + i * (buttonWidth + 4), 40, buttonWidth, 28, TRUE);
        if (capture) MoveWindow(capture, 8, 76, width > 16 ? width - 16 : 1,
            height > 160 ? height - 160 : 1, TRUE);
        MoveWindow(statusWindow, 8, height > 76 ? height - 76 : 0, width > 16 ? width - 16 : 1, 68, TRUE);
        return 0;
    }
    if (message == WM_CLOSE && mode == Test) {
        FinishTest("Viewer closed before the test finished", FALSE);
        return 0;
    }
    if (message == WM_DESTROY) {
        KillTimer(window, 1);
        if (pictureWindow) DestroyWindow(pictureWindow);
        if (capture) {
            capSetCallbackOnFrame(capture, NULL);
            capSetCallbackOnError(capture, NULL);
            if (connected) { capPreview(capture, FALSE); capDriverDisconnect(capture); }
            DestroyWindow(capture);
            capture = NULL;
        }
        ReplaceFrameBuffer(0);
        PostQuitMessage(mode == Test ? testExitCode : 0);
        return 0;
    }
    return DefWindowProc(window, message, w, l);
}

/* Read the ANSI command line, accepting quoted paths and empty arguments. */
static int NextArg(const char **command, char arg[MAX_PATH])
{
    const char *p = *command;
    int used = 0, quoted = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    while (*p && (quoted || (*p != ' ' && *p != '\t'))) {
        if (*p == '"') quoted = !quoted;
        else {
            if (used == MAX_PATH - 1) return -1;
            arg[used++] = *p;
        }
        p++;
    }
    arg[used] = 0;
    *command = p;
    return quoted ? -1 : 1;
}

static BOOL Number(const char *arg, DWORD *value)
{
    DWORD number = 0, digit;
    if (!*arg) return FALSE;
    while (*arg) {
        if (*arg < '0' || *arg > '9') return FALSE;
        digit = *arg++ - '0';
        if (number > (0xffffffffUL - digit) / 10) return FALSE;
        number = number * 10 + digit;
    }
    *value = number;
    return TRUE;
}

static BOOL FullPath(const char *arg, char path[MAX_PATH])
{
    DWORD size;
    if (!*arg) return FALSE;
    size = GetFullPathName(arg, MAX_PATH, path, NULL);
    return size && size < MAX_PATH;
}

static BOOL ParseCommand(const char *command)
{
    char arg[MAX_PATH];
    DWORD device;
    int found = NextArg(&command, arg);
    if (!found) return TRUE;
    if (found < 0 || (arg[0] != '/' && arg[0] != '-')) return FALSE;
    if (!lstrcmpi(arg + 1, "test")) {
        mode = Test;
        if (NextArg(&command, arg) != 1 || !Number(arg, &device) || device > 9 ||
            NextArg(&command, arg) != 1 || !Number(arg, &testFrames) || !testFrames) return FALSE;
        testDevice = (UINT)device;
    } else if (!lstrcmpi(arg + 1, "list")) mode = List;
    else if (!lstrcmpi(arg + 1, "view")) mode = ViewFile;
    else return FALSE;
    if (mode != List && (NextArg(&command, arg) != 1 || !FullPath(arg, inputPath))) return FALSE;
    if (NextArg(&command, arg) != 1 || !FullPath(arg, logPath) || NextArg(&command, arg) != 0) return FALSE;
    if (mode != List && !lstrcmpi(inputPath, logPath)) return FALSE;
    return TRUE;
}

static HWND Button(const char *name, int id)
{
    return CreateWindow("BUTTON", name, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 1, 1, mainWindow, (HMENU)id, appInstance, NULL);
}

static BOOL CreateViewer(void)
{
    WNDCLASS wc;
    RECT client, work;
    int width, height;
    ZeroMemory(&wc, sizeof(wc));
    wc.hInstance = appInstance;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = VIEWER_CLASS;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    if (!RegisterClass(&wc)) return FALSE;
    wc.lpfnWndProc = PictureProc;
    wc.lpszClassName = PICTURE_CLASS;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (!RegisterClass(&wc)) return FALSE;
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) {
        work.left = work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    width = work.right - work.left - 40;
    height = work.bottom - work.top - 40;
    if (width > 800) width = 800;
    if (height > 680) height = 680;
    mainWindow = CreateWindow(VIEWER_CLASS, VIEWER_TITLE, WS_OVERLAPPEDWINDOW,
        work.left + 20, work.top + 20, width, height, NULL, NULL, appInstance, NULL);
    if (!mainWindow) return FALSE;
    cameras = CreateWindow("COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
        CBS_DROPDOWNLIST | WS_VSCROLL, 8, 8, 760, 240, mainWindow, (HMENU)SelectCamera, appInstance, NULL);
    if (!cameras || !Button("&Preview", Preview) || !Button("&Stop", Stop) ||
        !Button("&Refresh", Refresh) || !Button("&Format...", Format) || !Button("S&ource...", Source) ||
        !Button("S&napshot...", Snapshot) || !Button("&View...", View)) return FALSE;
    statusWindow = CreateWindow("STATIC", "", WS_CHILD | WS_VISIBLE,
        0, 0, 1, 1, mainWindow, NULL, appInstance, NULL);
    if (!statusWindow) return FALSE;
    capture = capCreateCaptureWindow("Camera preview", WS_CHILD | WS_VISIBLE,
        8, 76, 760, 480, mainWindow, Capture);
    if (capture) {
        if (!capSetCallbackOnError(capture, CameraError) || !capSetCallbackOnFrame(capture, Frame)) {
            DestroyWindow(capture);
            capture = NULL;
        }
    }
    if (capture && mode == Interactive) Enumerate();
    if (!capture) Status("Unable to initialize the AVICap preview window.");
    Buttons();
    GetClientRect(mainWindow, &client);
    SendMessage(mainWindow, WM_SIZE, 0, MAKELPARAM(client.right, client.bottom));
    return TRUE;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    MSG message;
    PICTURE picture;
    BOOL read;
    int result = 1;
    const char *error;
    (void)previous;
    appInstance = instance;
    if (!ParseCommand(command)) return 1;
    InitializeCriticalSection(&errorLock);
    if (mode != Interactive) {
        logFile = CreateFile(logPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (logFile == INVALID_HANDLE_VALUE) goto done;
        if (mode == List || mode == Test) LogDevices();
    }
    if (mode == List) result = logFailed;
    else if (mode == ViewFile) {
        error = LoadPictureFile(inputPath, &picture);
        LogView(error ? NULL : &picture);
        if (!error) ReleasePicture(&picture);
        result = LogResult(error);
    } else if (!CreateViewer()) {
        if (mode == Test) FinishTest("Unable to create the viewer window", FALSE);
    } else {
        ShowWindow(mainWindow, show);
        UpdateWindow(mainWindow);
        if (mode == Test) {
            if (!PostMessage(mainWindow, TEST_BEGIN, 0, 0)) FinishTest("Could not queue the camera test", FALSE);
        } else {
            SetFocus(GetDlgItem(mainWindow, Preview));
            SetTimer(mainWindow, 1, 500, NULL);
        }
        while ((read = GetMessage(&message, NULL, 0, 0)) > 0) {
            if (mode == Test || !IsDialogMessage(mainWindow, &message)) {
                TranslateMessage(&message);
                DispatchMessage(&message);
            }
        }
        if (!read) result = (int)message.wParam;
    }
done:
    if (mainWindow && IsWindow(mainWindow)) DestroyWindow(mainWindow);
    if (logFile != INVALID_HANDLE_VALUE && !CloseHandle(logFile)) result = 1;
    if (pictureLibrary) FreeLibrary(pictureLibrary);
    if (oleInitialized) coUninitialize();
    if (ole) FreeLibrary(ole);
    DeleteCriticalSection(&errorLock);
    return result;
}

void WINAPI ViewerEntry(void)
{
    const char *command = GetCommandLine();
    char executable[MAX_PATH];
    STARTUPINFO startup;
    if (NextArg(&command, executable) != 1) ExitProcess(1);
    GetStartupInfo(&startup);
    ExitProcess(WinMain(GetModuleHandle(NULL), NULL, (LPSTR)command,
        (startup.dwFlags & STARTF_USESHOWWINDOW) ? startup.wShowWindow : SW_SHOWNORMAL));
}
