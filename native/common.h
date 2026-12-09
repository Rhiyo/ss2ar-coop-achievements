/* Shared helpers for the native mods: logging, pattern scanning, code patching.
 * Define MOD_LOG_NAME (file name, created next to the game exe) before including. */
#ifndef SS2R_COMMON_H
#define SS2R_COMMON_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* ------------------------------------------------------------------------------------
 * logging (mpach.log next to the exe)
 * ---------------------------------------------------------------------------------- */
static CRITICAL_SECTION g_log_cs;
static char g_log_path[MAX_PATH + 64];

__attribute__((unused, format(printf, 1, 2))) static void mlog(const char *fmt, ...)
{
    if (!g_log_path[0]) return;
    char line[1024];
    SYSTEMTIME t;
    GetLocalTime(&t);
    /* The process id tells two copies of the game apart when they share a log. */
    int n = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d [%lu] ", t.wHour, t.wMinute, t.wSecond,
                     t.wMilliseconds, (unsigned long)GetCurrentProcessId());
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(line + n, sizeof line - n - 2, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof line - 3) n = sizeof line - 3;
    line[n++] = '\r';
    line[n++] = '\n';

    EnterCriticalSection(&g_log_cs);
    HANDLE h = CreateFileA(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(h, line, (DWORD)n, &w, NULL);
        CloseHandle(h);
    }
    LeaveCriticalSection(&g_log_cs);
}

__attribute__((unused)) static void init_log_path(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    char *slash = strrchr(exe, '\\');
    if (!slash) return;
    slash[1] = 0;
    snprintf(g_log_path, sizeof g_log_path, "%s" MOD_LOG_NAME, exe);
}

/* ------------------------------------------------------------------------------------
 * pattern scanning
 * ---------------------------------------------------------------------------------- */
typedef struct { uint8_t *base; size_t size; } span_t;

__attribute__((unused)) static span_t text_section(HMODULE mod)
{
    span_t s = {0, 0};
    uint8_t *b = (uint8_t *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)b;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return s;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + dos->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (memcmp(sec[i].Name, ".text", 5) == 0) {
            s.base = b + sec[i].VirtualAddress;
            s.size = sec[i].Misc.VirtualSize;
            return s;
        }
    }
    return s;
}

/* "48 8B ?? 05" -> bytes + mask. Returns length. */
__attribute__((unused)) static int parse_pattern(const char *p, uint8_t *bytes, uint8_t *mask, int max)
{
    int n = 0;
    while (*p && n < max) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (p[0] == '?') {
            bytes[n] = 0; mask[n] = 0; n++;
            p += (p[1] == '?') ? 2 : 1;
        } else {
            unsigned v;
            if (sscanf(p, "%2x", &v) != 1) return -1;
            bytes[n] = (uint8_t)v; mask[n] = 1; n++;
            p += 2;
        }
    }
    return n;
}

/* Finds a pattern that must occur exactly once. Returns NULL (and logs) otherwise. */
__attribute__((unused)) static uint8_t *find_unique(span_t s, const char *name, const char *pat)
{
    uint8_t bytes[128], mask[128];
    int n = parse_pattern(pat, bytes, mask, 128);
    if (n <= 0 || !s.base) return NULL;
    uint8_t *hit = NULL;
    int count = 0;
    for (size_t i = 0; i + n <= s.size; i++) {
        uint8_t *q = s.base + i;
        if (q[0] != bytes[0]) continue;
        int ok = 1;
        for (int k = 1; k < n; k++)
            if (mask[k] && q[k] != bytes[k]) { ok = 0; break; }
        if (ok) { if (!hit) hit = q; count++; }
    }
    if (count != 1) {
        mlog("pattern '%s': %d matches (need exactly 1) - not patching", name, count);
        return NULL;
    }
    return hit;
}

__attribute__((unused)) static uint8_t *find_first(span_t s, const char *pat)
{
    uint8_t bytes[128], mask[128];
    int n = parse_pattern(pat, bytes, mask, 128);
    if (n <= 0 || !s.base) return NULL;
    for (size_t i = 0; i + n <= s.size; i++) {
        uint8_t *q = s.base + i;
        int ok = 1;
        for (int k = 0; k < n; k++)
            if (mask[k] && q[k] != bytes[k]) { ok = 0; break; }
        if (ok) return q;
    }
    return NULL;
}

__attribute__((unused)) static int write_code(void *dst, const void *src, size_t n)
{
    DWORD old;
    if (!VirtualProtect(dst, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(dst, src, n);
    VirtualProtect(dst, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dst, n);
    return 1;
}


/* True when the process is the Remaster. Mods do nothing in any other process. */
__attribute__((unused)) static int host_is_ss2r(void)
{
    char exe[MAX_PATH];
    if (!GetModuleFileNameA(NULL, exe, MAX_PATH)) return 0;
    const char *base = strrchr(exe, '\\');
    base = base ? base + 1 : exe;
    return lstrcmpiA(base, "SystemShock2Remastered.exe") == 0;
}

/* True when the script mod `name` (mods\<name>.kpf) is switched on in the game's Mods menu. The
 * game loads the mods listed in the player's cam_mod.ini (the Mods menu's Apply writes it), as
 *     mod_path kpf:/mods/sshock2ee+kpf:/mods/400+...
 * (cam_user.cfg also has a mod_path line, but the game ignores it at startup and overwrites it.)
 * in Saved Games\Nightdive Studios\System Shock 2 Remastered. A native mod checks this when the
 * game starts and does nothing at all when its mod is off. Missing or unreadable file: off. */
__attribute__((unused)) static int mod_enabled(const char *name)
{
    static const GUID saved_games = {0x4C5C32FF, 0xBB9D, 0x43B0, {0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4}};
    WCHAR path[MAX_PATH + 128] = L"";
    HMODULE sh = LoadLibraryA("shell32.dll"), ole = LoadLibraryA("ole32.dll");
    typedef HRESULT (WINAPI *kfp_fn)(const GUID *, DWORD, HANDLE, PWSTR *);
    typedef void (WINAPI *free_fn)(void *);
    kfp_fn kfp = sh ? (kfp_fn)(void *)GetProcAddress(sh, "SHGetKnownFolderPath") : NULL;
    free_fn ctfree = ole ? (free_fn)(void *)GetProcAddress(ole, "CoTaskMemFree") : NULL;
    PWSTR dir = NULL;
    if (kfp && kfp(&saved_games, 0, NULL, &dir) == S_OK && dir && wcslen(dir) < MAX_PATH)
        wcscpy(path, dir);
    if (dir && ctfree) ctfree(dir);
    if (!path[0]) {
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", path, MAX_PATH);
        if (!n || n >= MAX_PATH) { mlog("Mods menu: cannot find the Saved Games folder - %s is off", name); return 0; }
        wcscat(path, L"\\Saved Games");
    }
    wcscat(path, L"\\Nightdive Studios\\System Shock 2 Remastered\\cam_mod.ini");

    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { mlog("Mods menu: no cam_mod.ini yet - %s is off", name); return 0; }
    static char buf[16384];
    DWORD got = 0;
    BOOL ok = ReadFile(f, buf, sizeof buf - 1, &got, NULL);
    CloseHandle(f);
    if (!ok) { mlog("Mods menu: cam_mod.ini unreadable - %s is off", name); return 0; }
    buf[got] = 0;

    /* find the line "mod_path <list>" */
    const char *line = buf, *list = NULL;
    while (line && *line) {
        while (*line == ' ' || *line == '\t') line++;
        if (!strncmp(line, "mod_path", 8) && (line[8] == ' ' || line[8] == '\t')) { list = line + 8; break; }
        line = strchr(line, '\n');
        if (line) line++;
    }
    if (!list) { mlog("Mods menu: no mod list in cam_mod.ini - %s is off", name); return 0; }
    while (*list == ' ' || *list == '\t' || *list == '"') list++;

    /* entries are separated by '+'; compare each one's last path part with the name */
    int on = 0;
    size_t nlen = strlen(name);
    const char *p = list;
    while (*p && *p != '\r' && *p != '\n' && *p != '"') {
        const char *end = p;
        while (*end && *end != '+' && *end != '\r' && *end != '\n' && *end != '"') end++;
        const char *last = p;
        for (const char *q = p; q < end; q++) if (*q == '/' || *q == '\\' || *q == ':') last = q + 1;
        size_t len = (size_t)(end - last);
        if (len >= 4 && !_strnicmp(end - 4, ".kpf", 4)) len -= 4;
        while (len && (last[len - 1] == ' ' || last[len - 1] == '\t')) len--;
        if (len == nlen && !_strnicmp(last, name, nlen)) on = 1;
        p = (*end == '+') ? end + 1 : end;
    }
    mlog("Mods menu: %s is %s", name, on ? "ON" : "off - doing nothing");
    return on;
}

/* Hooks a function whose first `stolen` bytes are position-independent whole instructions
 * (stolen >= 14). Returns a trampoline that runs the original, or NULL. */
__attribute__((unused)) static void *hook_entry(uint8_t *entry, void *hook, int stolen)
{
    if (stolen < 14 || stolen > 32) return NULL;
    uint8_t *tramp = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return NULL;
    memcpy(tramp, entry, stolen);
    uint8_t *j = tramp + stolen;
    j[0] = 0xFF; j[1] = 0x25; memset(j + 2, 0, 4);
    uint64_t back = (uint64_t)(entry + stolen);
    memcpy(j + 6, &back, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);

    uint8_t patch[32];
    memset(patch, 0x90, sizeof patch);
    patch[0] = 0xFF; patch[1] = 0x25; memset(patch + 2, 0, 4);
    uint64_t to = (uint64_t)hook;
    memcpy(patch + 6, &to, 8);
    if (!write_code(entry, patch, stolen)) return NULL;
    return tramp;
}
#endif
