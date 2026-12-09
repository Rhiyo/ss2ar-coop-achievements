/*
 * SS2R mod loader (winhttp.dll)
 *
 * System Shock 2: 25th Anniversary Remaster imports winhttp.dll, and Windows looks for it in
 * the game folder first. This DLL takes that place. It forwards every winhttp export to the
 * real system DLL and, when the host process is the Remaster, loads every *.dll it finds in
 * the game's mods folder. Each of those is a native mod that does its own work in DllMain.
 *
 * The loader changes nothing in the game by itself. What was loaded is written to
 * modloader.log next to the exe.
 */
#define MOD_LOG_NAME "modloader.log"
#include "common.h"

#define LOADER_VERSION "1.0.0"

/* ------------------------------------------------------------------------------------
 * winhttp forwarding
 * ---------------------------------------------------------------------------------- */
#define WINHTTP_EXPORTS(X) \
    X(DllCanUnloadNow) X(DllGetClassObject) X(DllRegisterServer) X(DllUnregisterServer) \
    X(WinHttpAddRequestHeaders) X(WinHttpCheckPlatform) X(WinHttpCloseHandle) X(WinHttpConnect) \
    X(WinHttpCrackUrl) X(WinHttpCreateProxyResolver) X(WinHttpCreateUrl) \
    X(WinHttpDetectAutoProxyConfigUrl) X(WinHttpFreeProxyResult) X(WinHttpFreeProxyResultEx) \
    X(WinHttpFreeProxySettings) X(WinHttpGetDefaultProxyConfiguration) \
    X(WinHttpGetIEProxyConfigForCurrentUser) X(WinHttpGetProxyForUrl) X(WinHttpGetProxyForUrlEx) \
    X(WinHttpGetProxyForUrlEx2) X(WinHttpGetProxyResult) X(WinHttpGetProxyResultEx) \
    X(WinHttpGetProxySettingsVersion) X(WinHttpOpen) X(WinHttpOpenRequest) \
    X(WinHttpQueryAuthSchemes) X(WinHttpQueryDataAvailable) X(WinHttpQueryHeaders) \
    X(WinHttpQueryOption) X(WinHttpReadData) X(WinHttpReadProxySettings) \
    X(WinHttpReceiveResponse) X(WinHttpResetAutoProxy) X(WinHttpSendRequest) \
    X(WinHttpSetCredentials) X(WinHttpSetDefaultProxyConfiguration) X(WinHttpSetOption) \
    X(WinHttpSetStatusCallback) X(WinHttpSetTimeouts) X(WinHttpTimeFromSystemTime) \
    X(WinHttpTimeToSystemTime) X(WinHttpWebSocketClose) X(WinHttpWebSocketCompleteUpgrade) \
    X(WinHttpWebSocketQueryCloseStatus) X(WinHttpWebSocketReceive) X(WinHttpWebSocketSend) \
    X(WinHttpWebSocketShutdown) X(WinHttpWriteData) X(WinHttpWriteProxySettings)

/* One pointer per export, filled from the real DLL; each export is a bare jmp through it,
 * so arguments and return values pass through untouched. A missing function jumps to
 * missing_export, which fails cleanly instead of crashing on a null pointer. */
static int missing_export(void) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }

#define X(n) __attribute__((used)) void *p_##n = (void *)missing_export;
WINHTTP_EXPORTS(X)
#undef X

#define X(n) __asm__(".globl " #n "\n" #n ":\n\tjmp *p_" #n "(%rip)\n");
__asm__(".text\n");
WINHTTP_EXPORTS(X)
#undef X

static HMODULE g_real;

static void load_real_winhttp(void)
{
    char path[MAX_PATH];
    UINT n = GetSystemDirectoryA(path, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 20) return;
    strcat(path, "\\winhttp.dll");
    g_real = LoadLibraryA(path);
    if (!g_real) return;
#define X(n) { FARPROC f = GetProcAddress(g_real, #n); if (f) p_##n = (void *)f; }
    WINHTTP_EXPORTS(X)
#undef X
}


static void load_mods(void)
{
    char dir[MAX_PATH], pattern[MAX_PATH + 16];
    DWORD n = GetModuleFileNameA(NULL, dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    char *slash = strrchr(dir, '\\');
    if (!slash) return;
    slash[1] = 0;
    if (strlen(dir) > MAX_PATH - 80) { mlog("game path too long - no mods loaded"); return; }
    snprintf(pattern, sizeof pattern, "%smods\\*.dll", dir);

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) { mlog("no native mods in %smods", dir); return; }
    int count = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char path[MAX_PATH * 2];
        snprintf(path, sizeof path, "%smods\\%s", dir, fd.cFileName);
        HMODULE m = LoadLibraryA(path);
        if (m) { mlog("loaded mods\\%s", fd.cFileName); count++; }
        else mlog("FAILED to load mods\\%s (error %lu)", fd.cFileName, GetLastError());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    mlog("%d native mod(s) loaded", count);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_log_cs);
        init_log_path();
        load_real_winhttp();
        if (!host_is_ss2r()) return TRUE;
        mlog("mod loader %s", LOADER_VERSION);
        if (!g_real) mlog("WARNING: could not load the system winhttp.dll");
        load_mods();
    }
    return TRUE;
}
