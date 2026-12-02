/*
 * rdcuimv1.c - the IMAPI v1 program of the class guest rig's optical case
 * (tests/guests/winwdm/README.md, case uasburn, legs imapiv1-burn and
 * native-writer-260 on Windows XP). Test code only. A Win32 console program
 * built with MSVC 6.0 (build-rdcuimv1.cmd).
 *
 *   rdcuimv1 X: FOLDER   the MSDiscMasterObj opened, the Joliet format made
 *                        active, the recorder associated with X: selected,
 *                        ALPHA.BIN and BETA.TXT of FOLDER staged as streams of
 *                        a temporary compound file, then RecordDisc(simulate
 *                        FALSE, eject FALSE). The leg compares the files read
 *                        back from X:.
 *
 * Each line starts "IM "; the last is "IM burn PASS|FAIL hr=..."; the exit
 * code is 0 only with PASS.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsvc.h>
#include <ole2.h>
#include <oleauto.h>
#include <stdio.h>
#include <wchar.h>

/* MSVC 6.0 has no imapi.h, and none is copied here. Only the vtable slots
 * this program calls are named; the others are placeholders. The interfaces
 * are Microsoft's documented IMAPI interfaces (learn.microsoft.com, Windows
 * API index, "imapi.h": IDiscMaster, IDiscRecorder, IEnumDiscRecorders,
 * IJolietDiscMaster). The slot order and GUIDs are those of Microsoft's
 * interface metadata, repository github.com/microsoft/win32metadata, commit
 * 28f487f630b0b9233bb2aad4fd29f5a94c3cc41d, file
 * generation/WinSDK/RecompiledIdlHeaders/um/imapi.h: IDiscMaster Open,
 * EnumDiscMasterFormats, GetActiveDiscMasterFormat,
 * SetActiveDiscMasterFormat, EnumDiscRecorders, GetActiveDiscRecorder,
 * SetActiveDiscRecorder, ClearFormatContent, ProgressAdvise,
 * ProgressUnadvise, RecordDisc, Close; IDiscRecorder Init, GetRecorderGUID,
 * GetRecorderType, GetDisplayNames, GetBasePnPID, GetPath; IEnumDiscRecorders Next; and
 * IJolietDiscMaster GetTotalDataBlocks, GetUsedDataBlocks,
 * GetDataBlockSize, AddData, each after IUnknown's three.
 */
typedef struct Master Master;
typedef struct Recorder Recorder;
typedef struct Recorders Recorders;
typedef struct Joliet Joliet;
typedef void (STDMETHODCALLTYPE *UnusedSlot)(void);

typedef struct {
    UnusedSlot query, reference;
    ULONG (STDMETHODCALLTYPE *release)(Master *);
    HRESULT (STDMETHODCALLTYPE *open)(Master *);
    UnusedSlot enum_formats, active_format;
    HRESULT (STDMETHODCALLTYPE *format)(Master *, REFIID, void **);
    HRESULT (STDMETHODCALLTYPE *recorders)(Master *, Recorders **);
    UnusedSlot active_recorder;
    HRESULT (STDMETHODCALLTYPE *select)(Master *, Recorder *);
    UnusedSlot clear, advise, unadvise;
    HRESULT (STDMETHODCALLTYPE *burn)(Master *, BYTE, BYTE);
    HRESULT (STDMETHODCALLTYPE *close)(Master *);
} MasterOps;
struct Master { const MasterOps *v; };
typedef struct {
    UnusedSlot query, reference;
    ULONG (STDMETHODCALLTYPE *release)(Recorder *);
    UnusedSlot init, guid, type;
    HRESULT (STDMETHODCALLTYPE *names)(Recorder *, BSTR *, BSTR *, BSTR *);
    HRESULT (STDMETHODCALLTYPE *id)(Recorder *, BSTR *);
    HRESULT (STDMETHODCALLTYPE *path)(Recorder *, BSTR *);
} RecorderOps;
struct Recorder { const RecorderOps *v; };
typedef struct {
    UnusedSlot query, reference;
    ULONG (STDMETHODCALLTYPE *release)(Recorders *);
    HRESULT (STDMETHODCALLTYPE *next)(Recorders *, ULONG, Recorder **, ULONG *);
} RecordersOps;
struct Recorders { const RecordersOps *v; };
typedef struct {
    UnusedSlot query, reference;
    ULONG (STDMETHODCALLTYPE *release)(Joliet *);
    UnusedSlot total, used, block;
    HRESULT (STDMETHODCALLTYPE *add)(Joliet *, IStorage *, LONG);
} JolietOps;
struct Joliet { const JolietOps *v; };

static const CLSID master_class = {0x520cca63, 0x51a5, 0x11d3,
                                  {0x91, 0x44, 0x00, 0x10, 0x4b, 0xa1, 0x1c, 0x5e}};
static const IID master_id = {0x520cca62, 0x51a5, 0x11d3,
                             {0x91, 0x44, 0x00, 0x10, 0x4b, 0xa1, 0x1c, 0x5e}};
static const IID joliet_id = {0xe3bc42ce, 0x4e5c, 0x11d3,
                             {0x91, 0x44, 0x00, 0x10, 0x4b, 0xa1, 0x1c, 0x5e}};

static int associated(const wchar_t *path, const wchar_t *letter, const wchar_t *target)
{
    wchar_t alias[1024];
    int dos_path;
    if (!path) return 0;
    dos_path = !wcsncmp(path, L"\\\\.\\", 4) || !wcsncmp(path, L"\\\\?\\", 4) ||
               !wcsncmp(path, L"\\??\\", 4);
    if (dos_path) path += 4;
    if (!_wcsnicmp(path, letter, 2) && (!path[2] || (path[2] == L'\\' && !path[3]))) return 1;
    return target[0] && (!_wcsicmp(path, target) ||
           (dos_path && QueryDosDeviceW(path, alias, sizeof(alias) / sizeof(alias[0])) &&
            !_wcsicmp(alias, target)));
}

static HRESULT select_writer(Master *m, const wchar_t *letter, const wchar_t *target)
{
    Recorders *items;
    Recorder *item, *writer = NULL;
    BSTR vendor, product, revision, id, path;
    HRESULT hr, names_hr, id_hr, path_hr;
    ULONG got, count = 0, matched = 0;
    int same;
    hr = m->v->recorders(m, &items);
    printf("IM enum hr=%08lx\n", (DWORD)hr);
    if (FAILED(hr)) {
        printf("IM recorders count=0 matched=0 enum_hr=%08lx\n", (DWORD)hr);
        return hr;
    }
    while ((hr = items->v->next(items, 1, &item, &got)) == S_OK && got == 1) {
        ++count;
        vendor = product = revision = id = path = NULL;
        names_hr = item->v->names(item, &vendor, &product, &revision);
        id_hr = item->v->id(item, &id);
        path_hr = item->v->path(item, &path);
        same = SUCCEEDED(path_hr) && associated(path, letter, target);
        printf("IM recorder index=%lu vendor=\"%ls\" product=\"%ls\" id=\"%ls\" path=\"%ls\" "
               "names_hr=%08lx id_hr=%08lx path_hr=%08lx match=%u\n",
               count, vendor ? vendor : L"", product ? product : L"", id ? id : L"",
               path ? path : L"", (DWORD)names_hr, (DWORD)id_hr, (DWORD)path_hr, (unsigned)same);
        if (same && ++matched == 1) {
            writer = item;
            item = NULL;
        }
        SysFreeString(vendor);
        SysFreeString(product);
        SysFreeString(revision);
        SysFreeString(id);
        SysFreeString(path);
        if (item) item->v->release(item);
    }
    printf("IM recorders count=%lu matched=%lu next_hr=%08lx\n", count, matched, (DWORD)hr);
    if (SUCCEEDED(hr)) hr = matched == 1 ? m->v->select(m, writer) : E_FAIL;
    printf("IM select hr=%08lx\n", (DWORD)hr);
    if (writer) writer->v->release(writer);
    items->v->release(items);
    return hr;
}

static HRESULT add_file(IStorage *root, const char *folder, const char *name, const wchar_t *entry)
{
    char path[MAX_PATH];
    BYTE buffer[1024];
    FILE *file;
    IStream *stream;
    HRESULT hr;
    size_t n;
    ULONG written;
    if (strlen(folder) + strlen(name) + 2 > MAX_PATH) return E_INVALIDARG;
    sprintf(path, "%s\\%s", folder, name);
    file = fopen(path, "rb");
    if (!file) return E_FAIL;
    hr = IStorage_CreateStream(root, entry, STGM_CREATE | STGM_WRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &stream);
    if (SUCCEEDED(hr)) {
        while ((n = fread(buffer, 1, sizeof(buffer), file)) != 0) {
            hr = IStream_Write(stream, buffer, (ULONG)n, &written);
            if (FAILED(hr)) break;
            if (written != n) {
                hr = STG_E_WRITEFAULT;
                break;
            }
        }
        if (ferror(file)) hr = E_FAIL;
        IStream_Release(stream);
    }
    fclose(file);
    return hr;
}

static HRESULT stage(Joliet *j, const char *folder)
{
    IStorage *root;
    HRESULT hr;
    hr = StgCreateDocfile(NULL, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE | STGM_DELETEONRELEASE,
                         0, &root);
    if (FAILED(hr)) return hr;
    hr = add_file(root, folder, "ALPHA.BIN", L"ALPHA.BIN");
    if (SUCCEEDED(hr)) hr = add_file(root, folder, "BETA.TXT", L"BETA.TXT");
    if (SUCCEEDED(hr)) hr = j->v->add(j, root, 0);
    IStorage_Release(root);
    return hr;
}

static HRESULT open_writer(const wchar_t *letter, Master **master, Joliet **joliet)
{
    Master *m;
    Joliet *j = NULL;
    wchar_t target[1024];
    DWORD map_error = 0;
    HRESULT hr;
    if (!QueryDosDeviceW(letter, target, sizeof(target) / sizeof(target[0]))) {
        map_error = GetLastError();
        target[0] = 0;
    }
    printf("IM drive-map drive=%ls target=\"%ls\" error=%lu\n", letter, target, map_error);
    hr = CoCreateInstance(&master_class, NULL, CLSCTX_ALL, &master_id, (void **)&m);
    printf("IM create hr=%08lx\n", (DWORD)hr);
    if (FAILED(hr)) return hr;
    hr = m->v->open(m);
    printf("IM open hr=%08lx\n", (DWORD)hr);
    if (SUCCEEDED(hr)) {
        hr = m->v->format(m, &joliet_id, (void **)&j);
        printf("IM joliet hr=%08lx\n", (DWORD)hr);
        if (SUCCEEDED(hr)) hr = select_writer(m, letter, target);
        if (SUCCEEDED(hr)) {
            *master = m;
            *joliet = j;
            return hr;
        }
        if (j) j->v->release(j);
        m->v->close(m);
    }
    m->v->release(m);
    return hr;
}

static HRESULT service_running(void)
{
    SC_HANDLE scm, service;
    SERVICE_STATUS status;
    DWORD state = 0, err = 0;
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) err = GetLastError();
    else {
        service = OpenServiceA(scm, "ImapiService", SERVICE_QUERY_STATUS);
        if (!service) err = GetLastError();
        else {
            if (QueryServiceStatus(service, &status)) state = status.dwCurrentState;
            else err = GetLastError();
            CloseServiceHandle(service);
        }
        CloseServiceHandle(scm);
    }
    printf("IM service state=%lu error=%lu\n", state, err);
    if (!err && state != SERVICE_RUNNING) err = ERROR_SERVICE_NOT_ACTIVE;
    return HRESULT_FROM_WIN32(err);
}

static HRESULT discover(const wchar_t *letter, Master **m, Joliet **j)
{
    DWORD start = GetTickCount(), elapsed, remaining, attempt = 0;
    HRESULT hr;
    for (;;) {
        printf("IM discovery attempt=%lu elapsed_ms=%lu\n", ++attempt, GetTickCount() - start);
        hr = open_writer(letter, m, j);
        if (SUCCEEDED(hr)) return hr;
        elapsed = GetTickCount() - start;
        if (elapsed >= 60000) return hr;
        remaining = 60000 - elapsed;
        Sleep(remaining < 2000 ? remaining : 2000);
    }
}

static HRESULT record(const wchar_t *letter, const char *folder)
{
    Master *m;
    Joliet *j;
    DWORD start;
    HRESULT close_hr, hr = service_running();
    if (SUCCEEDED(hr)) hr = discover(letter, &m, &j);
    if (FAILED(hr)) {
        printf("IM discovery FAIL RIG - recorder for %ls unavailable hr=%08lx\n", letter, (DWORD)hr);
        return hr;
    }
    hr = stage(j, folder);
    printf("IM stage hr=%08lx\n", (DWORD)hr);
    if (SUCCEEDED(hr)) {
        start = GetTickCount();
        hr = m->v->burn(m, FALSE, FALSE);
        printf("IM record ms=%lu hr=%08lx\n", GetTickCount() - start, (DWORD)hr);
    }
    j->v->release(j);
    close_hr = m->v->close(m);
    m->v->release(m);
    return SUCCEEDED(hr) ? close_hr : hr;
}

int main(int argc, char **argv)
{
    HRESULT hr = E_INVALIDARG;
    wchar_t letter[3];
    setvbuf(stdout, NULL, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS);
    if (argc == 3 && strlen(argv[1]) == 2 && argv[1][1] == ':' &&
        MultiByteToWideChar(CP_ACP, 0, argv[1], -1, letter, 3)) {
        printf("IM expected drive=%s\n", argv[1]);
        hr = CoInitialize(NULL);
        if (SUCCEEDED(hr)) {
            hr = record(letter, argv[2]);
            CoUninitialize();
        }
    }
    printf("IM burn %s hr=%08lx\n", SUCCEEDED(hr) ? "PASS" : "FAIL", (DWORD)hr);
    return SUCCEEDED(hr) ? 0 : 1;
}
