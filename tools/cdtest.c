/* Offline test for custom_difficulty.dll (run under Wine or Windows):
 *   cdtest.exe <SystemShock2Remastered.exe> <custom_difficulty.dll> <new_game.rml> <options.rml> <multi_create_lobby.rml> <sim.rml> <out dir>
 * Maps the game exe as an image (no code runs) and checks that every address the mod uses
 * holds the expected bytes, tests the difficulty classification, and applies the menu
 * edits to the game's own menu files, writing the results to <out dir>. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*selftest_fn)(HMODULE, const char *);
typedef char *(*patch_fn)(const char *, const char *, size_t, size_t *);
typedef int (*classify_fn)(const float *);

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc(*n + 1);
    if (fread(b, 1, *n, f) != *n) { fclose(f); return NULL; }
    b[*n] = 0;
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    if (argc < 8) { printf("usage: cdtest <game exe> <dll> <new_game.rml> <options.rml> <multi_create_lobby.rml> <sim.rml> <out dir>\n"); return 2; }
    int fails = 0;
    HMODULE game = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!game) { printf("FAIL: cannot map game exe (%lu)\n", GetLastError()); return 1; }
    HMODULE dll = LoadLibraryA(argv[2]);
    if (!dll) { printf("FAIL: cannot load dll (%lu)\n", GetLastError()); return 1; }

    selftest_fn st = (selftest_fn)GetProcAddress(dll, "cd_selftest");
    patch_fn patch = (patch_fn)GetProcAddress(dll, "cd_test_patch");
    classify_fn classify = (classify_fn)GetProcAddress(dll, "cd_test_classify");
    if (!st || !patch || !classify) { printf("FAIL: test exports missing\n"); return 1; }

    int r = st(game, "cdtest.log");
    if (r == 7) printf("ok:   all byte checks pass and the menu file interface was found\n");
    else { printf("FAIL: cd_selftest returned %d (1=byte checks, 2=file interface, 4=quick save commands); see cdtest.log\n", r); fails++; }

    /* cost, hp, hp/END, psi, psi/PSI, loot, replicator, reconstruction -> tier + 10*exact */
    static const struct { float v[8]; int want; const char *what; } C[] = {
        {{0.85f, 45, 10, 10, 16, 0, 0.85f, 0}, 11, "Easy exactly"},
        {{1.00f, 30, 5, 5, 10, 0, 1.00f, 10}, 22, "Normal exactly"},
        {{1.40f, 24, 3, 3, 8, 30, 1.25f, 10}, 33, "Hard exactly"},
        {{1.80f, 7, 3, 1, 5, 75, 2.00f, 10}, 44, "Impossible exactly"},
        {{1.40f, 24, 3, 1, 5, 30, 1.25f, 0}, 51, "Multiplayer exactly -> counts as Easy (free reconstruction)"},
        {{1.00f, 30, 5, 5, 10, 0, 0.85f, 10}, 1, "Normal except replicator at Easy -> Easy (Custom)"},
        {{1.00f, 31, 5, 5, 10, 0, 1.00f, 10}, 1, "Normal but 1 more hit point -> Easy (Custom)"},
        {{1.00f, 29, 5, 5, 10, 0, 1.00f, 10}, 2, "Normal but 1 fewer hit point -> Normal (Custom)"},
        {{3.00f, 1, 1, 1, 1, 100, 3.00f, 10}, 4, "everything at its hardest -> Impossible (Custom)"},
        {{0.05f, 300, 30, 100, 50, 0, 0.00f, 0}, 0, "story mode -> Custom"},
        {{1.80f, 7, 3, 1, 5, 70, 2.00f, 10}, 3, "Impossible but loot 70% -> Hard (Custom)"},
        {{0.50f, 100, 20, 20, 30, 0, 0.50f, 0}, 0, "everything at its easiest -> Custom"},
        {{0.85f, 46, 10, 10, 16, 0, 0.85f, 0}, 0, "Easy but 1 more hit point -> Custom"},
        {{1.4000001f, 24, 3, 3, 8, 30, 1.2499999f, 10}, 33, "Hard with float noise"},
    };
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        int got = classify(C[i].v);
        if (got == C[i].want) printf("ok:   %-52s = %d\n", C[i].what, got);
        else { printf("FAIL: %s: got %d, want %d\n", C[i].what, got, C[i].want); fails++; }
    }

    typedef int (*autosave_fn)(int, int, int, int, int, int);
    autosave_fn as = (autosave_fn)GetProcAddress(dll, "cd_test_autosave");
    if (!as) { printf("FAIL: cd_test_autosave missing\n"); return 1; }
    /* ticks of normal games, ticks of Iron Man games, mode, what happened, ms since the last save, state */
    static const struct { int a[6]; int want; const char *what; } A[] = {
        {{0, 7, 0, 7, 60000, 7}, 0, "normal game, nothing ticked: no autosave"},
        {{1, 0, 0, 7, 60000, 7}, 1, "normal game, only fights ticked"},
        {{2, 0, 0, 5, 60000, 7}, 0, "normal game, objectives ticked, none changed"},
        {{0, 7, 1, 4, 60000, 7}, 4, "Iron Man uses its own ticks"},
        {{8, 0, 0, 4, 60000, 7}, 0, "normal game, spending ticked, only looted"},
        {{8, 0, 0, 8, 60000, 7}, 8, "normal game, spending ticked, spent something"},
        {{7, 0, 2, 7, 60000, 7}, 0, "Hardcore, nothing ticked"},
        {{7, 7, 1, 7, 29999, 7}, 0, "too soon after the last save"},
        {{7, 7, 0, 7, 60000, 5}, 0, "in a fight"},
        {{7, 7, 0, 7, 60000, 6}, 0, "dead"},
        {{7, 7, 0, 7, 60000, 3}, 0, "training map"},
    };
    for (size_t i = 0; i < sizeof A / sizeof A[0]; i++) {
        const int *a = A[i].a;
        int got = as(a[0], a[1], a[2], a[3], a[4], a[5]);
        if (got == A[i].want) printf("ok:   autosave: %s\n", A[i].what);
        else { printf("FAIL: autosave: %s: got %d, want %d\n", A[i].what, got, A[i].want); fails++; }
    }

    typedef int (*runcode_fn)(int, int, int);
    runcode_fn rc = (runcode_fn)GetProcAddress(dll, "cd_test_runcode");
    if (!rc) { printf("FAIL: cd_test_runcode missing\n"); return 1; }
    static const struct { int t, easier, death, want; const char *what; } R[] = {
        {5, 0, 0, 5, "Multiplayer"}, {5, 0, 1, 11, "Multiplayer values, stay dead: Easy (Custom)"},
        {4, 0, 1, 4, "Impossible, stay dead"}, {4, 0, 0, 0, "Impossible values, respawning: Custom"},
        {4, 1, 1, 13, "Impossible, one value easier: Hard (Custom)"}, {1, 1, 1, 0, "easier than Easy: Custom"},
    };
    for (size_t i = 0; i < sizeof R / sizeof R[0]; i++) {
        int got = rc(R[i].t, R[i].easier, R[i].death);
        if (got == R[i].want) printf("ok:   co-op name: %s\n", R[i].what);
        else { printf("FAIL: co-op name: %s: got %d, want %d\n", R[i].what, got, R[i].want); fails++; }
    }

    static const char *names[4] = {"new_game.rml", "options.rml", "multi_create_lobby.rml", "sim.rml"};
    for (int k = 0; k < 4; k++) {
        size_t n, on;
        char *src = slurp(argv[3 + k], &n);
        if (!src) { printf("FAIL: cannot read %s\n", argv[3 + k]); fails++; continue; }
        char *out = patch(names[k], src, n, &on);
        if (on == n && memcmp(out, src, n) == 0) { printf("FAIL: %s was not edited\n", names[k]); fails++; continue; }
        char path[600];
        snprintf(path, sizeof path, "%s\\%s", argv[7], names[k]);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(out, 1, on, f); fclose(f); }
        printf("ok:   %s edited (%u -> %u bytes)\n", names[k], (unsigned)n, (unsigned)on);
    }

    printf(fails ? "\nCDTEST FAILED (%d)\n" : "\nCDTEST PASSED\n", fails);
    return fails ? 1 : 0;
}
