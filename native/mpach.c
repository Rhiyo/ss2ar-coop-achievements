/*
 * SS2R Co-op Achievements - native part (winhttp.dll proxy)
 *
 * System Shock 2: 25th Anniversary Remaster refuses every achievement unlock while a
 * network game is running. All unlocks (scripts, the allobjs script module and the
 * engine itself) go through one helper in SystemShock2Remastered.exe that asks the
 * net manager IsNetworkGame() and bails out if it says yes:
 *
 *     49 8B 06        mov  rax, [r14]
 *     49 8B CE        mov  rcx, r14
 *     FF 50 20        call [rax+20h]        ; INetManager::IsNetworkGame
 *     85 C0           test eax, eax
 *     74 xx           je   do_unlock        ; only unlocks when NOT networked
 *     40 32 F6        xor  sil, sil         ; -> return false
 *
 * There is a second lock in front of that one: when a game session starts, the engine
 * stores IsNetworkGame() in a byte flag, and the helper returns false straight away
 * while the flag is set:
 *
 *     80 3D xx xx xx xx 00   cmp  byte [session_is_networked], 0
 *     74 04                  je   continue
 *     32 C0                  xor  al, al           ; -> return false
 *
 * This DLL is loaded by the game as winhttp.dll, forwards every winhttp export to the
 * real system DLL, and at load time:
 *   1. turns both `je` into `jmp`, so the helper unlocks in multiplayer too;
 *   2. hooks the helper's entry to log every unlock attempt (id, result, caller) to
 *      mpach.log next to the exe.
 * Both sites are found by byte pattern, not fixed addresses, so small game updates
 * that move code around keep working. If a pattern is missing nothing is patched.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define MPACH_VERSION "0.0.2"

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

/* ------------------------------------------------------------------------------------
 * logging (mpach.log next to the exe)
 * ---------------------------------------------------------------------------------- */
static CRITICAL_SECTION g_log_cs;
static char g_log_path[MAX_PATH + 16];

static void mlog(const char *fmt, ...)
{
    if (!g_log_path[0]) return;
    char line[1024];
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond,
                     t.wMilliseconds);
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

static void init_log_path(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    char *slash = strrchr(exe, '\\');
    if (!slash) return;
    slash[1] = 0;
    snprintf(g_log_path, sizeof g_log_path, "%smpach.log", exe);
}

/* ------------------------------------------------------------------------------------
 * pattern scanning
 * ---------------------------------------------------------------------------------- */
typedef struct { uint8_t *base; size_t size; } span_t;

static span_t text_section(HMODULE mod)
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
static int parse_pattern(const char *p, uint8_t *bytes, uint8_t *mask, int max)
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
static uint8_t *find_unique(span_t s, const char *name, const char *pat)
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

static uint8_t *find_first(span_t s, const char *pat)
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

static int write_code(void *dst, const void *src, size_t n)
{
    DWORD old;
    if (!VirtualProtect(dst, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(dst, src, n);
    VirtualProtect(dst, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dst, n);
    return 1;
}

/* ------------------------------------------------------------------------------------
 * the patches
 * ---------------------------------------------------------------------------------- */

/* The IsNetworkGame() check inside the unlock helper (see header comment). */
#define PAT_GATE "49 8B 06 49 8B CE FF 50 20 85 C0 74 ?? 40 32 F6"
#define GATE_JE_OFFSET 11

/* Entry of the unlock helper: bool UnlockAchievement(const char *id).
 * The first 15 bytes are three register saves with no RIP-relative operands, so they can
 * be moved to a trampoline as-is. The rest of the pattern only makes the match unique. */
#define PAT_ENTRY "48 89 5C 24 08 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 " \
                  "48 83 EC 20 4C 8B F9 80 3D ?? ?? ?? ?? 00 74 04 32 C0 EB"
#define ENTRY_STOLEN 15
/* Offsets inside the entry pattern of the session-flag check (second lock). */
#define ENTRY_FLAG_DISP 33 /* rip-relative disp32 of the flag; next instruction at +38 */
#define ENTRY_FLAG_JE 38

/* Steam layer: `cmp byte [mods_loaded], 0` in kexSocialAchievementsSteam. Only read, for
 * the log; never patched. Several functions contain it, all pointing at the same flag. */
#define PAT_MODFLAG "80 3D ?? ?? ?? ?? 00 48 89 74 24 78 0F 85"

typedef unsigned char (*unlock_fn)(const char *id);
static unlock_fn g_orig_unlock;

static uint8_t *g_session_flag; /* engine: "this session is a network game" */
static uint8_t *g_mods_flag;    /* Steam layer: "extra packages were loaded" */

static void module_of(void *addr, char *out, size_t outn, uintptr_t *off)
{
    char name[MAX_PATH];
    HMODULE m = NULL;
    *off = 0;
    snprintf(out, outn, "?");
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)addr, &m) || !m)
        return;
    if (!GetModuleFileNameA(m, name, MAX_PATH)) return;
    *off = (uintptr_t)addr - (uintptr_t)m;
    char *s = strrchr(name, '\\');
    snprintf(out, outn, "%s", s ? s + 1 : name);
}

/* The game may ask for the same achievement many times; log each (id, result) once. */
#define SEEN_MAX 256
static uint32_t g_seen[SEEN_MAX];
static LONG g_seen_n;

static int first_time(const char *id, int ok)
{
    uint32_t h = 2166136261u ^ (uint32_t)ok;
    for (const char *p = id; p && *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    if (!h) h = 1;
    LONG n = g_seen_n;
    if (n > SEEN_MAX) n = SEEN_MAX;
    for (LONG i = 0; i < n; i++)
        if (g_seen[i] == h) return 0;
    LONG slot = InterlockedIncrement(&g_seen_n) - 1;
    if (slot < SEEN_MAX) g_seen[slot] = h;
    return 1;
}

static unsigned char hook_unlock(const char *id)
{
    void *ret = __builtin_return_address(0);
    unsigned char ok = g_orig_unlock(id);
    if (!first_time(id, ok)) return ok;
    uintptr_t off;
    char mod[MAX_PATH];
    module_of(ret, mod, sizeof mod, &off);
    mlog("unlock %-32.64s -> %s   (called from %s+0x%llx)", id ? id : "(null)",
         ok ? "accepted" : "REFUSED", mod, (unsigned long long)off);
    if (!ok)
        mlog("   refused: network-session flag=%d, mods-loaded flag=%d "
             "(mods-loaded=1 means the game disabled achievements because of a loaded package)",
             g_session_flag ? *g_session_flag : -1, g_mods_flag ? *g_mods_flag : -1);
    return ok;
}

static int install_entry_hook(uint8_t *entry)
{
    uint8_t *tramp = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return 0;
    /* trampoline: stolen bytes, then jmp [rip+0] -> entry+15 */
    memcpy(tramp, entry, ENTRY_STOLEN);
    uint8_t *j = tramp + ENTRY_STOLEN;
    j[0] = 0xFF; j[1] = 0x25; memset(j + 2, 0, 4);
    uint64_t back = (uint64_t)(entry + ENTRY_STOLEN);
    memcpy(j + 6, &back, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);
    g_orig_unlock = (unlock_fn)tramp;

    /* entry: jmp [rip+0] -> hook_unlock, padded with one nop */
    uint8_t patch[ENTRY_STOLEN];
    patch[0] = 0xFF; patch[1] = 0x25; memset(patch + 2, 0, 4);
    uint64_t to = (uint64_t)(void *)hook_unlock;
    memcpy(patch + 6, &to, 8);
    patch[14] = 0x90;
    return write_code(entry, patch, sizeof patch);
}

static void apply_patches(void)
{
    HMODULE exe = GetModuleHandleA(NULL);
    char exe_name[MAX_PATH] = "?";
    GetModuleFileNameA(exe, exe_name, MAX_PATH);
    mlog("mpach %s loaded into %s", MPACH_VERSION, exe_name);

    span_t text = text_section(exe);
    if (!text.base) { mlog("no .text section found - not patching"); return; }

    uint8_t *gate = find_unique(text, "multiplayer gate", PAT_GATE);
    uint8_t *entry = find_unique(text, "unlock helper entry", PAT_ENTRY);
    if (!gate) return; /* wrong exe or game update changed the code: leave it alone */

    uint8_t jmp = 0xEB;
    if (gate[GATE_JE_OFFSET] == 0x74 && write_code(gate + GATE_JE_OFFSET, &jmp, 1))
        mlog("multiplayer gate patched at exe+0x%llx (je -> jmp): achievements allowed in co-op",
             (unsigned long long)(gate + GATE_JE_OFFSET - (uint8_t *)exe));
    else if (gate[GATE_JE_OFFSET] == 0xEB)
        mlog("multiplayer gate already patched");
    else
        mlog("multiplayer gate: unexpected byte %02x - not patching", gate[GATE_JE_OFFSET]);

    /* Second lock: the session flag check at the top of the helper. Without the entry
     * pattern we cannot remove it, and unlocks would still be refused in co-op. */
    if (entry) {
        int32_t disp;
        memcpy(&disp, entry + ENTRY_FLAG_DISP, 4);
        g_session_flag = entry + ENTRY_FLAG_JE + disp;
        if (entry[ENTRY_FLAG_JE] == 0x74 && write_code(entry + ENTRY_FLAG_JE, &jmp, 1))
            mlog("session lock patched at exe+0x%llx (je -> jmp)",
                 (unsigned long long)(entry + ENTRY_FLAG_JE - (uint8_t *)exe));
        else
            mlog("session lock: unexpected byte %02x - NOT patched, co-op unlocks will be refused",
                 entry[ENTRY_FLAG_JE]);
    } else {
        mlog("session lock NOT patched (pattern missing): co-op unlocks will still be refused");
    }

    uint8_t *mf = find_first(text, PAT_MODFLAG);
    if (mf) {
        int32_t disp;
        memcpy(&disp, mf + 2, 4);
        g_mods_flag = mf + 7 + disp;
    }

    if (entry && install_entry_hook(entry))
        mlog("unlock logger hooked at exe+0x%llx", (unsigned long long)(entry - (uint8_t *)exe));
    else
        mlog("unlock logger not installed (achievements still work, just not logged)");
}

/* For tests: run the patcher against an image other than the main exe. */
__declspec(dllexport) int mpach_selftest(HMODULE image, const char *log_path)
{
    if (log_path) snprintf(g_log_path, sizeof g_log_path, "%s", log_path);
    span_t text = text_section(image);
    uint8_t *gate = find_unique(text, "multiplayer gate", PAT_GATE);
    uint8_t *entry = find_unique(text, "unlock helper entry", PAT_ENTRY);
    int r = 0;
    if (gate && gate[GATE_JE_OFFSET] == 0x74) {
        uint8_t jmp = 0xEB;
        if (write_code(gate + GATE_JE_OFFSET, &jmp, 1) && gate[GATE_JE_OFFSET] == 0xEB) r |= 1;
    }
    if (entry && entry[ENTRY_FLAG_JE] == 0x74) {
        uint8_t jmp = 0xEB;
        if (write_code(entry + ENTRY_FLAG_JE, &jmp, 1) && entry[ENTRY_FLAG_JE] == 0xEB) r |= 4;
    }
    if (entry && install_entry_hook(entry) && entry[0] == 0xFF && entry[1] == 0x25) r |= 2;
    mlog("selftest: gate=%p entry=%p result=%d", (void *)gate, (void *)entry, r);
    return r;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_log_cs);
        init_log_path();
        load_real_winhttp();
        if (!g_real) mlog("WARNING: could not load the system winhttp.dll");
        /* Only touch the Remaster's exe. */
        char exe[MAX_PATH];
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        const char *base = strrchr(exe, '\\');
        base = base ? base + 1 : exe;
        if (lstrcmpiA(base, "SystemShock2Remastered.exe") == 0)
            apply_patches();
    }
    return TRUE;
}
