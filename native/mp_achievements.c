/*
 * SS2R Co-op Achievements - native part (mods\\mp_achievements.dll)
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
 * This DLL is loaded by the mod loader (winhttp.dll, see loader.c) from the game's mods
 * folder. At load time it hooks the helper's entry. On every unlock attempt the hook
 *   1. asks the game whether mp_achievements is in its live mod list (see common.h) and
 *      turns both `je` into `jmp` while it is, or back into `je` while it is not;
 *   2. while the mod is on, logs the attempt (id, result, caller) to mpach.log next to
 *      the exe.
 * Both sites are found by byte pattern, not fixed addresses, so small game updates
 * that move code around keep working. If a pattern is missing nothing is patched.
 */
#define MOD_LOG_NAME "mpach.log"
#include "common.h"

#define MPACH_VERSION "0.0.5-dev3"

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

static void sync_locks(void);
static int g_open = -1; /* 1: both locks are `jmp` (co-op unlocks allowed), 0: stock, -1: not set yet */

static unsigned char hook_unlock(const char *id)
{
    void *ret = __builtin_return_address(0);
    sync_locks();
    unsigned char ok = g_orig_unlock(id);
    if (!g_open || !first_time(id, ok)) return ok;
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

static uint8_t *g_gate_je;  /* the two `je` that keep achievements out of network games */
static uint8_t *g_flag_je;

/* Opens the two locks while the mod is in the game's mod list and puts the stock bytes back
 * when it is not. Called at the start of every unlock attempt. */
static void sync_locks(void)
{
    int want = mod_live("mp_achievements");
    if (want == g_open) return;
    uint8_t op = want ? 0xEB : 0x74;
    int ok = 1;
    if (g_gate_je) ok &= write_code(g_gate_je, &op, 1);
    if (g_flag_je) ok &= write_code(g_flag_je, &op, 1);
    g_open = want;
    if (!ok) mlog("WARNING: could not change the achievement locks");
    else if (want && g_gate_je && g_flag_je) mlog("achievements allowed in co-op (both locks opened)");
    else if (want) mlog("only one of the two locks could be opened - co-op unlocks will still be refused");
    else mlog("achievement locks are the game's own again");
}

static void setup(void)
{
    HMODULE exe = GetModuleHandleA(NULL);
    char exe_name[MAX_PATH] = "?";
    GetModuleFileNameA(exe, exe_name, MAX_PATH);
    mlog("mpach %s loaded into %s", MPACH_VERSION, exe_name);

    span_t text = text_section(exe);
    if (!text.base) { mlog("no .text section found - nothing changed"); return; }

    uint8_t *gate = find_unique(text, "multiplayer gate", PAT_GATE);
    uint8_t *entry = find_unique(text, "unlock helper entry", PAT_ENTRY);
    /* wrong exe or a game update changed the code: leave it alone */
    if (!gate || !entry) { mlog("this game version is not known - nothing changed"); return; }
    if (gate[GATE_JE_OFFSET] != 0x74 || entry[ENTRY_FLAG_JE] != 0x74) {
        mlog("unexpected bytes at the locks (%02x, %02x) - nothing changed",
             gate[GATE_JE_OFFSET], entry[ENTRY_FLAG_JE]);
        return;
    }
    if (!mod_live_init()) return;

    int32_t disp;
    memcpy(&disp, entry + ENTRY_FLAG_DISP, 4);
    g_session_flag = entry + ENTRY_FLAG_JE + disp;

    uint8_t *mf = find_first(text, PAT_MODFLAG);
    if (mf) {
        memcpy(&disp, mf + 2, 4);
        g_mods_flag = mf + 7 + disp;
    }

    /* The hook is what opens and closes the locks, so without it the mod cannot work. */
    if (!install_entry_hook(entry)) { mlog("could not hook the unlock helper - nothing changed"); return; }
    g_gate_je = gate + GATE_JE_OFFSET;
    g_flag_je = entry + ENTRY_FLAG_JE;
    mlog("ready (locks at exe+0x%llx and exe+0x%llx): achievements unlock in co-op while "
         "Co-op Achievements is in the Mods menu's installed list",
         (unsigned long long)(g_gate_je - (uint8_t *)exe), (unsigned long long)(g_flag_je - (uint8_t *)exe));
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
    if (find_unique(text, "config getter", PAT_CONFIG_GET)) r |= 8;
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
        /* The locks are only opened while "Co-op Achievements" is in the Mods menu's list. */
        if (host_is_ss2r()) setup();
    }
    return TRUE;
}
