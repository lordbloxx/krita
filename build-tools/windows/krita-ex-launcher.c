// SPDX-License-Identifier: CC0-1.0
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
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

static HANDLE child_handle(DWORD id, DWORD access)
{
    HANDLE source = GetStdHandle(id);
    HANDLE clone;
    if (source && source != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &clone,
                        0, TRUE, DUPLICATE_SAME_ACCESS)) return clone;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    return CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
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

    STARTUPINFOEXW startup = {0};
    PROCESS_INFORMATION process = {0};
    startup.StartupInfo.cb = sizeof(STARTUPINFOW);
    HANDLE handles[3] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    BOOL launched = FALSE;
    DWORD error = ERROR_INVALID_HANDLE;
    if (!args_len) {
        launched = CreateProcessW(application, command, NULL, NULL, FALSE, 0,
                                  NULL, directory, &startup.StartupInfo, &process);
        if (!launched) error = GetLastError();
    } else {
        handles[0] = child_handle(STD_INPUT_HANDLE, GENERIC_READ);
        handles[1] = child_handle(STD_OUTPUT_HANDLE, GENERIC_WRITE);
        handles[2] = child_handle(STD_ERROR_HANDLE, GENERIC_WRITE);
        if (handles[0] != INVALID_HANDLE_VALUE && handles[1] != INVALID_HANDLE_VALUE &&
            handles[2] != INVALID_HANDLE_VALUE) {
            SIZE_T bytes = 0;
            InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
            startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, bytes);
            if (!startup.lpAttributeList) {
                error = ERROR_NOT_ENOUGH_MEMORY;
            } else {
                if (InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes)) {
                    if (UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                            PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), NULL, NULL)) {
                        startup.StartupInfo.cb = sizeof(startup);
                        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
                        startup.StartupInfo.hStdInput = handles[0];
                        startup.StartupInfo.hStdOutput = handles[1];
                        startup.StartupInfo.hStdError = handles[2];
                        launched = CreateProcessW(application, command, NULL, NULL, TRUE,
                            EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &startup.StartupInfo, &process);
                    }
                    if (!launched) error = GetLastError();
                    DeleteProcThreadAttributeList(startup.lpAttributeList);
                } else {
                    error = GetLastError();
                }
                HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
            }
        }
        for (size_t i = 0; i < ARRAYSIZE(handles); ++i) {
            if (handles[i] != INVALID_HANDLE_VALUE) CloseHandle(handles[i]);
        }
    }
    if (!launched) {
        return launch_error(L"Nao foi possivel abrir bin\\krita.exe. Extraia o ZIP completo e tente novamente.",
                            args, error);
    }
    CloseHandle(process.hThread);
    DWORD code = 1;
    if (WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0) {
        if (!GetExitCodeProcess(process.hProcess, &code)) code = 1;
    }
    CloseHandle(process.hProcess);
    return (int)code;
}
