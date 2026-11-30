#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "GameFiles.h"

/* MedgeNetLauncher.rc numbers each set's files from these IDs. */
#define IDR_GAME_FILES_V1_0 3000
#define IDR_GAME_FILES_V1_1 3100

/* These paths are relative to <game>\TdGame, and MedgeNetLauncher.rc embeds each set in this order. */
static const wchar_t* const GAME_FILE_PATHS[] = {
    L"CookedPC\\UI\\TdUI_FrontEnd_Online.upk",
    L"Localization\\CHS\\TdGameUI.chs",
    L"Localization\\CHT\\TdGameUI.cht",
    L"Localization\\CZE\\TdGameUI.cze",
    L"Localization\\DEU\\TdGameUI.deu",
    L"Localization\\ESN\\TdGameUI.esn",
    L"Localization\\FRA\\TdGameUI.fra",
    L"Localization\\HUN\\TdGameUI.hun",
    L"Localization\\INT\\TdGameUI.int",
    L"Localization\\ITA\\TdGameUI.ita",
    L"Localization\\JPN\\TdGameUI.JPN",
    L"Localization\\KOR\\TdGameUI.kor",
    L"Localization\\POL\\TdGameUI.pol",
    L"Localization\\POR\\TdGameUI.por",
    L"Localization\\RUS\\TdGameUI.rus",
};

static BOOL remove_last_component(wchar_t* path)
{
    wchar_t* slash = NULL;
    wchar_t* p;
    for (p = path; *p; p++) {
        if (*p == L'\\' || *p == L'/') slash = p;
    }
    if (!slash)
        return FALSE;
    *slash = L'\0';
    return TRUE;
}

static BOOL append_component(wchar_t* path, const wchar_t* name)
{
    if (lstrlenW(path) + 1 + lstrlenW(name) >= MAX_PATH)
        return FALSE;
    lstrcatW(path, L"\\");
    lstrcatW(path, name);
    return TRUE;
}

static BOOL is_directory(const wchar_t* path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

BOOL find_game_install(const wchar_t* exePath, GameInstall* install)
{
    DWORD unused;
    DWORD infoSize = GetFileVersionInfoSizeW(exePath, &unused);
    void* info;
    VS_FIXEDFILEINFO* fixed = NULL;
    UINT fixedSize = 0;
    DWORD version = 0;
    wchar_t cookedPc[MAX_PATH];

    if (!infoSize)
        return FALSE;
    info = HeapAlloc(GetProcessHeap(), 0, infoSize);
    if (!info)
        return FALSE;
    if (GetFileVersionInfoW(exePath, 0, infoSize, info) &&
        VerQueryValueW(info, L"\\", (void**)&fixed, &fixedSize) && fixedSize >= sizeof(*fixed))
        version = fixed->dwFileVersionMS;
    HeapFree(GetProcessHeap(), 0, info);

    /* Base game executables are 1.0.0.0 or 1.0.1.0, and the DLC version is 1.1.0.0. */
    if (HIWORD(version) == 1 && LOWORD(version) == 0)
        install->firstResource = IDR_GAME_FILES_V1_0;
    else if (HIWORD(version) == 1 && LOWORD(version) == 1)
        install->firstResource = IDR_GAME_FILES_V1_1;
    else
        return FALSE;

    /* The exe is <game>\Binaries\MirrorsEdge.exe. */
    lstrcpynW(install->tdGame, exePath, MAX_PATH);
    if (!remove_last_component(install->tdGame) || !remove_last_component(install->tdGame) ||
        !append_component(install->tdGame, L"TdGame"))
        return FALSE;

    lstrcpyW(cookedPc, install->tdGame);
    return append_component(cookedPc, L"CookedPC") && is_directory(cookedPc);
}

static BOOL load_embedded_file(HMODULE resources, WORD id, const void** data, DWORD* size)
{
    HRSRC resource = FindResourceA(resources, MAKEINTRESOURCEA(id), RT_RCDATA);
    HGLOBAL loaded = resource ? LoadResource(resources, resource) : NULL;
    *data = loaded ? LockResource(loaded) : NULL;
    *size = resource ? SizeofResource(resources, resource) : 0;
    return *data && *size;
}

static BOOL file_matches(const wchar_t* path, const void* data, DWORD size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER fileSize;
    void* contents;
    DWORD read = 0;
    BOOL matches = FALSE;

    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    if (GetFileSizeEx(file, &fileSize) && fileSize.QuadPart == size) {
        contents = HeapAlloc(GetProcessHeap(), 0, size);
        if (contents) {
            matches = ReadFile(file, contents, size, &read, NULL) && read == size &&
                      memcmp(contents, data, size) == 0;
            HeapFree(GetProcessHeap(), 0, contents);
        }
    }
    CloseHandle(file);
    return matches;
}

/* Writes a temp file beside path and moves it over path, so the game never reads a partial file.
 * The move fails instead while the game holds path open. */
static BOOL replace_file(const wchar_t* path, const void* data, DWORD size)
{
    wchar_t temp[MAX_PATH];
    HANDLE file;
    DWORD written = 0;
    DWORD attributes;
    BOOL ok;

    if (lstrlenW(path) + lstrlenW(L".medgenet") >= MAX_PATH)
        return FALSE;
    lstrcpyW(temp, path);
    lstrcatW(temp, L".medgenet");

    file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(file, data, size, &written, NULL) && written == size && FlushFileBuffers(file);
    CloseHandle(file);

    /* MoveFileEx won't replace a read-only file. */
    attributes = GetFileAttributesW(path);
    if (ok && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(path, attributes & ~FILE_ATTRIBUTE_READONLY);

    ok = ok && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok)
        DeleteFileW(temp);
    return ok;
}

GameFilesResult install_game_files(HMODULE resources, const GameInstall* install)
{
    GameFilesResult result = GAME_FILES_CURRENT;
    UINT i;

    for (i = 0; i < ARRAYSIZE(GAME_FILE_PATHS); i++) {
        wchar_t path[MAX_PATH];
        wchar_t folder[MAX_PATH];
        const void* data;
        DWORD size;

        lstrcpyW(path, install->tdGame);
        if (!append_component(path, GAME_FILE_PATHS[i])) {
            result = GAME_FILES_FAILED;
            continue;
        }

        /* Only installed languages have a Localization folder, and the game never reads the others. */
        lstrcpyW(folder, path);
        if (!remove_last_component(folder) || !is_directory(folder))
            continue;

        if (!load_embedded_file(resources, (WORD)(install->firstResource + i), &data, &size)) {
            result = GAME_FILES_FAILED;
            continue;
        }
        if (file_matches(path, data, size))
            continue;
        if (!replace_file(path, data, size)) {
            result = GAME_FILES_FAILED;
            continue;
        }
        if (result == GAME_FILES_CURRENT)
            result = GAME_FILES_INSTALLED;
    }
    return result;
}
