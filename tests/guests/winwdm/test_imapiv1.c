/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <assert.h>
#include <stdlib.h>
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>

static HRESULT WINAPI fake_create(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
static DWORD WINAPI fake_ticks(void);
static void WINAPI fake_sleep(DWORD);
static DWORD WINAPI fake_mapping(LPCWSTR, LPWSTR, DWORD);

#define CoCreateInstance fake_create
#define GetTickCount fake_ticks
#define Sleep fake_sleep
#define QueryDosDeviceW fake_mapping
#define main imapi_main
#include "rdcuimv1.c"
#undef main

static const wchar_t target[] = L"\\Device\\CdRom2";
static unsigned attempts, found_at, closes, releases, selected, index;
static DWORD ticks;
static int ambiguous, path_failed;

static ULONG WINAPI release_master(Master *m)
{
    (void)m;
    ++releases;
    return 0;
}

static HRESULT WINAPI open_master(Master *m)
{
    (void)m;
    return S_OK;
}

static HRESULT WINAPI close_master(Master *m)
{
    (void)m;
    ++closes;
    return S_OK;
}

static ULONG WINAPI release_joliet(Joliet *j)
{
    (void)j;
    return 0;
}

static HRESULT WINAPI format(Master *m, REFIID iid, void **j)
{
    static Joliet joliet;
    static const JolietOps v = {NULL, NULL, release_joliet, NULL, NULL, NULL, NULL};
    (void)m;
    assert(IsEqualIID(iid, &joliet_id));
    joliet.v = &v;
    *j = &joliet;
    return S_OK;
}

static ULONG WINAPI release_item(Recorder *item)
{
    (void)item;
    return 0;
}

static Recorder other, wanted;

static HRESULT WINAPI names(Recorder *item, BSTR *vendor, BSTR *product, BSTR *revision)
{
    (void)revision;
    if (item == &wanted) return E_FAIL;
    *vendor = SysAllocString(L"QEMU");
    *product = SysAllocString(L"MMC Writer");
    return S_OK;
}

static HRESULT WINAPI id(Recorder *item, BSTR *value)
{
    *value = SysAllocString(item == &wanted ? L"WRITER" : L"OTHER");
    return S_OK;
}

static HRESULT WINAPI path(Recorder *item, BSTR *value)
{
    if (item == &wanted && path_failed) return E_FAIL;
    *value = SysAllocString(item == &wanted ? L"\\\\?\\recorder" :
                            ambiguous ? L"d:\\" : L"\\Device\\CdRom1");
    return S_OK;
}

static ULONG WINAPI release_items(Recorders *items)
{
    (void)items;
    return 0;
}

static HRESULT WINAPI next_item(Recorders *items, ULONG count, Recorder **item, ULONG *got)
{
    (void)items;
    assert(count == 1);
    if (attempts < found_at || index == 2) {
        *got = 0;
        return S_FALSE;
    }
    *item = index++ ? &wanted : &other;
    *got = 1;
    return S_OK;
}

static HRESULT WINAPI enumerate(Master *m, Recorders **items)
{
    static Recorders list;
    static const RecordersOps v = {NULL, NULL, release_items, next_item};
    (void)m;
    list.v = &v;
    index = 0;
    *items = &list;
    return S_OK;
}

static HRESULT WINAPI select_item(Master *m, Recorder *item)
{
    (void)m;
    assert(item == &wanted);
    ++selected;
    return S_OK;
}

static HRESULT WINAPI fake_create(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID *out)
{
    static Master m;
    static const MasterOps v = {NULL, NULL, release_master, open_master, NULL, NULL, format, enumerate, NULL,
           select_item, NULL, NULL, NULL, NULL, close_master};
    assert(!outer && ctx == CLSCTX_ALL && IsEqualCLSID(clsid, &master_class) && IsEqualIID(iid, &master_id));
    m.v = &v;
    ++attempts;
    *out = &m;
    return S_OK;
}

static DWORD WINAPI fake_ticks(void)
{
    return ticks;
}

static void WINAPI fake_sleep(DWORD ms)
{
    assert(ms && ms <= 2000);
    ticks += ms;
}

static DWORD WINAPI fake_mapping(LPCWSTR name, LPWSTR out, DWORD count)
{
    assert(!wcscmp(name, L"D:") || !wcscmp(name, L"recorder"));
    assert(count > sizeof(target) / sizeof(target[0]));
    wcscpy(out, target);
    return (DWORD)wcslen(target) + 1;
}

int main(void)
{
    static const RecorderOps v = {NULL, NULL, release_item, NULL, NULL, NULL, names, id, path};
    Master *m;
    Joliet *j;
    _set_error_mode(_OUT_TO_STDERR);
    setvbuf(stdout, NULL, _IONBF, 0);
    other.v = &v;
    wanted.v = &v;

    assert(associated(L"\\Device\\CdRom2", L"D:", target));
    assert(associated(L"d:\\", L"D:", target));
    assert(!associated(L"D:\\file", L"D:", target));
    assert(!associated(L"\\Device\\CdRom21", L"D:", target));

    found_at = 3;
    assert(discover(L"D:", &m, &j) == S_OK);
    assert(attempts == 3 && ticks == 4000 && selected == 1 && closes == 2 && releases == 2);
    j->v->release(j);
    m->v->close(m);
    m->v->release(m);

    ambiguous = 1;
    assert(FAILED(open_writer(L"D:", &m, &j)) && selected == 1);
    ambiguous = 0;
    path_failed = 1;
    assert(FAILED(open_writer(L"D:", &m, &j)) && selected == 1);
    path_failed = 0;

    attempts = closes = releases = 0;
    found_at = 99;
    ticks = 0;
    assert(FAILED(discover(L"D:", &m, &j)));
    assert(ticks == 60000 && attempts == 31 && closes == attempts && releases == attempts && selected == 1);
    puts("XP IMAPI recorder discovery fixtures passed");
    return 0;
}
