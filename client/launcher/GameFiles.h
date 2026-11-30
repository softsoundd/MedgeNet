#pragma once

#include <windows.h>

struct GameInstall {
    wchar_t tdGame[MAX_PATH];
    WORD firstResource;
};

enum GameFilesResult {
    GAME_FILES_CURRENT,
    GAME_FILES_INSTALLED,
    GAME_FILES_FAILED
};

/* Finds <game>\TdGame and the matching file set from the game exe's path and file version.
 * Returns FALSE for a version or folder layout that MedgeNet has no game files for. */
BOOL find_game_install(const wchar_t* exePath, GameInstall* install);

/* Replaces each installed file that differs from its copy embedded in resources.
 * Returns GAME_FILES_FAILED if any file could not be replaced, such as one the game holds open. */
GameFilesResult install_game_files(HMODULE resources, const GameInstall* install);
