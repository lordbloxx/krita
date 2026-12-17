// SPDX-License-Identifier: CC0-1.0
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

static wchar_t directory[32768];
static wchar_t application[32768];
static wchar_t command[32768];

static int launch_error(const wchar_t *message, const wchar_t *args, DWORD error)
{
    if (!args || !*args) {
        MessageBoxW(NULL, message, L"Krita EX", MB_OK | MB_ICONERROR);
    }
    return error ? (int)error : 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show)
{
    static const wchar_t suffix[] = L"\\bin\\krita.exe";
    (void)instance;
    (void)previous;
    (void)show;
    DWORD n = GetModuleFileNameW(NULL, directory, ARRAYSIZE(directory));
    if (!n || n >= ARRAYSIZE(directory)) {
        return launch_error(L"O caminho do Krita EX nao pode ser lido.", args, ERROR_FILENAME_EXCED_RANGE);
    }
    wchar_t *last = wcsrchr(directory, L'\\');
    if (!last) return launch_error(L"Pasta do Krita EX nao encontrada.", args, ERROR_PATH_NOT_FOUND);
    size_t root = (size_t)(last - directory);
    size_t app_len = root + ARRAYSIZE(suffix) - 1;
    size_t args_len = args ? wcslen(args) : 0;
    if (app_len + args_len + 4 >= ARRAYSIZE(command)) {
        return launch_error(L"Caminho ou argumentos muito longos.", args, ERROR_FILENAME_EXCED_RANGE);
    }
    wmemcpy(application, directory, root);
    wmemcpy(application + root, suffix, ARRAYSIZE(suffix));
    directory[root] = 0;
    wcscat(directory, L"\\bin");
    command[0] = L'"';
    wmemcpy(command + 1, application, app_len);
    size_t end = app_len + 1;
    command[end++] = L'"';
    if (args_len) {
        command[end++] = L' ';
        wmemcpy(command + end, args, args_len);
        end += args_len;
    }
    command[end] = 0;

    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION process = {0};
    startup.cb = sizeof(startup);
    if (!CreateProcessW(application, command, NULL, NULL, FALSE, 0, NULL,
                        args_len ? NULL : directory, &startup, &process)) {
        return launch_error(L"Nao foi possivel abrir bin\\krita.exe. Extraia o ZIP completo e tente novamente.",
                            args, GetLastError());
    }
    CloseHandle(process.hThread);
    DWORD code = 1;
    if (WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0) {
        if (!GetExitCodeProcess(process.hProcess, &code)) code = 1;
    }
    CloseHandle(process.hProcess);
    return (int)code;
}
