/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Hold an active directory search while the host replaces the card. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int WaitForFile(const char *name, int present)
{
    DWORD start = GetTickCount();
    do {
        if ((GetFileAttributesA(name) != ((DWORD)-1)) == present)
            return 1;
        Sleep(500);
    } while (GetTickCount() - start < 180000UL);
    return 0;
}

int main(int argc, char **argv)
{
    char dir[] = "D:\\HOLD";
    char pattern[] = "D:\\HOLD\\OLD?.BIN";
    char marker[] = "D:\\TESTDATA.BIN";
    WIN32_FIND_DATAA entry;
    HANDLE search;
    int absent, back, directory_ok, search_ok;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 2 || strlen(argv[1]) != 1 || argv[1][0] < 'D' || argv[1][0] > 'N')
        return 2;
    dir[0] = pattern[0] = marker[0] = argv[1][0];
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (GetFileAttributesA(marker) == ((DWORD)-1) ||
        !SetCurrentDirectoryA(dir)) {
        puts("E0 CHECK held-directory FAIL first card or directory missing");
        puts("E0 CHECK held-swap FAIL search not opened");
        return 1;
    }
    if (GetFileAttributesA("OLD1.BIN") == ((DWORD)-1) ||
        GetFileAttributesA("OLD2.BIN") == ((DWORD)-1)) {
        puts("E0 CHECK held-directory FAIL two old entries required");
        puts("E0 CHECK held-swap FAIL search not opened");
        SetCurrentDirectoryA("C:\\");
        return 1;
    }
    search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        puts("E0 CHECK held-directory FAIL no first directory entry");
        puts("E0 CHECK held-swap FAIL search not opened");
        SetCurrentDirectoryA("C:\\");
        return 1;
    }
    puts("E0 WANT cut card");
    absent = WaitForFile(marker, 0);
    printf("E0 CHECK card-absent %s\n", absent ? "PASS" : "FAIL");
    puts("E0 WANT plug card");
    back = WaitForFile(marker, 1);
    directory_ok = absent && back &&
                   GetFileAttributesA("OLD1.BIN") == ((DWORD)-1) &&
                   GetFileAttributesA("OLD2.BIN") == ((DWORD)-1) &&
                   GetFileAttributesA(dir) == ((DWORD)-1);
    search_ok = back && !FindNextFileA(search, &entry);
    printf("E0 CHECK held-directory %s\n", directory_ok ? "PASS" : "FAIL");
    printf("E0 CHECK held-swap %s\n", directory_ok && search_ok ? "PASS" : "FAIL");
    FindClose(search);
    SetCurrentDirectoryA("C:\\");
    return directory_ok && search_ok ? 0 : 1;
}
