/* Offline test for the loader and the co-op achievements DLL (run under Wine or Windows):
 *   selftest.exe <SystemShock2Remastered.exe> <winhttp.dll> <mp_achievements.dll>
 * Maps the game exe as an image (no code runs), runs the patcher on it, and checks the
 * resulting bytes. Also calls a winhttp export through the loader to check forwarding. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef int (*selftest_fn)(HMODULE, const char *);
typedef BOOL (WINAPI *check_fn)(void);

static uint8_t *find(uint8_t *b, size_t n, const uint8_t *p, const char *m, size_t pn)
{
    for (size_t i = 0; i + pn <= n; i++) {
        size_t k = 0;
        while (k < pn && (m[k] == '?' || b[i + k] == p[k])) k++;
        if (k == pn) return b + i;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc < 4) { printf("usage: selftest <game exe> <winhttp.dll> <mp_achievements.dll>\n"); return 2; }
    int fails = 0;

    HMODULE game = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!game) { printf("FAIL: cannot map game exe (%lu)\n", GetLastError()); return 1; }
    HMODULE proxy = LoadLibraryA(argv[2]);
    if (!proxy) { printf("FAIL: cannot load proxy (%lu)\n", GetLastError()); return 1; }
    HMODULE mod = LoadLibraryA(argv[3]);
    if (!mod) { printf("FAIL: cannot load mp_achievements.dll (%lu)\n", GetLastError()); return 1; }

    /* 1. forwarding */
    check_fn chk = (check_fn)GetProcAddress(proxy, "WinHttpCheckPlatform");
    if (!chk) { printf("FAIL: WinHttpCheckPlatform not exported\n"); fails++; }
    else printf("ok:   WinHttpCheckPlatform via proxy returned %d (forwarded to real winhttp)\n", chk());

    /* locate the sites ourselves, before patching */
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((uint8_t *)game + ((IMAGE_DOS_HEADER *)game)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    uint8_t *text = (uint8_t *)game + s[0].VirtualAddress;
    size_t tn = s[0].Misc.VirtualSize;
    static const uint8_t gate_p[] = {0x49,0x8B,0x06,0x49,0x8B,0xCE,0xFF,0x50,0x20,0x85,0xC0,0x74,0,0x40,0x32,0xF6};
    static const char gate_m[] = "xxxxxxxxxxxx?xxx";
    static const uint8_t ent_p[] = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,
        0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xEC,0x20,0x4C,0x8B,0xF9,0x80,0x3D,0,0,0,0,0x00};
    uint8_t *gate = find(text, tn, gate_p, gate_m, sizeof gate_p);
    uint8_t *entry = find(text, tn, ent_p, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx????x", sizeof ent_p);
    uint8_t entry_orig[15];
    if (entry) memcpy(entry_orig, entry, 15);
    printf("info: gate at image+0x%llx, entry at image+0x%llx\n",
           (unsigned long long)(gate - (uint8_t *)game), (unsigned long long)(entry - (uint8_t *)game));

    /* 2. patcher */
    selftest_fn st = (selftest_fn)GetProcAddress(mod, "mpach_selftest");
    if (!st) { printf("FAIL: mpach_selftest not exported\n"); return 1; }
    int r = st(game, "selftest_mpach.log");
    printf("info: mpach_selftest returned %d (1=gate, 2=hook, 4=session lock, 8=mod list getter)\n", r);
    if (r & 8) printf("ok:   the game's mod list getter was found\n");
    else { printf("FAIL: mod list getter not found\n"); fails++; }

    if (entry && entry[38] == 0xEB && entry[39] == 0x04) printf("ok:   session-lock byte is now EB (jmp)\n");
    else { printf("FAIL: session lock not patched\n"); fails++; }

    if (gate && gate[11] == 0xEB) printf("ok:   gate byte is now EB (jmp)\n");
    else { printf("FAIL: gate not patched\n"); fails++; }

    if (entry && entry[0] == 0xFF && entry[1] == 0x25 && entry[14] == 0x90) {
        uint64_t hook; memcpy(&hook, entry + 6, 8);
        printf("ok:   entry now jumps to %p (inside the mod DLL: %s)\n", (void *)hook,
               (hook >= (uint64_t)mod && hook < (uint64_t)mod + 0x100000) ? "yes" : "NO");
        if (!(hook >= (uint64_t)mod && hook < (uint64_t)mod + 0x100000)) fails++;
        /* find the trampoline by scanning the hook function for the stored pointer is overkill;
         * instead check the original bytes were preserved somewhere executable: look through
         * committed RWX pages for entry_orig followed by jmp [rip] -> entry+15. */
        MEMORY_BASIC_INFORMATION mbi; uint8_t *a = 0; int found = 0;
        while (VirtualQuery(a, &mbi, sizeof mbi)) {
            if (mbi.State == MEM_COMMIT && mbi.Protect == PAGE_EXECUTE_READWRITE && mbi.RegionSize <= 0x10000) {
                uint8_t *t = mbi.BaseAddress;
                if (memcmp(t, entry_orig, 15) == 0 && t[15] == 0xFF && t[16] == 0x25) {
                    uint64_t back; memcpy(&back, t + 21, 8);
                    if (back == (uint64_t)(entry + 15)) found = 1;
                }
            }
            a = (uint8_t *)mbi.BaseAddress + mbi.RegionSize;
        }
        if (found) printf("ok:   trampoline holds the 15 original bytes and jumps back to entry+15\n");
        else { printf("FAIL: trampoline not found/incorrect\n"); fails++; }
    } else { printf("FAIL: entry hook not installed\n"); fails++; }

    printf(fails ? "\nSELFTEST FAILED (%d)\n" : "\nSELFTEST PASSED\n", fails);
    return fails ? 1 : 0;
}
