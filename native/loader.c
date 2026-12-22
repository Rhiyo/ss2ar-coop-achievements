/*
 * SS2R mod loader (winhttp.dll)
 *
 * System Shock 2: 25th Anniversary Remaster imports winhttp.dll, and Windows looks for it in
 * the game folder first. This DLL takes that place. It forwards every winhttp export to the
 * real system DLL and, when the host process is the Remaster, loads every *.dll it finds in
 * the game's mods folder. Each of those is a native mod that does its own work in DllMain.
 *
 * The loader does not touch the game's code. It also makes the game remember the Mods
 * menu's list between launches (see "remembering the Mods menu" below). What it did is
 * written to modloader.log next to the exe.
 */
#define MOD_LOG_NAME "modloader.log"
#include "common.h"

#define LOADER_VERSION "1.1.0"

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

/* ------------------------------------------------------------------------------------
 * remembering the Mods menu
 *
 * The game does not keep the Mods menu's list between launches. Apply puts the list in the
 * config variable "mod_path", which is written to cam_user.cfg (in the save folder) when the
 * game closes. But at start-up the game takes mod_path from cam_mod.ini, looked for in the
 * save folder first and in the game's own defaults second, and nothing ever writes one to the
 * save folder. So every launch starts with the stock list.
 *
 * Before the game reads anything, the loader copies the list saved in cam_user.cfg into a
 * cam_mod.ini in the save folder. Mods whose file is gone are left out. When the saved list is
 * the stock one the file is removed again, so the game's own defaults apply. A cam_mod.ini that
 * the loader did not write is never touched.
 * ---------------------------------------------------------------------------------- */
#define REMEMBER_MARK "; written by the SS2R mod loader (winhttp.dll)"
#define STOCK_MOD_PATH "kpf:/mods/sshock2ee+kpf:/mods/400+kpf:/mods/shtup+kpf:/mods/scp+kpf:/mods/patch_ext"
#define STOCK_UBER_PATH "./res+kpf:/ubermod"

static int save_folder(WCHAR *path /* MAX_PATH + 128 */)
{
    static const GUID saved_games = {0x4C5C32FF, 0xBB9D, 0x43B0, {0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4}};
    HMODULE sh = LoadLibraryA("shell32.dll"), ole = LoadLibraryA("ole32.dll");
    typedef HRESULT (WINAPI *kfp_fn)(const GUID *, DWORD, HANDLE, PWSTR *);
    typedef void (WINAPI *free_fn)(void *);
    kfp_fn kfp = sh ? (kfp_fn)(void *)GetProcAddress(sh, "SHGetKnownFolderPath") : NULL;
    free_fn ctfree = ole ? (free_fn)(void *)GetProcAddress(ole, "CoTaskMemFree") : NULL;
    PWSTR dir = NULL;
    path[0] = 0;
    if (kfp && kfp(&saved_games, 0, NULL, &dir) == S_OK && dir && wcslen(dir) < MAX_PATH) wcscpy(path, dir);
    if (dir && ctfree) ctfree(dir);
    if (!path[0]) {
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", path, MAX_PATH);
        if (!n || n >= MAX_PATH) return 0;
        wcscat(path, L"\\Saved Games");
    }
    wcscat(path, L"\\Nightdive Studios\\System Shock 2 Remastered\\");
    return 1;
}

static int read_file(const WCHAR *path, char *buf, DWORD max)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    DWORD got = 0;
    BOOL ok = ReadFile(f, buf, max - 1, &got, NULL);
    CloseHandle(f);
    if (!ok) return -1;
    buf[got] = 0;
    return (int)got;
}

static void remember_mods(void)
{
    static char cfg[32768], old[8192], list[8192], out[9000];
    WCHAR dir[MAX_PATH + 128], user_cfg[MAX_PATH + 160], mod_ini[MAX_PATH + 160];
    if (!save_folder(dir)) { mlog("Mods menu memory: cannot find the save folder"); return; }
    wcscpy(user_cfg, dir); wcscat(user_cfg, L"cam_user.cfg");
    wcscpy(mod_ini, dir); wcscat(mod_ini, L"cam_mod.ini");

    int have_old = read_file(mod_ini, old, sizeof old) >= 0;
    if (have_old && !strstr(old, REMEMBER_MARK)) {
        mlog("Mods menu memory: your own cam_mod.ini is in the save folder - left alone");
        return;
    }
    if (read_file(user_cfg, cfg, sizeof cfg) < 0) return; /* first launch: nothing saved yet */

    /* the line "mod_path <list>" */
    const char *line = cfg, *val = NULL;
    while (line && *line) {
        while (*line == ' ' || *line == '\t') line++;
        if (!strncmp(line, "mod_path", 8) && (line[8] == ' ' || line[8] == '\t')) { val = line + 8; break; }
        line = strchr(line, '\n');
        if (line) line++;
    }
    if (!val) return;
    while (*val == ' ' || *val == '\t') val++;

    char exe_dir[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *slash = (n && n < MAX_PATH) ? strrchr(exe_dir, '\\') : NULL;
    if (!slash) return;
    slash[1] = 0;

    /* copy the entries, leaving out kpf:/mods/<name> whose mods\<name>.kpf is gone */
    size_t len = 0;
    const char *p = val;
    while (*p && *p != '\r' && *p != '\n') {
        const char *end = p;
        while (*end && *end != '+' && *end != '\r' && *end != '\n') end++;
        size_t el = (size_t)(end - p);
        int keep = el > 0;
        if (keep && el > 10 && el < 200 && !_strnicmp(p, "kpf:/mods/", 10)) {
            char file[MAX_PATH + 260];
            snprintf(file, sizeof file, "%smods\\%.*s.kpf", exe_dir, (int)(el - 10), p + 10);
            if (GetFileAttributesA(file) == INVALID_FILE_ATTRIBUTES) {
                mlog("Mods menu memory: %.*s is no longer in the mods folder - left out", (int)el, p);
                keep = 0;
            }
        }
        if (keep && len + el + 2 < sizeof list) {
            if (len) list[len++] = '+';
            memcpy(list + len, p, el);
            len += el;
        }
        p = (*end == '+') ? end + 1 : end;
    }
    list[len] = 0;

    if (!len || !_stricmp(list, STOCK_MOD_PATH)) {
        if (have_old && DeleteFileW(mod_ini)) mlog("Mods menu memory: only the game's own mods were applied - cam_mod.ini removed");
        return;
    }
    int on = snprintf(out, sizeof out,
                      REMEMBER_MARK "\r\n"
                      "; It repeats the list you last applied in the Mods menu, because the game does not\r\n"
                      "; remember it by itself. It is rewritten at every launch; deleting it is harmless.\r\n"
                      "uber_mod_path " STOCK_UBER_PATH "\r\n"
                      "mod_path %s\r\n", list);
    if (on <= 0 || on >= (int)sizeof out) return;
    if (have_old && !strcmp(old, out)) { mlog("Mods menu memory: list unchanged (%s)", list); return; }
    HANDLE f = CreateFileW(mod_ini, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { mlog("Mods menu memory: cannot write cam_mod.ini (error %lu)", GetLastError()); return; }
    DWORD wrote = 0;
    WriteFile(f, out, (DWORD)on, &wrote, NULL);
    CloseHandle(f);
    mlog("Mods menu memory: restored your applied list (%s)", list);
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
        remember_mods();
        load_mods();
    }
    return TRUE;
}
