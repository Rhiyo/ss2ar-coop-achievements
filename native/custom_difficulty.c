/*
 * SS2R Custom Difficulty - native mod (mods\custom_difficulty.dll, loaded by the mod loader)
 *
 * What the game does
 * ------------------
 * The difficulty of System Shock 2 is seven numbers per difficulty level, stored in one
 * table of the gamesys ("Difficulty Params", sDiffParams): seven arrays of six entries,
 * indexed by the campaign quest variable "Difficulty" (1 Easy, 2 Normal, 3 Hard,
 * 4 Impossible, 5 Multiplayer). Every piece of code that uses one of the numbers first
 * reads "Difficulty" and then indexes the table.
 *
 * What this mod does
 * ------------------
 * 1. Table. The ten places in the exe that read the table are pointed at a copy owned by
 *    this DLL (the "shadow" table). The game's quest-variable Get is hooked, so each time
 *    the game reads "Difficulty" the shadow table is refreshed first: with the custom
 *    values stored in the save, or with the game's own table when the save has none.
 * 2. Save data. Custom values live in campaign quest variables (CDiff*), so each save
 *    carries its own settings. They are written when a new game starts and when the
 *    sliders are moved in a running game.
 * 3. Menu. The game's menus are RmlUi documents bound to a data model with a fixed set of
 *    variables. The model's BindFunc is hooked to add our variables (cd_*) right after
 *    the game adds "difficulty", and the menu file loader is hooked to add a Custom
 *    Difficulty dialog and to link it from the New Game and Options menus.
 * 4. Classification. Custom settings count as the hardest standard difficulty whose
 *    every value they meet or exceed; the "Difficulty" quest variable is set to that, so
 *    everything else in the game that depends on difficulty (object placement, the
 *    Impossible achievement, its "difficulty was changed" flag) keeps working unchanged.
 *
 * 5. Iron Man and Hardcore. Every save the game makes goes through one function, which is
 *    hooked: in an Iron Man game only the autosave slot is let through. The game itself only
 *    autosaves when the player travels to another map, so the mod adds more, all of them only
 *    while the player is out of danger (the script part reports that): once a fight is over,
 *    when an objective changes, and when the player picked up, used or spent something. There
 *    is no timer: with none of those, nothing happened that a save would keep. And one when
 *    the player ends the game from the pause menu. Hardcore is Iron Man plus: the save is
 *    deleted when the player dies for good. The choice is the campaign variable CDiffIron
 *    (0 off, 1 Iron Man, 2 Hardcore), written when the game starts and never changed after.
 *
 * Co-op: the host can choose settings in the lobby. They are written to the same quest
 * variables when the game starts; the engine sends quest variable changes to every player,
 * so each machine's copy of this mod finds them and uses them. "Difficulty" stays 5.
 *
 * The addresses are in cd_builds.h, one table for each game build the mod knows (Steam and
 * Epic Games, March 2026). At start-up the table whose expected bytes all match the running
 * exe is chosen. If none matches the mod does nothing.
 */
#define MOD_LOG_NAME "custom_difficulty.log"
#include "common.h"

#define CD_VERSION "0.0.5-dev6"

static uint8_t *g_exe;
#define RVA(x) (g_exe + (uint32_t)(x))

/* ------------------------------------------------------------------------------------
 * addresses (RVAs) and the bytes expected there
 * ---------------------------------------------------------------------------------- */
#include "cd_builds.h"

static const build_t *g_b = &BUILDS[0]; /* the build of the running exe, once verified */

#define RVA_BINDFUNC        (g_b->bindfunc)
#define RVA_VARIANT_CLEAR   (g_b->variant_clear)
#define RVA_VARIANT_FLOAT   (g_b->variant_float)
#define RVA_GET_DIFFICULTY  (g_b->get_difficulty)
#define RVA_SET_DIFFICULTY  (g_b->set_difficulty)
#define RVA_UI_MANAGER      (g_b->ui_manager)
#define RVA_GET_MODEL       (g_b->get_model)
#define RVA_DIRTY_ALL       (g_b->dirty_all)
#define RVA_OPERATOR_NEW    (g_b->operator_new)
#define RVA_APP_AGGREGATE   (g_b->app_aggregate)
#define RVA_IID_QUESTDATA   (g_b->iid_questdata)
#define RVA_PENDING_DIFF    (g_b->pending_diff)
#define RVA_DIFF_TABLE      (g_b->diff_table)
#define RVA_FILEIF_OPEN     (g_b->fileif_open)
#define RVA_NETWORKING_SRV  (g_b->networking_srv)
#define RVA_MP_SESSION      (g_b->mp_session)
#define RVA_USER_PREFIX     (g_b->user_prefix)
#define RVA_DO_LOAD         (g_b->do_load)
#define RVA_DO_SAVE         (g_b->do_save)
#define RVA_MENU_SAVE       (g_b->menu_save)
#define RVA_SAVE_DESC       (g_b->save_desc)
#define RVA_LOAD_GAME       (g_b->load_game)
#define RVA_ENDGAME_SITE    (g_b->endgame_site)
#define RVA_AUTOSAVE_FLAG   (g_b->autosave_flag)
#define RVA_GAME_MODE       (g_b->game_mode)
#define NETSRV_AM_HOST      (0xb8 / 8) /* the Networking service's vtable slot: BOOL AmHost() */

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int check_bytes(const uint8_t *image, const check_t *c)
{
    const uint8_t *p = image + c->rva;
    for (const char *h = c->hex; h[0] && h[1]; h += 2, p++)
        if (*p != (uint8_t)(hexval(h[0]) * 16 + hexval(h[1]))) return 0;
    return 1;
}

/* Finds the build whose checks all pass on this image and makes it the current one (g_b).
 * When none does, logs what failed for the closest build. */
static int verify_image(const uint8_t *image)
{
    int best = -1, best_bad = NCHECK + 1;
    for (int b = 0; b < NBUILD; b++) {
        int bad = 0;
        for (int i = 0; i < NCHECK; i++)
            if (!check_bytes(image, &BUILDS[b].checks[i])) bad++;
        if (bad == 0) {
            g_b = &BUILDS[b];
            mlog("game build: %s", g_b->name);
            return 1;
        }
        if (bad < best_bad) { best_bad = bad; best = b; }
    }
    mlog("game build not recognised; closest is %s with %d of %d checks failing:",
         BUILDS[best].name, best_bad, NCHECK);
    for (int i = 0; i < NCHECK; i++)
        if (!check_bytes(image, &BUILDS[best].checks[i]))
            mlog("check failed at exe+0x%x: %s", BUILDS[best].checks[i].rva, BUILDS[best].checks[i].what);
    return 0;
}

/* ------------------------------------------------------------------------------------
 * the seven parameters
 * ---------------------------------------------------------------------------------- */
enum { P_COST, P_HP, P_HPEND, P_PSI, P_PSISTAT, P_LOOT, P_REPL, P_REZ, NPARAM };
#define NCOL 7 /* the first seven are columns of the game's table; P_REZ is ours alone */
#define NROWS 6 /* 0 unused, 1 Easy, 2 Normal, 3 Hard, 4 Impossible, 5 Multiplayer */

static const int P_IS_FLOAT[NPARAM] = {1, 0, 0, 0, 0, 0, 1, 0};
/* +1: a higher value is harder. -1: a lower value is harder. */
static const int P_HARDER[NPARAM] = {+1, -1, -1, -1, -1, +1, +1, +1};
/* Limits. The game treats 0 in the first five columns as "not set" and falls back to a
 * default, so those start just above 0. Replicator prices can be 0 (free). */
static const float P_MIN[NPARAM] = {0.05f, 1, 1, 1, 1, 0, 0.0f, 0};
static const float P_MAX[NPARAM] = {3.0f, 300, 30, 100, 50, 100, 3.0f, 10};
static const char *const P_QVAR[NPARAM] = {
    "CDiffCost", "CDiffHP", "CDiffHPEnd", "CDiffPsi", "CDiffPsiStat", "CDiffLoot", "CDiffRepl",
    "CDiffRez",
};
static const char *const P_CFG[NPARAM] = {
    "cost", "hp", "hp_end", "psi", "psi_stat", "loot", "repl", "rez",
};

/* The stock table, used only while the game has not loaded its own yet. */
static const float STOCK[NROWS][NPARAM] = {
    {1.00f, 30, 5, 5, 10, 0, 1.00f, 10},
    {0.85f, 45, 10, 10, 16, 0, 0.85f, 0},
    {1.00f, 30, 5, 5, 10, 0, 1.00f, 10},
    {1.40f, 24, 3, 3, 8, 30, 1.25f, 10},
    {1.80f, 7, 3, 1, 5, 75, 2.00f, 10},
    {1.40f, 24, 3, 1, 5, 30, 1.25f, 0},
};
static const char *const DIFF_NAME[NROWS] = {
    "Normal", "Easy", "Normal", "Hard", "Impossible", "Multiplayer",
};

typedef union { float f; int32_t i; } cell_t;
typedef struct { cell_t col[NCOL][NROWS]; } diff_table_t; /* 168 bytes, as in the game */

static diff_table_t *g_real;   /* the game's table */
static diff_table_t *g_shadow; /* ours; the game's code reads this one once redirected */
static int g_redirected;

static int real_table_loaded(void)
{
    return g_real && g_real->col[P_HP][2].i > 0 && g_real->col[P_HP][2].i < 100000;
}

/* Value of parameter p on standard difficulty t (1..5). */
static float preset(int t, int p)
{
    if (t < 1 || t > 5) t = 2;
    if (p >= NCOL || !real_table_loaded()) return STOCK[t][p];
    return P_IS_FLOAT[p] ? g_real->col[p][t].f : (float)g_real->col[p][t].i;
}

static float tidy(int p, float v)
{
    if (!(v >= P_MIN[p])) v = P_MIN[p]; /* also catches NaN */
    if (v > P_MAX[p]) v = P_MAX[p];
    if (p == P_REZ) return v >= 5.0f ? 10.0f : 0.0f; /* the game only knows free or 10 nanites */
    if (P_IS_FLOAT[p]) return (float)(int)(v * 20.0f + 0.5f) / 20.0f; /* steps of 0.05 */
    return (float)(int)(v + 0.5f);
}

static int same(float a, float b)
{
    float d = a - b;
    if (d < 0) d = -d;
    return d < 0.005f;
}

/* ------------------------------------------------------------------------------------
 * state
 * ---------------------------------------------------------------------------------- */
static float g_cur[NPARAM]; /* custom values (meaningful while g_on) */
static int g_on;            /* custom difficulty is selected */
static int g_base;          /* the standard difficulty it counts as (1..4) */
static int g_booted;
static float g_last[NPARAM]; /* the last custom values the player made */
static int g_have_last;
static int g_vars_bound;    /* our variables exist in the menu's data model */

/* Co-op has its own selection. It starts at the game's Multiplayer values on every launch
 * and is only used when the host starts a new co-op game. */
static float g_mp_cur[NPARAM];
static int g_mp_on;   /* the host chose something other than the Multiplayer values */
static int g_ctx_mp;  /* the dialog that is open: 0 single player, 1 from the co-op lobby, 2 the host's in a running co-op game */
static int g_run_dirty;   /* ctx 2: a change is waiting to be written into the game */
static DWORD g_run_tick;  /* ...when it was made */
static int g_dead_count;  /* host: players held dead right now, told by the script part */
static int g_mp_death; /* lobby choice: 1 = dead players stay dead until revived */

/* Iron Man (only autosaves) and Hardcore (Iron Man, and the save is deleted on a final death). */
enum { IRON_OFF, IRON_ON, IRON_HARDCORE };
static int g_iron;      /* menu choice for the next new single-player game */
static int g_mp_iron;   /* lobby choice for the next new co-op game */
static int g_in_game;   /* the pause menu was opened more recently than the main menu */
#define SLOT_NONE (-100)
static int g_run_slot = SLOT_NONE; /* save slot the game being played was loaded from or last saved to */
static int g_iron_clock;  /* ms of play since the last save (counted by the script part's reports) */
/* What kind of game is being played: 0 not known yet, 1 single player, 2 co-op. Settled while the game
 * runs, and co-op never turns back into single player: when a co-op game ends, the game's own
 * difficulty stops reading as Multiplayer before the players have finished dying, and the
 * single-player rules (which delete and pick single-player save files) must not run then. */
static int g_run_kind;
static int g_iron_live = -1; /* what the running game uses, as last seen by the script part's report */
static int g_st_seen;     /* the script part has reported the player's state for this game */
static int g_st_alive;    /* ...the player is alive */
static int g_iron_msg;    /* bit 0: a manual save was refused and the player has not been told yet */
/* Something worth keeping happened since the last save: 1 a fight (an enemy attacked a player),
 * 2 an objective changed, 4 the player picked up, used or spent something. */
static int g_iron_due;
/* Which of those make an autosave: the player's tick boxes. One set for normal games ([0], none
 * ticked at first, which is the stock game) and one for Iron Man and Hardcore ([1], all ticked at
 * first, since those games have no other saves). Changeable at any time, also during a game. */
#define AS_ALL 15 /* 1 fight, 2 objective, 4 picked up or used, 8 spent nanites or cyber modules */
static int g_as[2] = {0, AS_ALL};
static const char *const AS_NAME[4] = {"after a fight", "when an objective changes", "when something is picked up or used", "when nanites or cyber modules are spent"};
#define IRON_MIN_GAP_MS (30 * 1000) /* never two autosaves closer together than this */
static const char *const IRON_NAME[3] = {"off", "Iron Man", "Hardcore"};

/* Co-op "stay dead until revived". The native part only holds back or lets through the game's
 * own respawn; the script part (custom_difficulty.kpf) decides when, and does the spectating. */
static int g_death_mode;     /* from the save: this co-op game uses stay-dead */
static int g_holding;        /* the local player is dead and held back */
/* The game loaded another deck (or save) while the player was held: its script library was
 * replaced, so the hold has to be taken again. The script part does that if the player is
 * still dead. Cleared when it succeeds, after 30 s, or when a lobby is opened. */
static int g_rehold;
static DWORD g_rehold_tick;
static int g_release;        /* script asked for a respawn: 1 at the machine, 2 at the level's fallback point */
static int g_nanites = -1;   /* this player's nanites as the script last reported them; -1 unknown */
static int g_rez_ok;         /* this death can be rebuilt at an active machine right away */
static int g_script_seen;    /* the script part has called in */
static DWORD g_script_ping;
static void *g_fd_this;      /* the player script object of the held FinishDying call */
static uint8_t *g_scripts;   /* allobjs module */

/* All values at least as hard as standard difficulty t? */
static int at_least(const float *v, int t)
{
    for (int p = 0; p < NPARAM; p++) {
        float ref = preset(t, p);
        if (same(v[p], ref)) continue;
        if (P_HARDER[p] > 0 ? v[p] < ref : v[p] > ref) return 0;
    }
    return 1;
}

static int find_tier(const float *v)
{
    for (int t = 4; t >= 1; t--)
        if (at_least(v, t)) return t;
    return 0;
}

static int find_exact(const float *v)
{
    for (int t = 1; t <= 5; t++) {
        int all = 1;
        for (int p = 0; p < NPARAM; p++)
            if (!same(v[p], preset(t, p))) { all = 0; break; }
        if (all) return t;
    }
    return 0;
}

static void fill_shadow_custom(const float *v)
{
    if (!g_shadow) return;
    for (int p = 0; p < NCOL; p++)
        for (int r = 0; r < NROWS; r++) {
            if (P_IS_FLOAT[p]) g_shadow->col[p][r].f = v[p];
            else g_shadow->col[p][r].i = (int32_t)(v[p] + 0.5f);
        }
}

static void fill_shadow_stock(void)
{
    if (!g_shadow) return;
    if (real_table_loaded()) { *g_shadow = *g_real; return; }
    for (int p = 0; p < NCOL; p++)
        for (int r = 0; r < NROWS; r++) {
            if (P_IS_FLOAT[p]) g_shadow->col[p][r].f = STOCK[r][p];
            else g_shadow->col[p][r].i = (int32_t)STOCK[r][p];
        }
}

/* ------------------------------------------------------------------------------------
 * settings file (mods\custom_difficulty.cfg): what a new game starts with
 * ---------------------------------------------------------------------------------- */
static char g_cfg_path[MAX_PATH + 40];

static void init_cfg_path(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    char *slash = strrchr(exe, '\\');
    if (!slash) return;
    slash[1] = 0;
    snprintf(g_cfg_path, sizeof g_cfg_path, "%smods\\custom_difficulty.cfg", exe);
}

static void save_cfg(void)
{
    if (!g_cfg_path[0]) return;
    char buf[640];
    int n = snprintf(buf, sizeof buf, "custom=%d\r\niron=%d\r\nautosave=%d\r\nautosave_iron=%d\r\nautosave_ticks=4\r\n",
                     g_on, g_iron, g_as[0], g_as[1]);
    if (g_have_last)
        for (int p = 0; p < NPARAM; p++)
            n += snprintf(buf + n, sizeof buf - n, "%s=%d\r\n", P_CFG[p], (int)(g_last[p] * 100.0f + 0.5f));
    HANDLE h = CreateFileA(g_cfg_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w;
    WriteFile(h, buf, (DWORD)n, &w, NULL);
    CloseHandle(h);
}

static void load_cfg(void)
{
    for (int p = 0; p < NPARAM; p++) g_cur[p] = STOCK[2][p];
    g_on = 0;
    g_base = 2;
    if (!g_cfg_path[0]) return;
    HANDLE h = CreateFileA(g_cfg_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[512];
    DWORD got = 0;
    ReadFile(h, buf, sizeof buf - 1, &got, NULL);
    CloseHandle(h);
    buf[got] = 0;
    int on = 0, seen = 0, seen_rez = 0, ticks = 3;
    for (char *line = strtok(buf, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(line, "custom")) on = v != 0;
        if (!strcmp(line, "iron") && v >= 0 && v <= 2) g_iron = v;
        if (!strcmp(line, "autosave_ticks")) ticks = v;
        if (!strcmp(line, "autosave") && v >= 0 && v <= AS_ALL) g_as[0] = v;
        if (!strcmp(line, "autosave_iron") && v >= 0 && v <= AS_ALL) g_as[1] = v;
        for (int p = 0; p < NPARAM; p++)
            if (!strcmp(line, P_CFG[p])) {
                g_cur[p] = tidy(p, (float)v / 100.0f);
                if (p == P_REZ) seen_rez = 1; else seen++;
            }
    }
    /* 0.0.5-dev5 had one tick for picking up, using and spending: it becomes both. */
    if (ticks < 4)
        for (int i = 0; i < 2; i++) if (g_as[i] & 4) g_as[i] |= 8;
    (void)seen_rez; /* a file from before this setting existed keeps the Normal value */
    if (seen == NPARAM - 1) {
        memcpy(g_last, g_cur, sizeof g_last);
        g_have_last = 1;
    }
    if (on && g_have_last) {
        int exact = find_exact(g_cur), tier = find_tier(g_cur);
        g_on = !(exact >= 1 && exact <= 4);
        g_base = g_on ? (tier ? tier : 1) : exact;
    }
}

/* ------------------------------------------------------------------------------------
 * quest data (campaign variables stored in the save)
 * ---------------------------------------------------------------------------------- */
typedef int (*q_create_fn)(void *self, const char *name, int value, int type);
typedef int (*q_set_fn)(void *self, const char *name, int value);
typedef int (*q_get_fn)(void *self, const char *name);
typedef int (*q_exists_fn)(void *self, const char *name);
#define QUEST_CAMPAIGN 1

static q_create_fn g_q_create;
static q_set_fn g_q_set;
static q_get_fn g_q_get;
static q_exists_fn g_q_exists;
static int g_quest_hooked;
/* Reading a save: the game creates every variable stored in it through the same Create that a
 * new game uses for "Difficulty". Counted here so the two can be told apart. */
typedef intptr_t (*q_load_fn)(void *self, void *read, int type);
static q_load_fn g_q_load;
static int g_q_loading;
#define QUEST_VT_LOAD 12

static int ieq(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
        if (!x) return 1;
    }
}

static void q_put(void *q, const char *name, int v)
{
    if (g_q_exists(q, name)) g_q_set(q, name, v);
    else g_q_create(q, name, v, QUEST_CAMPAIGN);
}

static void write_vars(void *q, int on, int base, const float *v)
{
    q_put(q, "CDiffOn", on);
    q_put(q, "CDiffBase", base);
    for (int p = 0; p < NPARAM; p++) q_put(q, P_QVAR[p], (int)(v[p] * 100.0f + 0.5f));
}

static void install_death_hooks(void);
static int g_sync_state = -2; /* last logged state */
static int g_rez_free = -1;   /* what the save says about reconstruction: 1 free, 0 costs 10 */
static DWORD g_last_rebroadcast;

/* Which co-op lobby page this machine last opened: 1 the host's, 0 a joiner's, -1 none yet.
 * The engine's own AmHost() answered "yes" on a joining machine while the game was being
 * created, so the lobby page decides and AmHost() is only the fallback. */
static int g_lobby_host = -1;
static int g_lobby_load;  /* the host's lobby is for a loaded session, not a new game */
/* The host's lobby choice still has to be written into the new game: 2 not yet, 1 written when
 * the game was first seen running (a later Create/Set of "Difficulty" writes it again), 0 done. */
static int g_stamp_pending;

static int am_host_engine(void);
static int am_host(void)
{
    if (g_lobby_host >= 0) return g_lobby_host;
    return am_host_engine();
}

static int am_host_engine(void)
{
    void *srv = *(void **)RVA(RVA_NETWORKING_SRV);
    if (!srv) return 0;
    return ((int (*)(void *))(*(void ***)srv)[NETSRV_AM_HOST])(srv) != 0;
}

/* Host: send the session's settings again every few seconds. A player who was not yet in the
 * game when they were written (the usual case at start-up) picks them up from this. */
static void host_rebroadcast(void *q)
{
    if (g_lobby_host != 1) return;
    DWORD now = GetTickCount();
    if (now - g_last_rebroadcast < 5000) return;
    g_last_rebroadcast = now;
    if (g_q_get(q, "Difficulty") != 5) return;
    if (g_q_exists(q, "CDiffOn")) {
        int on = g_q_get(q, "CDiffOn");
        if (on) {
            for (int p = 0; p < NPARAM; p++)
                if (g_q_exists(q, P_QVAR[p])) g_q_set(q, P_QVAR[p], g_q_get(q, P_QVAR[p]));
            if (g_q_exists(q, "CDiffBase")) g_q_set(q, "CDiffBase", g_q_get(q, "CDiffBase"));
        }
        g_q_set(q, "CDiffOn", on);
    }
    if (g_q_exists(q, "CDiffDeath")) g_q_set(q, "CDiffDeath", g_q_get(q, "CDiffDeath"));
    if (g_q_exists(q, "CDiffImpossible")) g_q_set(q, "CDiffImpossible", g_q_get(q, "CDiffImpossible"));
    if (g_q_exists(q, "CDiffIron")) g_q_set(q, "CDiffIron", g_q_get(q, "CDiffIron"));
    if (g_q_exists(q, "CDiffChg")) g_q_set(q, "CDiffChg", g_q_get(q, "CDiffChg"));
}

static int mp_tier(void);
static void mp_fix_iron(void);
static void mp_name(char *out, size_t n);
static void name_add_iron(char *out, size_t n, int iron);
static void run_touch(void);
static int run_read(float *v, int *on, int *death);
static int run_code(const float *v, int on, int death);

/* Host, new co-op game: write the lobby's choice into the campaign.
 * "CDiffImpossible" = 1 records that this session has counted as Impossible from its first moment
 * (run_apply clears it for good when the host goes below that during the game). Co-op Achievements awards Deus Ex Machina at the
 * ending when it finds it, since the game's own check needs difficulty 4 and co-op is always 5. */
static void host_stamp(void *q, const char *when)
{
    if (g_mp_on) write_vars(q, 1, 5, g_mp_cur);
    else q_put(q, "CDiffOn", 0);
    q_put(q, "CDiffDeath", g_mp_death);
    q_put(q, "CDiffIron", g_mp_iron);
    g_iron_clock = 0;
    g_st_seen = 0;
    if (g_mp_iron) mlog("new co-op game: %s", IRON_NAME[g_mp_iron]);
    int imp = mp_tier() == 4;
    q_put(q, "CDiffImpossible", imp);
    if (imp) mlog("new co-op game counts as Impossible: Deus Ex Machina can be earned (with Co-op Achievements)");
    g_last_rebroadcast = GetTickCount();
    mlog("new co-op game (%s): %s, dead players %s", when,
         g_mp_on ? "custom difficulty stored in the campaign" : "standard Multiplayer difficulty",
         g_mp_death ? "stay dead until revived" : "respawn on the level");
}

/* Called whenever the game reads "Difficulty": make the shadow table match the save.
 * In co-op (difficulty 5) the quest variables are the host's: the engine sends every quest
 * variable change to the other players, so each machine finds the same values here. */
static void sync_from_save(void *q, int diff)
{
    int on = 0;
    if (diff == 5 && g_stamp_pending == 2 && g_lobby_host == 1 && GetModuleHandleA("allobjs-windows-x86_64.dll")) {
        /* A new co-op game does not always create "Difficulty" where the hook can see it. */
        g_stamp_pending = 1;
        host_stamp(q, "game running");
    }
    if (diff == 5) {
        on = g_q_exists(q, "CDiffOn") && g_q_get(q, "CDiffOn");
    } else if (diff >= 1 && diff <= 4 && g_q_exists(q, "CDiffOn") && g_q_get(q, "CDiffOn")) {
        if (g_q_get(q, "CDiffBase") == diff) on = 1;
        else {
            /* The difficulty was changed by something other than our menu. */
            g_q_set(q, "CDiffOn", 0);
            mlog("save: difficulty is %d but custom settings were made for %d - custom turned off",
                 diff, g_q_get(q, "CDiffBase"));
        }
    }
    float v[NPARAM];
    if (on) {
        for (int p = 0; p < NPARAM; p++) v[p] = tidy(p, (float)g_q_get(q, P_QVAR[p]) / 100.0f);
        /* Saves made before the reconstruction setting existed keep the stock rule. */
        if (!g_q_exists(q, P_QVAR[P_REZ])) v[P_REZ] = STOCK[diff][P_REZ];
        if (diff == 5) {
            /* The lobby selection (g_mp_cur) is left alone: a save keeps the settings it
             * was started with, and a new session starts from the Multiplayer preset.
             * Players who joined late may have missed the values: the host repeats them. */
            DWORD now = GetTickCount();
            if (now - g_last_rebroadcast > 15000 && am_host()) {
                g_last_rebroadcast = now;
                write_vars(q, 1, 5, v);
                if (g_q_exists(q, "CDiffDeath")) g_q_set(q, "CDiffDeath", g_q_get(q, "CDiffDeath"));
            }
        } else {
            memcpy(g_cur, v, sizeof v);
            g_on = 1;
            g_base = diff;
        }
        fill_shadow_custom(v);
    } else {
        if (diff >= 1 && diff <= 4) g_on = 0;
        fill_shadow_stock();
    }
    install_death_hooks();
    g_rez_free = on ? v[P_REZ] < 5.0f : (diff == 1 || diff == 5);
    int death = diff == 5 && g_q_exists(q, "CDiffDeath") && g_q_get(q, "CDiffDeath") == 1;
    if (death != g_death_mode)
        mlog("game: dead players now %s", death ? "stay dead until revived" : "respawn on the level");
    g_death_mode = death;
    if (g_death_mode && !on) {
        /* Same repeat for late joiners as for the sliders. */
        DWORD now = GetTickCount();
        if (now - g_last_rebroadcast > 15000 && am_host()) {
            g_last_rebroadcast = now;
            g_q_set(q, "CDiffDeath", 1);
        }
    }
    if (diff == 5) host_rebroadcast(q);
    int state = diff * 2 + on;
    if (state != g_sync_state && diff >= 1 && diff <= 5) {
        g_sync_state = state;
        if (on)
            mlog("game: custom difficulty active (%s): cost x%.2f, hp %d, hp/END %d, psi %d, "
                 "psi/PSI %d, loot removed %d%%, replicator x%.2f, reconstruction %d nanites",
                 diff == 5 ? "co-op" : DIFF_NAME[diff], v[P_COST], (int)v[P_HP], (int)v[P_HPEND],
                 (int)v[P_PSI], (int)v[P_PSISTAT], (int)v[P_LOOT], v[P_REPL], (int)v[P_REZ]);
        else
            mlog("game: standard difficulty %d (%s)", diff, DIFF_NAME[diff]);
    }
}

static int g_in_sync;

/* True while Custom Difficulty is in the game's live mod list (see common.h). The hooks are
 * installed at start-up but pass everything straight through while this is false. When the
 * mod is taken out of the list the game's own difficulty values are put back. */
static int g_was_live;
static int cd_live(void)
{
    int on = mod_live("custom_difficulty");
    if (!on && g_was_live) {
        fill_shadow_stock();
        g_holding = 0;
        g_rehold = 0;
        g_death_mode = 0;
        g_rez_free = -1;
        g_sync_state = -2;
    }
    g_was_live = on;
    return on;
}

static int script_call(const char *what);
static void *quest_iface(void);

static int is_script_call(const char *name)
{
    return name && name[0] == 'C' && name[1] == 'D' && name[2] == 'X' && name[3] == '_';
}

static int hook_q_exists(void *self, const char *name)
{
    if (!cd_live()) return g_q_exists(self, name);
    if (is_script_call(name)) return 1;
    return g_q_exists(self, name);
}

static int hook_q_get(void *self, const char *name)
{
    /* Quest.Get("CDX_...") from the script part is a local call into this DLL. Nothing is
     * stored and nothing goes over the network. */
    if (!cd_live()) {
        int v = g_q_get(self, name);
        /* keep the redirected table equal to the game's own (a mod's gamesys may change it) */
        if (name && (name[0] | 0x20) == 'd' && ieq(name, "Difficulty")) fill_shadow_stock();
        return v;
    }
    if (is_script_call(name)) return script_call(name + 4);
    int v = g_q_get(self, name);
    if (name && (name[0] | 0x20) == 'd' && !g_in_sync && ieq(name, "Difficulty")) {
        g_in_sync = 1;
        sync_from_save(self, v);
        g_in_sync = 0;
    }
    return v;
}

/* Repair tool: a file mods\custom_difficulty_force.txt holding "<preset 1-5> <death 0|1>" makes
 * the host write those settings into the next session it LOADS, once; the file is then deleted.
 * For saves that were started before their settings could be stored. */
static int force_on_load(void *q)
{
    char path[MAX_PATH];
    size_t n = strlen(g_cfg_path);
    if (n < 5 || n + 12 >= sizeof path) return 0;
    memcpy(path, g_cfg_path, n - 4);
    strcpy(path + n - 4, "_force.txt");
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    char buf[32];
    DWORD got = 0;
    ReadFile(h, buf, sizeof buf - 1, &got, NULL);
    CloseHandle(h);
    buf[got] = 0;
    int t = 0, death = 0;
    if (sscanf(buf, "%d %d", &t, &death) != 2 || t < 1 || t > 5 || (death != 0 && death != 1)) {
        mlog("force file: expected \"<preset 1-5> <death 0|1>\" - ignored");
        return 0;
    }
    float v[NPARAM];
    for (int p = 0; p < NPARAM; p++) v[p] = preset(t, p);
    write_vars(q, 1, 5, v);
    q_put(q, "CDiffDeath", death);
    q_put(q, "CDiffImpossible", 0); /* repaired: it did not run on these settings from the start */
    g_last_rebroadcast = GetTickCount();
    DeleteFileA(path);
    mlog("loaded co-op game: force file applied - %s values, dead players %s. Save the game to keep it.",
         DIFF_NAME[t], death ? "stay dead until revived" : "respawn on the level");
    return 1;
}

/* "Difficulty" was created or set to 5 (co-op). Only the host decides; what it writes is sent
 * to the other players. */
static void co_op_difficulty_set(void *q, const char *how)
{
    if (g_lobby_host == 1 && g_lobby_load) {
        /* The game also does this when a saved session is loaded. The save keeps the
         * settings it was started with, so nothing is written. */
        if (!force_on_load(q)) mlog("loaded co-op game: keeping the settings stored in the save");
    } else if (g_lobby_host == 1) {
        if (g_stamp_pending) {
            g_stamp_pending = 0;
            host_stamp(q, how);
        }
    } else {
        mlog("co-op game: not the host - the host's settings apply");
    }
}

/* The game keeps each objective in a quest variable "Note_<deck>_<number>". */
static int is_objective(const char *name)
{
    return name && (name[0] | 0x20) == 'n' && (name[1] | 0x20) == 'o' && (name[2] | 0x20) == 't' &&
           (name[3] | 0x20) == 'e' && name[4] == '_';
}

static int hook_q_set(void *self, const char *name, int value)
{
    int changed = is_objective(name) && (!g_q_exists(self, name) || g_q_get(self, name) != value);
    int r = g_q_set(self, name, value);
    if (!cd_live()) return r;
    if (changed) g_iron_due |= 2; /* may be worth an autosave once the player is out of danger */
    if (name && value == 5 && (name[0] | 0x20) == 'd' && ieq(name, "Difficulty")) {
        co_op_difficulty_set(self, "set");
        g_sync_state = -2;
    }
    return r;
}

static intptr_t hook_q_load(void *self, void *read, int type)
{
    g_q_loading++;
    intptr_t r = g_q_load(self, read, type);
    g_q_loading--;
    return r;
}

/* A new game creates "Difficulty". Stamp the settings chosen in the menu into the campaign. */
static int hook_q_create(void *self, const char *name, int value, int type)
{
    if (is_objective(name) && !g_q_loading) g_iron_due |= 2; /* a new objective (not one read from a save) */
    if (!name || !ieq(name, "Difficulty") || value < 1 || value > 5 || !cd_live())
        return g_q_create(self, name, value, type);

    if (g_q_loading && value != 5) {
        /* A single-player save being read: it keeps the settings it was started with. */
        g_sync_state = -2;
        return g_q_create(self, name, value, type);
    }

    if (value == 5) {
        /* Co-op. Only the host decides; what it writes is sent to the other players. */
        int r = g_q_create(self, name, value, type);
        co_op_difficulty_set(self, "created");
        g_run_kind = 2;
        g_sync_state = -2;
        return r;
    }

    int pending = *(int *)RVA(RVA_PENDING_DIFF);
    if (g_on && value != g_base && pending != g_base) {
        mlog("new game: difficulty %d was picked outside the custom menu - custom turned off", value);
        g_on = 0;
    }
    if (g_on) value = g_base;
    int r = g_q_create(self, name, value, type);
    if (g_on) {
        write_vars(self, 1, g_base, g_cur);
        mlog("new game: custom difficulty stored in the campaign (counts as %s)", DIFF_NAME[g_base]);
    } else if (g_q_exists(self, "CDiffOn")) {
        g_q_set(self, "CDiffOn", 0);
    }
    /* Iron Man / Hardcore is fixed for the whole game from here on. */
    if (g_iron || g_q_exists(self, "CDiffIron")) q_put(self, "CDiffIron", g_iron);
    if (g_iron) mlog("new game: %s", IRON_NAME[g_iron]);
    g_run_slot = SLOT_NONE; /* a new game has no save yet */
    g_run_kind = 0;
    g_iron_due = 0;
    g_iron_clock = 0;
    g_st_seen = 0;
    g_sync_state = -2;
    return r;
}

static void install_redirect(void);

static void *quest_iface(void)
{
    void *agg = *(void **)RVA(RVA_APP_AGGREGATE);
    if (!agg) return NULL;
    typedef int (*qi_fn)(void *, const void *, void **);
    void *q = NULL;
    if (((qi_fn)(*(void ***)agg)[0])(agg, RVA(RVA_IID_QUESTDATA), &q) != 0 || !q) return NULL;

    if (!g_quest_hooked) {
        void **vt = *(void ***)q;
        g_q_create = (q_create_fn)vt[3];
        g_q_set = (q_set_fn)vt[4];
        g_q_get = (q_get_fn)vt[5];
        g_q_exists = (q_exists_fn)vt[6];
        g_q_load = (q_load_fn)vt[QUEST_VT_LOAD];
        void *nc = (void *)hook_q_create, *ng = (void *)hook_q_get;
        DWORD old;
        if (VirtualProtect(vt, 16 * sizeof(void *), PAGE_READWRITE, &old)) {
            vt[3] = nc;
            vt[4] = (void *)hook_q_set;
            vt[5] = ng;
            vt[6] = (void *)hook_q_exists;
            vt[QUEST_VT_LOAD] = (void *)hook_q_load;
            VirtualProtect(vt, 16 * sizeof(void *), old, &old);
            g_quest_hooked = 1;
            mlog("quest data hooked (vtable at exe+0x%llx)",
                 (unsigned long long)((uint8_t *)vt - g_exe));
            install_redirect();
        } else {
            mlog("could not make the quest data vtable writable");
        }
    }
    return q;
}

static void quest_release(void *q)
{
    typedef int (*rel_fn)(void *);
    ((rel_fn)(*(void ***)q)[2])(q);
}

/* Tries to install the quest hooks. Cheap once done. */
static void ensure_quest_hooks(void)
{
    if (g_quest_hooked) return;
    void *q = quest_iface();
    if (q) quest_release(q);
}

/* ------------------------------------------------------------------------------------
 * redirecting the game's table reads to the shadow table
 * ---------------------------------------------------------------------------------- */
static void *alloc_near_image(DWORD prot)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(g_exe + ((IMAGE_DOS_HEADER *)g_exe)->e_lfanew);
    uintptr_t start = ((uintptr_t)g_exe + nt->OptionalHeader.SizeOfImage + 0xFFFF) & ~(uintptr_t)0xFFFF;
    for (uintptr_t a = start; a < (uintptr_t)g_exe + 0x70000000u; a += 0x10000) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, prot);
        if (p) return p;
    }
    return NULL;
}

/* --- reconstruction cost: a detour in the native script library's death code ---------
 * Stock code (PlayerScript, player slain, after "AllowRespawn" was found set):
 *     if (Quest.Get("Difficulty") == 1 || Quest.Get("Difficulty") == 5) goto free;
 *     else pay 10 nanites
 * The two tests are replaced by a call to rez_is_free(). */
static int game_get_difficulty(void);
#define SCRIPT_DLL "allobjs-windows-x86_64.dll"
#define REZ_SITE 0x371d9 /* first Quest.Get("Difficulty") */
#define REZ_PAID 0x37213 /* pay 10 nanites */
#define REZ_FREE 0x37389 /* free */

#define SVC_SHOCKGAME 0xea258 /* script services the native scripts keep pointers to */
#define SVC_SCRIPTMAN 0xea278
#define FD_ENTRY 0x37e70      /* PlayerScript::FinishDying(this): respawn or end the game */

/* ------------------------------------------------------------------------------------
 * Iron Man and Hardcore
 *
 * How the game saves (Steam build addresses):
 *   DoShockSaveGame(slot, description) at exe+0x4d0730 writes every save. slot -1 is the
 *   autosave ("save-quick.sav", in co-op "mpses<n>-auto.sav"), -2 the quick save
 *   ("save-quick2.sav" / "mpses<n>-quick.sav"), 0 and up the numbered saves of the Save menu.
 *   Its four callers: the Save menu, the quick save key, the console's save command, and the
 *   frame loop when the byte at exe+0xee0b5c is set. The game sets that byte in one place only:
 *   after it has moved the player to another map. That is the game's whole autosave.
 * ---------------------------------------------------------------------------------- */
static void dirty_all(void);

/* Co-op game? See g_run_kind. */
static int run_is_coop(void)
{
    if (game_get_difficulty() == 5) g_run_kind = 2;
    return g_run_kind == 2;
}

/* What the game being played uses. Read from its campaign variables every time, so a load or
 * a new game can never leave an old answer behind. */
static int iron_now(void)
{
    if (!cd_live() || !*(void **)RVA(RVA_APP_AGGREGATE)) return IRON_OFF;
    void *q = quest_iface();
    if (!q) return IRON_OFF;
    int v = 0;
    if (g_q_exists(q, "Difficulty") && g_q_exists(q, "CDiffIron")) v = g_q_get(q, "CDiffIron");
    quest_release(q);
    return v == IRON_ON || v == IRON_HARDCORE ? v : IRON_OFF;
}

/* The game refuses its own quick save in this state (the player is dead or the game is ending). */
static int game_can_save(void)
{
    uint8_t *gm = *(uint8_t **)RVA(RVA_GAME_MODE);
    if (!gm || *(int *)(gm + 0x24) == 7) return 0;
    if (g_st_seen && !g_st_alive) return 0;
    return 1;
}

typedef intptr_t (*do_save_fn)(int slot, const char *desc);
static do_save_fn g_do_save;

static int save_folder(WCHAR *path);
static void run_flush(void);
static void save_prefix(WCHAR *out, int max);

/* The numbered slots the Save and Load menus always list in single player (they list 17 rows:
 * the autosave, the quick save and these). */
#define IRON_SLOTS 15

/* The numbered slot a single-player Iron Man game keeps its one save in. A game that came from a
 * numbered slot stays there; a new game takes the first empty one. -1 (the shared autosave)
 * only when every numbered slot is taken. */
static int iron_slot(void)
{
    if (g_run_slot >= 0) return g_run_slot;
    WCHAR dir[MAX_PATH + 128], prefix[64], path[MAX_PATH + 260];
    if (!save_folder(dir)) return -1;
    save_prefix(prefix, 60);
    for (int i = 0; i < IRON_SLOTS; i++) {
        _snwprintf(path, MAX_PATH + 259, L"%ls%lssave-%u.sav", dir, prefix, (unsigned)i);
        path[MAX_PATH + 259] = 0;
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return i;
    }
    mlog("no empty save slot for this game - using the Auto Save slot");
    return -1;
}

/* The save's description with " (Iron Man)" or " (Hardcore)" on the end, as the Load menu shows
 * it. The game keeps 79 characters of a description. */
static const char *iron_desc(const char *desc, int iron, char *out /* 80 */)
{
    char tag[24];
    snprintf(tag, sizeof tag, " (%s)", IRON_NAME[iron]);
    if (!desc) desc = "";
    if (strstr(desc, tag)) return desc;
    int room = 79 - (int)strlen(tag);
    snprintf(out, 80, "%.*s%s", room, desc, tag);
    return out;
}

static intptr_t hook_do_save(int slot, const char *desc)
{
    if (cd_live()) run_flush(); /* a change the host has just made belongs in this save */
    int iron = iron_now();
    char tagged[80];
    if (iron && slot != -1) {
        mlog("%s: save to slot %d refused - only the autosave is allowed", IRON_NAME[iron], slot);
        g_iron_msg |= 1;
        return (intptr_t)0xfffffc00u; /* what the game returns when it could not write the file */
    }
    if (iron) {
        /* co-op keeps the session's own autosave file; single player gets a slot of its own */
        if (!run_is_coop()) slot = iron_slot();
        desc = iron_desc(desc, iron, tagged);
    }
    intptr_t r = g_do_save(slot, desc);
    if (cd_live()) {
        g_run_slot = slot;
        g_iron_clock = 0;
        g_iron_due = 0;
        if (iron) mlog("%s: autosave written to slot %d (result %d)", IRON_NAME[iron], slot, (int)r);
    }
    return r;
}

typedef intptr_t (*load_game_fn)(int slot);
static load_game_fn g_load_game;

static int g_me_obj; /* this player's object, told by the script part once a second */
static int player_dying(int obj);
static int pay_respawn_obj(int obj);
static int hardcore_wipe(int coop);

/* Single-player Hardcore: between the killing blow and the end of the death sequence the pause
 * menu still works, so the player could load the save or end the game and keep it. If the player
 * is dying and no reconstruction is coming, the save goes now. */
static void hardcore_dying_wipe(const char *doing)
{
    if (!cd_live() || iron_now() != IRON_HARDCORE || run_is_coop()) return;
    if (!g_me_obj || !player_dying(g_me_obj) || pay_respawn_obj(g_me_obj)) return;
    mlog("Hardcore: %s while dying for good", doing);
    hardcore_wipe(0);
}

/* Every load of a save comes through here (the Load menu, quick load, the console). */
static intptr_t hook_load_game(int slot)
{
    if (cd_live()) {
        hardcore_dying_wipe("loading a save");
        /* The quick load key asks for the stock Quick Save slot, which an Iron Man game never
         * writes: give it the game's own save instead. */
        if (slot == -2 && g_run_slot >= 0 && iron_now() && !run_is_coop()) {
            mlog("%s: quick load takes the game's own save (slot %d)", IRON_NAME[iron_now()], g_run_slot);
            slot = g_run_slot;
        }
        g_me_obj = 0;
        g_iron_due = 0; /* what happened in the game being left is not this save's business */
        g_run_slot = slot;
        g_iron_clock = 0;
        g_st_seen = 0;
    }
    intptr_t r = g_load_game(slot);
    g_run_kind = 0; /* the loaded game says what it is once it runs */
    return r;
}

/* The pause menu's End Game. In an Iron Man game the player would lose everything since the
 * last autosave, so one is made first, the way the Save menu makes a save. */
typedef void (*endgame_fn)(int);
static endgame_fn g_endgame;

static void hook_endgame(int arg)
{
    int iron = iron_now();
    hardcore_dying_wipe("ending the game");
    if (iron) {
        if (game_can_save()) {
            char desc[256] = "";
            ((void (*)(char *, int))RVA(RVA_SAVE_DESC))(desc, 0);
            mlog("%s: End Game chosen - saving first", IRON_NAME[iron]);
            ((do_save_fn)RVA(RVA_MENU_SAVE))(-1, desc);
        } else {
            mlog("%s: End Game chosen while the player is dead - not saving", IRON_NAME[iron]);
        }
    }
    g_endgame(arg);
}

/* Asks the game for an autosave on its next frame, exactly as it does after a map change. */
static int request_autosave(void)
{
    if (!game_can_save()) return 0;
    *(uint8_t *)RVA(RVA_AUTOSAVE_FLAG) = 1;
    int iron = iron_now();
    mlog("%s: autosave requested (%s%s%s%s)", iron ? IRON_NAME[iron] : "normal game", g_iron_due & 1 ? "fight over " : "",
         g_iron_due & 2 ? "objective changed " : "", g_iron_due & 4 ? "picked up or used something " : "",
         g_iron_due & 8 ? "spent something " : "");
    g_iron_clock = 0;
    g_iron_due = 0;
    return 1;
}

/* The folder the game keeps saves in, ending in a backslash. */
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

/* The prefix the game puts before this user's save file names (usually empty). */
static void save_prefix(WCHAR *out, int max)
{
    out[0] = 0;
    const char *pre = *(const char **)RVA(RVA_USER_PREFIX);
    MEMORY_BASIC_INFORMATION mi;
    if (!pre || !VirtualQuery(pre, &mi, sizeof mi) || mi.State != MEM_COMMIT) return;
    int n = (int)strnlen(pre, (size_t)max);
    if (n >= max) return;
    for (int i = 0; i <= n; i++) out[i] = pre[i] == '/' ? L'\\' : (WCHAR)(unsigned char)pre[i];
}

static int delete_save(const WCHAR *path)
{
    char shown[MAX_PATH + 200];
    WideCharToMultiByte(CP_UTF8, 0, path, -1, shown, sizeof shown, NULL, NULL);
    if (DeleteFileW(path)) { mlog("Hardcore: deleted %s", shown); return 1; }
    DWORD e = GetLastError();
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) mlog("Hardcore: %s does not exist", shown);
    else mlog("Hardcore: could NOT delete %s (error %lu)", shown, (unsigned long)e);
    return 0;
}

/* Hardcore, the player died for good: delete the save of the game being played.
 * Single player: the one slot this game was loaded from or last saved to (a new game that
 * has not saved yet has none, and nothing is deleted). Co-op: every save of the session. */
static int hardcore_wipe(int coop)
{
    WCHAR dir[MAX_PATH + 128], prefix[64], path[MAX_PATH + 260];
    if (!save_folder(dir)) { mlog("Hardcore: the save folder was not found - nothing deleted"); return 0; }
    save_prefix(prefix, 60);
    int n = 0;
    if (!coop) {
        if (g_run_kind != 1) { mlog("Hardcore: not known to be a single-player game - nothing deleted"); return 0; }
        if (g_run_slot == SLOT_NONE) { mlog("Hardcore: this game has no save yet - nothing to delete"); return 0; }
        if (g_run_slot == -1) _snwprintf(path, MAX_PATH + 259, L"%ls%lssave-quick.sav", dir, prefix);
        else if (g_run_slot == -2) _snwprintf(path, MAX_PATH + 259, L"%ls%lssave-quick2.sav", dir, prefix);
        else _snwprintf(path, MAX_PATH + 259, L"%ls%lssave-%u.sav", dir, prefix, (unsigned)g_run_slot);
        path[MAX_PATH + 259] = 0;
        n = delete_save(path);
        g_run_slot = SLOT_NONE;
        return n;
    }
    int session = *(int *)RVA(RVA_MP_SESSION);
    if (session < 0 || session > 999) { mlog("Hardcore: unknown co-op session - nothing deleted"); return 0; }
    WCHAR pat[MAX_PATH + 260];
    _snwprintf(pat, MAX_PATH + 259, L"%ls%lsmpses%d-*.sav", dir, prefix, session);
    pat[MAX_PATH + 259] = 0;
    /* the files are in the folder of the pattern */
    WCHAR *slash = wcsrchr(pat, L'\\');
    size_t dl = slash ? (size_t)(slash - pat) + 1 : 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) { mlog("Hardcore: co-op session %d has no saves", session); return 0; }
    do {
        if (dl + wcslen(fd.cFileName) >= MAX_PATH + 259) continue;
        memcpy(path, pat, dl * sizeof(WCHAR));
        wcscpy(path + dl, fd.cFileName);
        n += delete_save(path);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

/* What asks for an autosave now: the ticked events (1, 2, 4) that have happened, or 0 while the
 * player is not alive and out of a fight on a map worth saving, or the last save is too recent. */
static int autosave_reasons(int iron, int due, int clock, int bits)
{
    if ((bits & 7) != 7 || clock < IRON_MIN_GAP_MS) return 0;
    return due & g_as[iron != IRON_OFF];
}

/* The script part reports once a second while a game runs. bits: 1 this player is alive, 2 no
 * fight for a while (no enemy attacking, no health lost), 4 this is a map worth saving on, 8 there
 * was a fight since the last report, 16 the player picked up or used something, 32 the player spent nanites or cyber modules. An autosave is asked for
 * when the first three are set, something ticked happened since the last save (g_iron_due) and the last
 * save is at least 30 seconds old. Returns bits for the script:
 * 1 tell the player a manual save was refused. */
static int iron_report(int bits)
{
    static DWORD last;
    DWORD now = GetTickCount();
    DWORD step = last ? now - last : 0;
    last = now;
    if (step > 2000) step = 2000; /* a pause, a load, the menu */
    g_st_seen = 1;
    g_st_alive = bits & 1;
    if (!run_is_coop()) g_run_kind = 1;
    int iron = iron_now();
    if (iron != g_iron_live) {
        if (iron || g_iron_live > 0) mlog("game: %s", iron ? IRON_NAME[iron] : "normal saving");
        /* The pause menu shows or hides its Save entry. Only needed when another game was
         * played before this one in the same run of the program. */
        if (g_iron_live >= 0) dirty_all();
        g_iron_live = iron;
    }
    int out = 0;
    if (g_run_dirty && now - g_run_tick >= 1000) run_flush();
    if (!iron) g_iron_msg = 0;
    if (bits & 8) g_iron_due |= 1;
    if (bits & 16) g_iron_due |= 4;
    if (bits & 32) g_iron_due |= 8;
    if (g_iron_msg & 1) { g_iron_msg &= ~1; out |= 1; }
    g_iron_clock += (int)step;
    int coop = run_is_coop();
    /* an event that is not ticked is forgotten, so ticking it later does not save for an old one */
    g_iron_due &= g_as[iron != IRON_OFF];
    if (autosave_reasons(iron, g_iron_due, g_iron_clock, bits) && (!coop || am_host())) request_autosave();
    return out;
}

/* Is the player script's "PayRespawn" set? Then FinishDying rebuilds the player at the deck's
 * reconstruction machine; otherwise, in single player, it ends the game. */
static int pay_respawn_set(void *ps)
{
    if (!g_scripts) return 0;
    void *sm = *(void **)(g_scripts + SVC_SCRIPTMAN);
    if (!sm) return 0;
    struct { int obj; int pad; const char *cls; const char *name; } key;
    struct { int val; int pad; int type; int pad2; } mp = {0, 0, 0, 0};
    key.obj = *(int *)((uint8_t *)ps + 0x10);
    key.pad = 0;
    key.cls = ((const char *(*)(void *))(*(void ***)ps)[0x18 / 8])(ps);
    key.name = "PayRespawn";
    if (!((int (*)(void *, void *))(*(void ***)sm)[0xe8 / 8])(sm, &key)) return 0;
    ((void (*)(void *, void *, void *))(*(void ***)sm)[0xf0 / 8])(sm, &key, &mp);
    return (mp.type == 1 || mp.type == 2) && mp.val != 0;
}

/* The same question for a player object, outside the death code. */
static char g_fd_cls[64];
static int pay_respawn_obj(int obj)
{
    if (!g_fd_cls[0] || !g_scripts || GetModuleHandleA(SCRIPT_DLL) != (HMODULE)g_scripts) return 0;
    void *sm = *(void **)(g_scripts + SVC_SCRIPTMAN);
    if (!sm) return 0;
    struct { int obj; int pad; const char *cls; const char *name; } key = {obj, 0, g_fd_cls, "PayRespawn"};
    struct { int val; int pad; int type; int pad2; } mp = {0, 0, 0, 0};
    if (!((int (*)(void *, void *))(*(void ***)sm)[0xe8 / 8])(sm, &key)) return 0;
    ((void (*)(void *, void *, void *))(*(void ***)sm)[0xf0 / 8])(sm, &key, &mp);
    return (mp.type == 1 || mp.type == 2) && mp.val != 0;
}

/* The quick save key and the console's "quicksave" command print "Saving game..." before the save
 * is tried, so in an Iron Man game the player saw that and then the refusal. Both are entries
 * {name, 0, function} in two tables of the game's data; the functions are swapped for these, which
 * do nothing in an Iron Man game. The entries are found by the name, so no address is needed. */
typedef intptr_t (*cmd_fn)(void *, void *, void *, void *);
static cmd_fn g_qs_orig[2];

static intptr_t qs_call(int i, void *a, void *b, void *c, void *d)
{
    int iron = iron_now();
    if (iron) {
        mlog("%s: quick save refused", IRON_NAME[iron]);
        g_iron_msg |= 1;
        return 0;
    }
    return g_qs_orig[i](a, b, c, d);
}
static intptr_t qs_wrap0(void *a, void *b, void *c, void *d) { return qs_call(0, a, b, c, d); }
static intptr_t qs_wrap1(void *a, void *b, void *c, void *d) { return qs_call(1, a, b, c, d); }

/* Finds the entries. Returns how many (2 expected) and their function slots. */
static int find_quicksave_cmds(uint8_t *img, void ***slots /* 2 */)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(img + ((IMAGE_DOS_HEADER *)img)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    uint8_t *rd = NULL, *da = NULL, *tx = NULL;
    size_t rdn = 0, dan = 0, txn = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!memcmp(sec[i].Name, ".rdata\0", 7)) { rd = img + sec[i].VirtualAddress; rdn = sec[i].Misc.VirtualSize; }
        if (!memcmp(sec[i].Name, ".data\0", 6)) { da = img + sec[i].VirtualAddress; dan = sec[i].Misc.VirtualSize; }
        if (!memcmp(sec[i].Name, ".text\0", 6)) { tx = img + sec[i].VirtualAddress; txn = sec[i].Misc.VirtualSize; }
    }
    if (!rd || !da || !tx || rdn < 16 || dan < 32) return 0;
    static const char name[] = "\0quicksave";  /* with both terminators: the whole string */
    uint8_t *str = NULL;
    for (size_t i = 0; i + sizeof name <= rdn; i++)
        if (!memcmp(rd + i, name, sizeof name)) { str = rd + i + 1; break; }
    if (!str) return 0;
    int n = 0;
    for (size_t i = 0; i + 24 <= dan; i += 8) {
        void **e = (void **)(da + i);
        if (e[0] != (void *)str || e[1] != NULL) continue;
        uint8_t *fn = (uint8_t *)e[2];
        if (fn < tx || fn >= tx + txn) continue;
        if (n < 2) slots[n] = &e[2];
        n++;
    }
    return n;
}

static void install_quicksave_wrap(void)
{
    void **slots[2];
    int n = find_quicksave_cmds(g_exe, slots);
    if (n != 2) { mlog("Iron Man: quick save commands not found (%d) - a refused quick save still shows \"Saving game\"", n); return; }
    static const cmd_fn wrap[2] = {qs_wrap0, qs_wrap1};
    for (int i = 0; i < 2; i++) {
        DWORD old;
        g_qs_orig[i] = (cmd_fn)*slots[i];
        if (!VirtualProtect(slots[i], 8, PAGE_READWRITE, &old)) { mlog("Iron Man: quick save command %d could not be changed", i); continue; }
        *slots[i] = (void *)wrap[i];
        VirtualProtect(slots[i], 8, old, &old);
    }
    mlog("Iron Man: quick save commands wrapped");
}

static void install_save_hooks(void)
{
    install_quicksave_wrap();
    g_do_save = (do_save_fn)hook_entry(RVA(RVA_DO_SAVE), (void *)hook_do_save, 14);
    g_load_game = (load_game_fn)hook_entry(RVA(RVA_LOAD_GAME), (void *)hook_load_game, 14);
    /* End Game: the call in the pause menu's handler is pointed at a small jump placed near the
     * exe (a call can only reach 2 GB), which goes on to hook_endgame. */
    uint8_t *site = RVA(RVA_ENDGAME_SITE); /* 33 c9  e8 rel32 */
    uint8_t *thunk = (uint8_t *)alloc_near_image(PAGE_EXECUTE_READWRITE);
    int end_ok = 0;
    if (thunk && site[2] == 0xe8) {
        int32_t rel;
        memcpy(&rel, site + 3, 4);
        g_endgame = (endgame_fn)(site + 7 + rel);
        void *fn = (void *)hook_endgame;
        thunk[0] = 0x48; thunk[1] = 0xb8; memcpy(thunk + 2, &fn, 8); /* mov rax, hook_endgame */
        thunk[10] = 0xff; thunk[11] = 0xe0;                          /* jmp rax */
        FlushInstructionCache(GetCurrentProcess(), thunk, 12);
        int32_t to = (int32_t)(thunk - (site + 7));
        end_ok = write_code(site + 3, &to, 4);
    }
    mlog("Iron Man: save %s, load %s, End Game %s", g_do_save ? "hooked" : "NOT hooked",
         g_load_game ? "hooked" : "NOT hooked", end_ok ? "hooked" : "NOT hooked");
}

static int staydead_active(void)
{
    return cd_live() && g_death_mode && game_get_difficulty() == 5;
}

static int script_alive(void)
{
    return g_script_seen && GetTickCount() - g_script_ping < 10000;
}

/* Called from the detour in the death code, only when the deck's machine is active. */
static int rez_is_free(void *player_script)
{
    int diff = game_get_difficulty(); /* reads "Difficulty", which also refreshes g_rez_free */
    if (!cd_live()) return diff == 1 || diff == 5; /* the game's own rule */
    int free_ = g_rez_free >= 0 ? g_rez_free : (diff == 1 || diff == 5);
    g_rez_ok = 0;
    if (g_death_mode && diff == 5) {
        /* Stay-dead needs to know whether the rebuild can happen, so the nanites are taken
         * here; the stock code is then told it is free so it does not charge twice. */
        if (free_) g_rez_ok = 1;
        else if (g_nanites >= 0 && g_nanites < 10) {
            /* Not enough: do not even ask. Seen in the game: a player with 5 nanites who died had
             * 0 afterwards and was still not rebuilt. */
            mlog("death: %d nanites, reconstruction needs 10 - nothing taken", g_nanites);
        } else {
            void *sg = *(void **)(g_scripts + SVC_SHOCKGAME);
            int r = ((int (*)(void *, int))(*(void ***)sg)[0xc8 / 8])(sg, 10); /* PayNanites */
            if (r == 0) {
                g_rez_ok = 1;
                free_ = 1;
                int obj = *(int *)((uint8_t *)player_script + 0x10);
                ((void (*)(void *, const char *, const char *, int *, int))(*(void ***)sg)[0xf8 / 8])(
                    sg, "ResurrectUsed", "misc", &obj, 5000);
            }
        }
    }
    mlog("death: reconstruction is %s%s", free_ ? "free" : "10 nanites",
         g_death_mode && diff == 5 ? (g_rez_ok ? " (stay-dead: can rebuild)" : " (stay-dead: cannot pay)") : "");
    /* In stay-dead the stock code must not try to charge as well: whether the player is rebuilt is
     * decided by the hold (g_rez_ok), not by what the stock code notes down here. */
    if (g_death_mode && diff == 5) return 1;
    return free_;
}

typedef intptr_t (*fd_fn)(void *, void *, void *, void *);
static fd_fn g_fd_orig;
/* What the held player's script object looked like, so a stale pointer (the game rebuilds its
 * script objects when the deck changes) is never called. */
static void *g_fd_vt;
static int g_fd_obj;
/* The player script's class name: copied from the live object at a hold; until then the name
 * the game's library uses. */
static char g_fd_cls[64] = "PlayerScript";

/* Does the game still count this player object as dying? Reads the player script's own "Dying"
 * value from the script manager, the way the game's death code does. */
static int player_dying(int obj)
{
    if (!g_fd_cls[0] || !g_scripts || GetModuleHandleA(SCRIPT_DLL) != (HMODULE)g_scripts) return 0;
    void *sm = *(void **)(g_scripts + SVC_SCRIPTMAN);
    if (!sm) return 0;
    struct { int obj; int pad; const char *cls; const char *name; } key = {obj, 0, g_fd_cls, "Dying"};
    struct { int val; int pad; int type; int pad2; } mp = {0, 0, 0, 0};
    if (!((int (*)(void *, void *))(*(void ***)sm)[0xe8 / 8])(sm, &key)) return 0;
    ((void (*)(void *, void *, void *))(*(void ***)sm)[0xf0 / 8])(sm, &key, &mp);
    return mp.type == 1 && mp.val != 0;
}

/* PlayerScript data "PayRespawn" = 1: FinishDying then rebuilds at the machine. Same call the
 * stock death code makes. */
static void set_pay_respawn(void *ps)
{
    struct { int obj; int pad; const char *cls; const char *name; } key;
    struct { int val; int pad; int type; int pad2; } mp = {1, 0, 1, 0};
    key.obj = *(int *)((uint8_t *)ps + 0x10);
    key.pad = 0;
    key.cls = ((const char *(*)(void *))(*(void ***)ps)[0x18 / 8])(ps);
    key.name = "PayRespawn";
    void *sm = *(void **)(g_scripts + SVC_SCRIPTMAN);
    ((void (*)(void *, void *, void *))(*(void ***)sm)[0xf8 / 8])(sm, &key, &mp);
}

static intptr_t hook_finish_dying(void *ps, void *a, void *b, void *c)
{
    if (!staydead_active()) {
        g_holding = 0;
        /* Single player: without "PayRespawn" this call ends the game. */
        if (cd_live() && !run_is_coop() && iron_now() == IRON_HARDCORE && !pay_respawn_set(ps)) {
            mlog("Hardcore: the player died for good");
            hardcore_wipe(0);
        }
        return g_fd_orig(ps, a, b, c);
    }
    if (g_release) {
        int kind = g_release;
        g_release = 0;
        g_holding = 0;
        g_fd_this = NULL;
        if (kind == 1) set_pay_respawn(ps);
        mlog("stay-dead: released (%s)", kind == 1 ? "at the reconstruction machine" : "at the level's respawn point");
        return g_fd_orig(ps, a, b, c);
    }
    if (g_rez_ok) {
        g_rez_ok = 0;
        g_holding = 0;
        mlog("stay-dead: machine active and paid - rebuilt as usual");
        return g_fd_orig(ps, a, b, c);
    }
    if (!script_alive()) {
        mlog("stay-dead: the script part (custom_difficulty.kpf) is not running - respawning as usual");
        g_holding = 0;
        return g_fd_orig(ps, a, b, c);
    }
    if (!g_holding) mlog("stay-dead: player held dead until revived");
    g_rehold = 0;
    g_holding = 1;
    g_fd_this = ps;
    g_fd_vt = *(void **)ps;
    g_fd_obj = *(int *)((uint8_t *)ps + 0x10);
    const char *cls = ((const char *(*)(void *))(*(void ***)ps)[0x18 / 8])(ps);
    if (cls && strlen(cls) < sizeof g_fd_cls) strcpy(g_fd_cls, cls);
    return 0;
}

/* Local calls from the script part: Quest.Get("CDX_<what>"). */
/* Mouse movement for the spectator camera. Scripts cannot see it: in mouse-look the cursor is
 * pinned to the middle of the screen. The game reads movement from SDL, so its import of
 * SDL_GetRelativeMouseState is wrapped and the movement it reports is also added up here. */
typedef uint32_t (*sdl_rel_fn)(float *, float *);
static sdl_rel_fn g_sdl_rel;
static float g_mx, g_my;
static DWORD g_rel_tick;
static int g_mouse_state; /* 0 not tried, 1 ready, -1 unavailable */

static uint32_t hook_sdl_rel(float *x, float *y)
{
    float fx = 0, fy = 0;
    uint32_t r = g_sdl_rel(&fx, &fy);
    g_mx += fx;
    g_my += fy;
    g_rel_tick = GetTickCount();
    if (x) *x = fx;
    if (y) *y = fy;
    return r;
}

static void mouse_init(void)
{
    if (g_mouse_state) return;
    g_mouse_state = -1;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    void *real = sdl ? (void *)GetProcAddress(sdl, "SDL_GetRelativeMouseState") : NULL;
    if (!real) { mlog("spectator mouse: SDL_GetRelativeMouseState not found"); return; }
    g_sdl_rel = (sdl_rel_fn)real;
    g_mouse_state = 1;
    int n = 0;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(g_exe + ((IMAGE_DOS_HEADER *)g_exe)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress) {
        for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(g_exe + dir.VirtualAddress);
             d->Name; d++) {
            void **t = (void **)(g_exe + d->FirstThunk);
            for (; *t; t++) {
                if (*t != real) continue;
                DWORD old;
                if (VirtualProtect(t, sizeof *t, PAGE_READWRITE, &old)) {
                    *t = (void *)hook_sdl_rel;
                    VirtualProtect(t, sizeof *t, old, &old);
                    n++;
                }
            }
        }
    }
    mlog("spectator mouse: ready (%d import%s wrapped)", n, n == 1 ? "" : "s");
}

/* Movement since the last call, in pixels. axis 0 = x, 1 = y. */
static int mouse_take(int axis)
{
    mouse_init();
    if (g_mouse_state != 1) return 0;
    if (GetTickCount() - g_rel_tick > 150) {
        /* The game is not reading the mouse this way right now: read it ourselves. */
        float fx = 0, fy = 0;
        g_sdl_rel(&fx, &fy);
        g_mx += fx;
        g_my += fy;
    }
    float *a = axis ? &g_my : &g_mx;
    int v = (int)*a;
    *a -= (float)v;
    return v;
}

/* Buttons and keys for the spectator, read from the game's input library so they work in
 * mouse-look, where the script layer gets no clicks. Bits: 1 left button, 2 right button, 4 R,
 * 8 Space. 0 while the game window does not have the keyboard. */
static int input_state(void)
{
    static int tried;
    static uint32_t (*mouse_state)(float *, float *);
    static const uint8_t *(*key_state)(int *);
    static void *(*key_focus)(void);
    if (!tried) {
        tried = 1;
        HMODULE sdl = GetModuleHandleA("SDL3.dll");
        if (sdl) {
            mouse_state = (void *)GetProcAddress(sdl, "SDL_GetMouseState");
            key_state = (void *)GetProcAddress(sdl, "SDL_GetKeyboardState");
            key_focus = (void *)GetProcAddress(sdl, "SDL_GetKeyboardFocus");
        }
        mlog("spectator input: %s", mouse_state && key_state ? "ready" : "SDL functions not found");
    }
    if (!mouse_state || !key_state) return 0;
    if (key_focus && !key_focus()) return 0;
    int n = 0, out = 0;
    uint32_t b = mouse_state(NULL, NULL);
    const uint8_t *k = key_state(&n);
    if (b & 1) out |= 1;      /* SDL_BUTTON_LMASK */
    if (b & 4) out |= 2;      /* SDL_BUTTON_RMASK */
    if (k && n > 44) {
        if (k[21]) out |= 4;  /* SDL_SCANCODE_R */
        if (k[44]) out |= 8;  /* SDL_SCANCODE_SPACE */
    }
    return out;
}

/* The newest save of the co-op session being played, as the slot number the game's own
 * shk_load_game command takes: -1 the autosave, -2 the quicksave, 0.. a numbered save. Returned
 * plus 100 so that 0 can mean "none found". The game names these files
 * <saves>\<prefix>mpses<session>-auto.sav, -quick.sav and -<n>.sav. */
static int last_save_slot(void)
{
    char dir[MAX_PATH], pat[MAX_PATH + 64], prefix[64] = "";
    DWORD n = GetEnvironmentVariableA("USERPROFILE", dir, sizeof dir);
    if (!n || n > sizeof dir - 80) return 0;
    strcat(dir, "\\Saved Games\\Nightdive Studios\\System Shock 2 Remastered\\");
    int session = *(int *)RVA(RVA_MP_SESSION);
    const char *pre = *(const char **)RVA(RVA_USER_PREFIX);
    MEMORY_BASIC_INFORMATION mi;
    if (pre && VirtualQuery(pre, &mi, sizeof mi) && mi.State == MEM_COMMIT && strnlen(pre, 60) < 60)
        strcpy(prefix, pre);
    if (session < 0 || session > 999) return 0;
    char head[96];
    snprintf(head, sizeof head, "mpses%d-", session);
    snprintf(pat, sizeof pat, "%s%s%s*.sav", dir, prefix, head);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) { mlog("reload: no saves match %s", pat); return 0; }
    int best = 0;
    FILETIME best_time = {0, 0};
    char best_name[MAX_PATH] = "";
    do {
        const char *tail = fd.cFileName + strlen(head);
        if (strlen(fd.cFileName) <= strlen(head)) continue;
        int slot;
        if (!strncmp(tail, "auto.", 5)) slot = -1;
        else if (!strncmp(tail, "quick.", 6)) slot = -2;
        else if (tail[0] >= '0' && tail[0] <= '9') slot = atoi(tail);
        else continue;
        if (!best || CompareFileTime(&fd.ftLastWriteTime, &best_time) > 0) {
            best = slot + 100;
            best_time = fd.ftLastWriteTime;
            strcpy(best_name, fd.cFileName);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    mlog("reload: newest save of this session is %s", best ? best_name : "(none)");
    return best;
}

/* Load a save the way the in-game Load menu does (its DoLoad(int slot)): in co-op that sends the
 * save to every player and loads it for all of them. The game's shk_load_game console command is
 * the single-player load and leaves the other players behind. */
static int mp_load(int slot)
{
    static const uint8_t expect[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x89, 0x4c, 0x24, 0x08, 0x57,
                                     0x48, 0x83, 0xec, 0x60, 0x8b, 0xf9};
    if (slot < -2 || slot > 99) return 0;
    if (memcmp(RVA(RVA_DO_LOAD), expect, sizeof expect)) {
        mlog("reload: this version of the game is not the one this mod knows - not loading");
        return 0;
    }
    mlog("reload: loading save slot %d for everyone", slot);
    ((void (*)(int))RVA(RVA_DO_LOAD))(slot);
    return 1;
}

/* Take the reconstruction cost from this machine's player: the same call the game's own death
 * code makes. 1 when paid. */
static int pay_nanites(int amount)
{
    if (amount < 1 || amount > 10) return 0;
    if (g_nanites >= 0 && g_nanites < amount) {
        mlog("reconstruction: %d nanites, %d needed - nothing taken", g_nanites, amount);
        return 0;
    }
    if (!g_scripts || GetModuleHandleA(SCRIPT_DLL) != (HMODULE)g_scripts) return 0;
    void *sg = *(void **)(g_scripts + SVC_SHOCKGAME);
    if (!sg) return 0;
    int r = ((int (*)(void *, int))(*(void ***)sg)[0xc8 / 8])(sg, amount);
    mlog("reconstruction: paying %d nanites %s (result %d)", amount, r == 0 ? "succeeded" : "failed", r);
    return r == 0;
}

static int script_call(const char *what)
{
    if (!strcmp(what, "ping")) {
        if (!g_script_seen) mlog("script part connected");
        g_script_seen = 1;
        g_script_ping = GetTickCount();
        /* The script pings every frame. Use it to keep the settings in step with the session:
         * nothing else reads "Difficulty" often enough, least of all on a joining machine. */
        static DWORD last_sync;
        if (g_script_ping - last_sync >= 500) {
            last_sync = g_script_ping;
            void *q = quest_iface();
            if (q && g_q_exists(q, "Difficulty")) {
                int d = g_q_get(q, "Difficulty");
                if (d >= 1 && d <= 5) sync_from_save(q, d);
            }
        }
        return 1;
    }
    if (!strcmp(what, "mode")) return g_fd_orig && staydead_active();
    if (!strcmp(what, "holding")) return g_holding;
    if (!strcmp(what, "host")) return g_lobby_host == 1;
    if (!strncmp(what, "dying_", 6)) return player_dying(atoi(what + 6));
    if (!strcmp(what, "rehold")) {
        if (g_rehold && GetTickCount() - g_rehold_tick > 30000) g_rehold = 0;
        return g_rehold;
    }
    if (!strcmp(what, "rezcost")) { game_get_difficulty(); return g_rez_free == 1 ? 0 : 10; }
    if (!strcmp(what, "release1")) { g_release = 1; return 1; }
    if (!strcmp(what, "release2")) { g_release = 2; return 1; }
    if (!strcmp(what, "force")) {
        /* The timer the script set did not reach the game's player script: call it directly,
         * but only if the remembered object still looks like a script of that library. */
        if (!g_holding || !g_fd_this || !g_release || !g_scripts) return 0;
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(g_fd_this, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
        uint8_t *vt = *(uint8_t **)g_fd_this;
        if (vt < g_scripts || vt > g_scripts + 0x200000) return 0;
        if ((void *)vt != g_fd_vt || *(int *)((uint8_t *)g_fd_this + 0x10) != g_fd_obj) {
            mlog("stay-dead: the held player's script object changed - not forcing");
            return 0;
        }
        mlog("stay-dead: forcing the respawn");
        hook_finish_dying(g_fd_this, NULL, NULL, NULL);
        return 1;
    }
    if (!strcmp(what, "iron")) return iron_now();
    if (!strncmp(what, "ironst_", 7)) return iron_report(atoi(what + 7));
    if (!strncmp(what, "deadn_", 6)) { g_dead_count = atoi(what + 6); return 1; }
    if (!strcmp(what, "diffchg")) { /* how often the host has changed this co-op game's difficulty */
        void *q = quest_iface();
        int n = q && g_q_exists(q, "CDiffChg") ? g_q_get(q, "CDiffChg") : 0;
        if (q) quest_release(q);
        return n;
    }
    if (!strcmp(what, "diffcode")) {
        float v[NPARAM];
        int on = 0, death = 0;
        return run_read(v, &on, &death) ? run_code(v, on, death) : 5;
    }
    if (!strncmp(what, "ironme_", 7)) { g_me_obj = atoi(what + 7); return 1; }
    if (!strcmp(what, "wipe")) {
        /* Co-op, everyone is dead: the host deletes the session's saves. */
        if (iron_now() != IRON_HARDCORE || !am_host()) return 0;
        mlog("Hardcore: the whole team is dead");
        hardcore_wipe(1);
        return 1;
    }
    if (!strcmp(what, "lastslot")) return last_save_slot();
    if (!strncmp(what, "mpload_", 7)) return mp_load(atoi(what + 7) - 100);
    if (!strcmp(what, "keys")) return input_state();
    if (!strcmp(what, "pay")) return pay_nanites(10);
    if (!strncmp(what, "pay_", 4)) return pay_nanites(atoi(what + 4));
    if (!strncmp(what, "nan_", 4)) { g_nanites = atoi(what + 4); return 1; }
    if (!strcmp(what, "mdx")) return mouse_take(0);
    if (!strcmp(what, "mdy")) return mouse_take(1);
    if (!strcmp(what, "reset")) { g_holding = 0; g_release = 0; g_fd_this = NULL; return 1; }
    return 0;
}

static void install_death_hooks(void)
{
    static const uint8_t at_site[] = {0x48, 0x8b, 0x0d, 0xc8, 0x30, 0x0b, 0x00, 0x48, 0x8b, 0x01,
                                      0x48, 0x8d, 0x15, 0xd6, 0xe4, 0x06, 0x00, 0xff, 0x50, 0x40,
                                      0x83, 0xf8, 0x01, 0x0f, 0x84};
    static const uint8_t at_paid[] = {0x48, 0x8b, 0x0d, 0x3e, 0x30, 0x0b, 0x00};
    static const uint8_t at_free[] = {0xc7, 0x45, 0xd7, 0x01, 0x00, 0x00, 0x00};
    static const uint8_t at_fd[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54,
                                    0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec};
    /* The script library is loaded when a game starts, so this is tried again from then on. */
    /* The game unloads the library between games and loads a fresh copy for the next one, so
     * the patch is checked every time and put back when the code is the original again. */
    static int unknown_logged;
    uint8_t *m = (uint8_t *)GetModuleHandleA(SCRIPT_DLL);
    if (!m) { g_scripts = NULL; return; }
    if (m[REZ_SITE] == 0x48 && m[REZ_SITE + 1] == 0x89 && m[REZ_SITE + 2] == 0xf9 &&
        m[REZ_SITE + 3] == 0x48 && m[REZ_SITE + 4] == 0xb8 && g_scripts == m)
        return; /* our patch is in place */
    if (unknown_logged) return;
    if (g_holding) {
        g_rehold = 1;
        g_rehold_tick = GetTickCount();
        mlog("stay-dead: the game reloaded its scripts while a player was held - the hold will be retaken");
    }
    g_holding = 0;
    if (memcmp(m + REZ_SITE, at_site, sizeof at_site) || memcmp(m + REZ_PAID, at_paid, sizeof at_paid) ||
        memcmp(m + REZ_FREE, at_free, sizeof at_free) || memcmp(m + FD_ENTRY, at_fd, sizeof at_fd)) {
        mlog("death settings: %s is not the version this mod knows - they have no effect", SCRIPT_DLL);
        unknown_logged = 1;
        return;
    }
    g_scripts = m;
    uint8_t code[28];
    void *fn = (void *)rez_is_free;
    code[0] = 0x48; code[1] = 0x89; code[2] = 0xf9;                /* mov rcx, rdi (the script object) */
    code[3] = 0x48; code[4] = 0xb8; memcpy(code + 5, &fn, 8);      /* mov rax, rez_is_free */
    code[13] = 0xff; code[14] = 0xd0;                              /* call rax */
    code[15] = 0x85; code[16] = 0xc0;                              /* test eax, eax */
    int32_t d1 = REZ_FREE - (REZ_SITE + 23), d2 = REZ_PAID - (REZ_SITE + 28);
    code[17] = 0x0f; code[18] = 0x85; memcpy(code + 19, &d1, 4);   /* jne free */
    code[23] = 0xe9; memcpy(code + 24, &d2, 4);                    /* jmp paid */
    mlog(write_code(m + REZ_SITE, code, sizeof code) ? "reconstruction cost: death code patched"
                                                     : "WARNING: reconstruction cost patch failed");
    g_fd_orig = (fd_fn)hook_entry(m + FD_ENTRY, (void *)hook_finish_dying, 16);
    mlog(g_fd_orig ? "stay-dead: respawn code hooked" : "WARNING: stay-dead hook failed");
}

static void install_redirect(void)
{
    if (g_redirected || !g_shadow) return;
    install_death_hooks();
    fill_shadow_stock();
    int ok = 1;
    for (int i = 0; i < NIMGREL; i++) {
        int32_t disp = (int32_t)((uint8_t *)&g_shadow->col[g_b->imgrel[i].col][0] - g_exe);
        ok &= write_code(RVA(g_b->imgrel[i].disp_rva), &disp, 4);
    }
    for (int i = 0; i < NRIPREL; i++) {
        uint8_t *next = RVA(g_b->riprel[i].disp_rva) + 4;
        int32_t disp = (int32_t)((uint8_t *)&g_shadow->col[g_b->riprel[i].col][0] - next);
        ok &= write_code(RVA(g_b->riprel[i].disp_rva), &disp, 4);
    }
    g_redirected = 1;
    mlog(ok ? "difficulty table readers redirected (10 sites)" : "WARNING: some table readers were not redirected");
}

/* ------------------------------------------------------------------------------------
 * game functions
 * ---------------------------------------------------------------------------------- */
static int game_get_difficulty(void)
{
    if (!*(void **)RVA(RVA_APP_AGGREGATE)) return *(int *)RVA(RVA_PENDING_DIFF);
    return ((int (*)(void))RVA(RVA_GET_DIFFICULTY))();
}

static void game_set_difficulty(int d)
{
    if (!*(void **)RVA(RVA_APP_AGGREGATE)) return;
    ((void (*)(int))RVA(RVA_SET_DIFFICULTY))(d);
}

/* Tells the menu system that every variable of the options model may have changed. */
static void dirty_all(void)
{
    void *mgr = RVA(RVA_UI_MANAGER);
    void **vt = *(void ***)mgr;
    if (!vt) return;
    ((void *(*)(void *))vt[0x70 / 8])(mgr);
    struct { const char *p; size_t n; } name = {"shock2_options", 14};
    void *handle[4] = {0, 0, 0, 0};
    ((void (*)(void *, void *, void *))RVA(RVA_GET_MODEL))(NULL, handle, &name);
    if (handle[0]) ((void (*)(void *))RVA(RVA_DIRTY_ALL))(handle);
}

/* ------------------------------------------------------------------------------------
 * menu logic
 * ---------------------------------------------------------------------------------- */

/* Custom stays selected only while the game's difficulty is the one we set for it. The
 * game has other ways to change difficulty (keyboard shortcuts in the New Game menu). */
static void normalize(void)
{
    if (!g_booted) {
        g_booted = 1;
        /* The game starts with its own remembered difficulty; put back ours. */
        if (g_on) game_set_difficulty(g_base);
    }
    if (g_on && game_get_difficulty() != g_base) {
        g_on = 0;
        mlog("menu: a standard difficulty was chosen - custom turned off");
    }
}

static int current_standard(void)
{
    int d = game_get_difficulty();
    return (d >= 1 && d <= 5) ? d : 2;
}

static float effective(int p)
{
    if (g_ctx_mp) return g_mp_on ? g_mp_cur[p] : preset(5, p);
    return g_on ? g_cur[p] : preset(current_standard(), p);
}

static void apply_menu_change(void)
{
    int exact = find_exact(g_cur), tier = find_tier(g_cur);
    int on = !(exact >= 1 && exact <= 4);
    int base = on ? (tier ? tier : 1) : exact;
    int was_on = g_on, was_base = g_base;
    g_on = on;
    g_base = base;

    /* In a running single-player game: store in the campaign first, then change the
     * difficulty, so the two never disagree when the game next reads them. */
    int multiplayer = 0;
    void *q = quest_iface();
    if (q) {
        if (g_q_exists(q, "Difficulty")) {
            int d = g_q_get(q, "Difficulty");
            if (d == 5) multiplayer = 1;
            else if (d >= 1 && d <= 4) write_vars(q, on, base, g_cur);
        }
        quest_release(q);
    }
    if (!multiplayer) {
        game_set_difficulty(base);
        if (game_get_difficulty() != base) mlog("menu: the game did not accept difficulty %d", base);
    }
    if (on) {
        memcpy(g_last, g_cur, sizeof g_last);
        g_have_last = 1;
    }
    if (on != was_on || base != was_base)
        mlog("menu: %s%s", DIFF_NAME[base], on ? (exact == 5 ? " (Multiplayer)" : tier ? " (Custom)" : " (Custom, below Easy)") : "");
    save_cfg();
    dirty_all();
}

/* What the preset selector of the dialog shows: 1..5, or 0 for custom values. */
/* Co-op lobby selection. The respawn type is part of it: the Multiplayer preset respawns on
 * the level, the four standard difficulties have no respawn (in co-op: stay dead until revived). */
static int mp_exact(void)
{
    int e = g_mp_on ? find_exact(g_mp_cur) : 5;
    if (e == 5) return g_mp_death ? 0 : 5;
    return g_mp_death ? e : 0;
}

/* Respawning on the level is easier than any standard difficulty allows. */
static int mp_tier(void)
{
    if (!g_mp_death) return 0;
    if (!g_mp_on) { float v[NPARAM]; for (int p = 0; p < NPARAM; p++) v[p] = preset(5, p); return find_tier(v); }
    return find_tier(g_mp_cur);
}

static int current_preset(void)
{
    if (g_ctx_mp) return mp_exact();
    if (!g_on) return current_standard();
    return find_exact(g_cur) == 5 ? 5 : 0;
}

/* ---- the host changes the difficulty of a running co-op game (g_ctx_mp == 2) ----
 * The page edits the same selection as the lobby's, filled from the running game when it opens;
 * the lobby's own selection is put aside and comes back with the next lobby. A change is written
 * into the campaign variables a second after the last one (a dragged slider makes dozens), and the
 * engine sends those to the other players. "CDiffChg" counts the changes: it is written last, and
 * every machine's script part tells its player when it goes up. */
static struct { int held, on, death, iron; float v[NPARAM]; } g_lobby_sel;

static void lobby_sel_restore(void)
{
    if (!g_lobby_sel.held) return;
    g_lobby_sel.held = 0;
    g_mp_on = g_lobby_sel.on;
    g_mp_death = g_lobby_sel.death;
    g_mp_iron = g_lobby_sel.iron;
    memcpy(g_mp_cur, g_lobby_sel.v, sizeof g_mp_cur);
}

/* Reads a running co-op game's settings. 0 when no co-op game is running. */
static int run_read(float *v, int *on, int *death)
{
    void *q = quest_iface();
    if (!q) return 0;
    int ok = g_q_exists(q, "Difficulty") && g_q_get(q, "Difficulty") == 5;
    if (ok) {
        *on = g_q_exists(q, "CDiffOn") && g_q_get(q, "CDiffOn");
        *death = g_q_exists(q, "CDiffDeath") && g_q_get(q, "CDiffDeath") == 1;
        for (int p = 0; p < NPARAM; p++) {
            v[p] = preset(5, p);
            if (*on && g_q_exists(q, P_QVAR[p])) v[p] = tidy(p, (float)g_q_get(q, P_QVAR[p]) / 100.0f);
        }
    }
    quest_release(q);
    return ok;
}

static void run_open(void)
{
    run_flush();
    float v[NPARAM];
    int on = 0, death = 0;
    if (!am_host() || !run_read(v, &on, &death)) { g_ctx_mp = 0; return; }
    if (!g_lobby_sel.held) {
        g_lobby_sel.held = 1;
        g_lobby_sel.on = g_mp_on;
        g_lobby_sel.death = g_mp_death;
        g_lobby_sel.iron = g_mp_iron;
        memcpy(g_lobby_sel.v, g_mp_cur, sizeof g_mp_cur);
    }
    memcpy(g_mp_cur, v, sizeof g_mp_cur);
    g_mp_on = on && find_exact(v) != 5;
    g_mp_death = death;
    g_mp_iron = iron_now();
    g_ctx_mp = 2;
}

/* "Stay dead" is not switched under a player who is dead, and Hardcore needs it. */
static int run_death_locked(void)
{
    return g_ctx_mp == 2 && (g_dead_count > 0 || g_mp_iron == IRON_HARDCORE);
}

static void run_touch(void)
{
    if (g_ctx_mp != 2) return;
    g_run_dirty = 1;
    g_run_tick = GetTickCount();
}

static void run_flush(void)
{
    if (!g_run_dirty) return;
    g_run_dirty = 0;
    if (!g_lobby_sel.held || !am_host()) return;
    void *q = quest_iface();
    if (!q) return;
    if (g_q_exists(q, "Difficulty") && g_q_get(q, "Difficulty") == 5) {
        if (g_mp_on) write_vars(q, 1, 5, g_mp_cur);
        else q_put(q, "CDiffOn", 0);
        q_put(q, "CDiffDeath", g_mp_death);
        if (mp_tier() != 4 && g_q_exists(q, "CDiffImpossible") && g_q_get(q, "CDiffImpossible")) {
            q_put(q, "CDiffImpossible", 0);
            mlog("co-op game: went below Impossible - Deus Ex Machina can no longer be earned in this session");
        }
        q_put(q, "CDiffChg", (g_q_exists(q, "CDiffChg") ? g_q_get(q, "CDiffChg") : 0) + 1);
        g_stamp_pending = 0; /* the lobby's choice must not be written over this */
        g_last_rebroadcast = GetTickCount();
        char name[64];
        mp_name(name, sizeof name);
        mlog("co-op game: the host changed the difficulty to %s, dead players %s", name,
             g_mp_death ? "stay dead until revived" : "respawn on the level");
    }
    quest_release(q);
}

/* The running co-op game's difficulty for the script part's message: a standard difficulty 1..5,
 * 10 + a standard difficulty for "(Custom)", 0 for plain "Custom". */
static int run_code(const float *v, int on, int death)
{
    int exact = on ? find_exact(v) : 5;
    if (exact == 5 && !death) return 5;
    if (!death) return 0;
    if (exact && exact != 5) return exact;
    int tier = find_tier(v);
    return tier ? 10 + tier : 0;
}

static void run_name(char *out, size_t n)
{
    float v[NPARAM];
    int on = 0, death = 0;
    if (g_run_dirty) { mp_name(out, n); return; }
    if (!run_read(v, &on, &death)) { snprintf(out, n, "Multiplayer"); return; }
    int c = run_code(v, on, death);
    if (c >= 10) snprintf(out, n, "%s (Custom)", DIFF_NAME[c - 10]);
    else snprintf(out, n, "%s", c == 5 ? "Multiplayer" : c ? DIFF_NAME[c] : "Custom");
    name_add_iron(out, n, iron_now());
}

/* Co-op lobby: nothing is applied until the host starts the game. */
static void mp_menu_change(void)
{
    int was = g_mp_on;
    g_mp_on = find_exact(g_mp_cur) != 5;
    if (g_mp_on != was) mlog("co-op menu: %s", g_mp_on ? "custom settings" : "standard Multiplayer settings");
    run_touch();
    dirty_all();
}

static void menu_set_param(int p, float v)
{
    if (g_ctx_mp) {
        v = tidy(p, v);
        if (same(v, effective(p))) return;
        if (!g_mp_on)
            for (int k = 0; k < NPARAM; k++) g_mp_cur[k] = preset(5, k);
        g_mp_cur[p] = v;
        mp_menu_change();
        return;
    }
    normalize();
    v = tidy(p, v);
    /* The menu also calls setters when it only refreshes a control: nothing to do then. */
    if (same(v, effective(p))) return;
    if (!g_on)
        for (int k = 0; k < NPARAM; k++) g_cur[k] = preset(current_standard(), k);
    g_cur[p] = v;
    apply_menu_change();
}

/* t = 1..5: a standard difficulty. t = 0: the last custom values the player made. */
static void menu_set_preset(int t)
{
    if (g_ctx_mp) {
        if (t < 1 || t > 5 || t == current_preset()) return;
        for (int k = 0; k < NPARAM; k++) g_mp_cur[k] = preset(t, k);
        if (!run_death_locked()) g_mp_death = t != 5;
        mp_fix_iron();
        mlog("co-op menu: preset %s, dead players %s", DIFF_NAME[t],
             g_mp_death ? "stay dead until revived" : "respawn on the level");
        mp_menu_change();
        return;
    }
    normalize();
    if (t == current_preset()) return;
    if (t == 0) {
        if (!g_have_last) { dirty_all(); return; }
        memcpy(g_cur, g_last, sizeof g_cur);
    } else if (t >= 1 && t <= 5) {
        for (int k = 0; k < NPARAM; k++) g_cur[k] = preset(t, k);
    } else {
        return;
    }
    apply_menu_change();
}

/* Adds " (Iron Man)" or " (Hardcore)" to a difficulty name. */
static void name_add_iron(char *out, size_t n, int iron)
{
    size_t len = strlen(out);
    if (iron == IRON_ON) snprintf(out + len, n - len, " (Iron Man)");
    else if (iron == IRON_HARDCORE) snprintf(out + len, n - len, " (Hardcore)");
}

/* Hardcore needs a death that is final, which co-op only has with "stay dead until revived". */
static void mp_fix_iron(void)
{
    if (g_mp_iron == IRON_HARDCORE && !g_mp_death) {
        g_mp_iron = IRON_ON;
        mlog("co-op menu: Hardcore needs \"stay dead until revived\" - changed to Iron Man");
    }
}

/* The Iron Man choice the menus show: the running game's own while one is being played (it can
 * no longer be changed then), otherwise the choice for the next new game. */
static int menu_iron(void)
{
    if (g_ctx_mp) return g_mp_iron;
    return g_in_game ? iron_now() : g_iron;
}

static void mp_name(char *out, size_t n)
{
    int exact = mp_exact(), tier = mp_tier();
    if (exact == 5) snprintf(out, n, "Multiplayer");
    else if (exact) snprintf(out, n, "%s", DIFF_NAME[exact]);
    else if (tier) snprintf(out, n, "%s (Custom)", DIFF_NAME[tier]);
    else snprintf(out, n, "Custom");
    name_add_iron(out, n, g_mp_iron);
}

static void menu_name(char *out, size_t n)
{
    if (g_ctx_mp) { mp_name(out, n); return; }
    if (!g_on) snprintf(out, n, "%s", DIFF_NAME[current_standard()]);
    else {
        int exact = find_exact(g_cur), tier = find_tier(g_cur);
        if (exact == 5) snprintf(out, n, "%s (Multiplayer)", DIFF_NAME[tier ? tier : 1]);
        else if (tier) snprintf(out, n, "%s (Custom)", DIFF_NAME[tier]);
        else snprintf(out, n, "Custom"); /* easier than Easy somewhere */
    }
    name_add_iron(out, n, menu_iron());
}

/* ------------------------------------------------------------------------------------
 * menu variables: getters and setters in the form the game's BindFunc expects
 *
 * BindFunc takes two MSVC std::function objects by value. A std::function is 64 bytes:
 * 56 bytes of storage and a pointer to the implementation object, which for a small
 * callable lives in that storage. The implementation object starts with a vtable:
 *   0 _Copy(where)  1 _Move(where)  2 _Do_call(arg)  3 _Target_type()
 *   4 _Delete_this(bool)  5 _Get()
 * ---------------------------------------------------------------------------------- */
enum {
    V_ON = NPARAM, /* 1 while custom is selected */
    V_STOCK,       /* the standard difficulty, or 0 while custom or Iron Man is selected */
    V_PRESET,      /* dialog: preset selector (0 = custom) */
    V_MP,          /* 1 while the dialog was opened from the co-op lobby */
    V_NAME,        /* text: "Hard", "Hard (Custom)", "Hard (Multiplayer)", "Custom" */
    V_MPNAME,      /* text: the co-op lobby selection, whichever dialog is open */
    V_DEATH,       /* co-op lobby: 1 = dead players stay dead until revived */
    V_REZON,       /* tickbox: reconstruction costs 10 nanites */
    V_IRON,        /* dialog: 0 normal saving, 1 Iron Man, 2 Hardcore */
    V_IRONLIVE,    /* the same for the game being played (pause menu) */
    V_LOCKED,      /* 1 while a single-player game is running: Iron Man can no longer be changed */
    V_ASFIGHT,     /* tickboxes: autosave after a fight, */
    V_ASOBJ,       /* when an objective changes, */
    V_ASINV,       /* when something is picked up or used, */
    V_ASSPEND,     /* when nanites or cyber modules are spent (keep these four together) */
    V_RUN,         /* 1 while the dialog is the host's in a running co-op game */
    V_DEATHLOCK,   /* 1 while "stay dead" cannot be changed there */
    V_RUNNAME,     /* text: the running co-op game's difficulty */
    V_ANY,         /* 1 while custom values or Iron Man / Hardcore are chosen for a new game */
    NVAR
};
static const char *const VAR_NAME[NVAR] = {
    "cd_cost", "cd_hp", "cd_hp_end", "cd_psi", "cd_psi_stat", "cd_loot", "cd_repl", "cd_rez",
    "cd_on", "cd_stock", "cd_preset", "cd_mp", "cd_name", "cd_mp_name", "cd_death", "cd_rez_on",
    "cd_iron", "cd_iron_live", "cd_locked", "cd_as_fight", "cd_as_obj", "cd_as_inv", "cd_as_spend",
    "cd_run", "cd_dlock", "cd_run_name", "cd_any",
};

typedef struct { void **vtbl; intptr_t var; } fimpl_t;
typedef struct { union { fimpl_t impl; uint8_t space[56]; } u; void *ptr; } msfunc_t;
typedef struct { union { char buf[16]; char *ptr; } u; size_t size; size_t cap; } msstring_t;

/* Rml::Variant: type tag in the first 8 bytes, 32 bytes of data after it. */
#define VARIANT_FLOAT 0x66
#define VARIANT_STRING 0x73

/* Rml::Variant::BOOL is 'B'. A tickbox's view asks for a bool; a float there reads as false. */
static void variant_set_bool(void *variant, int b)
{
    ((void (*)(void *))RVA(RVA_VARIANT_CLEAR))(variant);
    *(uint8_t *)((uint8_t *)variant + 8) = b ? 1 : 0;
    *(uint64_t *)variant = 0x42;
}

static void variant_set_float(void *variant, float f)
{
    ((void (*)(void *))RVA(RVA_VARIANT_CLEAR))(variant);
    *(float *)((uint8_t *)variant + 8) = f;
    *(uint64_t *)variant = VARIANT_FLOAT;
}

static void variant_set_string(void *variant, const char *s)
{
    ((void (*)(void *))RVA(RVA_VARIANT_CLEAR))(variant);
    msstring_t *dst = (msstring_t *)((uint8_t *)variant + 8);
    size_t n = strlen(s);
    if (n > 63) n = 63;
    if (n <= 15) {
        memset(dst, 0, sizeof *dst);
        memcpy(dst->u.buf, s, n);
        dst->cap = 15;
    } else {
        /* Freed later by the game, so it has to come from the game's allocator. The sizes are
         * the ones MSVC's std::string itself uses (capacity 31 or 63, one more byte allocated). */
        size_t cap = n <= 31 ? 31 : 63;
        char *mem = ((char *(*)(size_t))RVA(RVA_OPERATOR_NEW))(cap + 1);
        memcpy(mem, s, n);
        mem[n] = 0;
        dst->u.ptr = mem;
        dst->cap = cap;
    }
    dst->size = n;
    *(uint64_t *)variant = VARIANT_STRING;
}

static void get_call(fimpl_t *self, void *variant)
{
    int var = (int)self->var;
    if (!g_ctx_mp) normalize();
    if (var < NPARAM) { variant_set_float(variant, effective(var)); return; }
    switch (var) {
    case V_ON: variant_set_float(variant, (float)g_on); break;
    case V_MP: variant_set_float(variant, (float)(g_ctx_mp != 0)); break;
    case V_RUN: variant_set_float(variant, (float)(g_ctx_mp == 2)); break;
    case V_DEATHLOCK: variant_set_float(variant, (float)run_death_locked()); break;
    case V_DEATH: variant_set_float(variant, (float)g_mp_death); break;
    case V_REZON: variant_set_bool(variant, effective(P_REZ) >= 5.0f); break;
    /* With Iron Man chosen the page shows our own line ("Normal (Iron Man)") in place of the
     * standard difficulty's help text, which sits in the same spot. */
    case V_STOCK: variant_set_float(variant, g_on || menu_iron() ? 0.0f : (float)current_standard()); break;
    case V_PRESET: variant_set_float(variant, (float)current_preset()); break;
    case V_IRON: variant_set_float(variant, (float)menu_iron()); break;
    case V_IRONLIVE: variant_set_float(variant, (float)iron_now()); break;
    case V_LOCKED: variant_set_float(variant, (float)(g_ctx_mp == 2 || (!g_ctx_mp && g_in_game))); break;
    case V_ASFIGHT: case V_ASOBJ: case V_ASINV: case V_ASSPEND:
        variant_set_bool(variant, g_as[menu_iron() != IRON_OFF] >> (var - V_ASFIGHT) & 1);
        break;
    case V_ANY: variant_set_float(variant, (float)(g_on || menu_iron())); break;
    case V_NAME: {
        char name[64];
        menu_name(name, sizeof name);
        variant_set_string(variant, name);
        break;
    }
    case V_RUNNAME: {
        char name[64];
        run_name(name, sizeof name);
        variant_set_string(variant, name);
        break;
    }
    case V_MPNAME: {
        char name[64];
        mp_name(name, sizeof name);
        variant_set_string(variant, name);
        break;
    }
    default: variant_set_float(variant, 0.0f);
    }
}

static int is_tickbox(int var) { return var == V_REZON || (var >= V_ASFIGHT && var <= V_ASSPEND); }

static void set_tickbox(int var, int on)
{
    if (var == V_REZON) {
        mlog("menu: reconstruction tickbox %s", on ? "ticked" : "cleared");
        menu_set_param(P_REZ, on ? 10.0f : 0.0f);
        return;
    }
    int set = menu_iron() != IRON_OFF, bit = 1 << (var - V_ASFIGHT);
    int now = on ? g_as[set] | bit : g_as[set] & ~bit;
    if (now == g_as[set]) return;
    g_as[set] = now;
    mlog("menu: %s: autosave %s: %s", set ? "Iron Man and Hardcore games" : "normal games",
         AS_NAME[var - V_ASFIGHT], on ? "on" : "off");
    save_cfg();
    dirty_all();
}

static void set_call(fimpl_t *self, void *variant)
{
    int var = (int)self->var;
    float f = -1.0f;
    if (is_tickbox(var) && *(int *)variant == 0x73) {
        /* A tickbox sends its "value" text when ticked ("on") and empty text when not. */
        const uint8_t *str = (const uint8_t *)variant + 8;
        size_t len = *(const size_t *)(str + 16), cap = *(const size_t *)(str + 24);
        const char *txt = cap > 15 ? *(const char *const *)str : (const char *)str;
        int on = len > 0 && !(len == 1 && txt[0] == '0') && !(len == 5 && !memcmp(txt, "false", 5));
        set_tickbox(var, on);
        return;
    }
    if (!((unsigned char (*)(void *, float *))RVA(RVA_VARIANT_FLOAT))(variant, &f)) {
        if (is_tickbox(var)) mlog("menu: tickbox %s sent a value of type 0x%x that was not understood", VAR_NAME[var], *(int *)variant);
        return;
    }
    if (var < NPARAM) { menu_set_param(var, f); return; }
    int n = (int)(f + 0.5f);
    if (is_tickbox(var)) {
        set_tickbox(var, n != 0);
    } else if (var == V_DEATH) {
        if ((n == 0 || n == 1) && n != g_mp_death && !run_death_locked()) {
            g_mp_death = n;
            mp_fix_iron();
            run_touch();
            mlog("co-op menu: dead players %s", n ? "stay dead until revived" : "respawn on the level");
            dirty_all();
        }
    } else if (var == V_IRON) {
        if (n < IRON_OFF || n > IRON_HARDCORE || n == menu_iron() || g_ctx_mp == 2) return;
        if (g_ctx_mp) {
            g_mp_iron = n;
            if (n == IRON_HARDCORE && !g_mp_death) {
                g_mp_death = 1;
                mlog("co-op menu: Hardcore - dead players now stay dead until revived");
            }
            mlog("co-op menu: saving: %s", n ? IRON_NAME[n] : "normal");
        } else if (g_in_game) {
            mlog("menu: Iron Man / Hardcore cannot be changed during a game");
            return;
        } else {
            g_iron = n;
            mlog("menu: saving: %s", n ? IRON_NAME[n] : "normal");
            save_cfg();
        }
        dirty_all();
    } else if (var == V_PRESET) {
        if (n >= 0 && n <= 5) menu_set_preset(n);
    }
}

static fimpl_t *fn_copy(fimpl_t *self, void *where)
{
    fimpl_t *n = (fimpl_t *)where;
    *n = *self;
    return n;
}
static const void *fn_target_type(fimpl_t *self) { (void)self; static const uint64_t dummy[4]; return dummy; }
static void fn_delete_this(fimpl_t *self, int dealloc) { (void)self; (void)dealloc; }
static const void *fn_get(fimpl_t *self) { return &self->var; }

static void *g_get_vtbl[6] = {(void *)fn_copy, (void *)fn_copy, (void *)get_call,
                              (void *)fn_target_type, (void *)fn_delete_this, (void *)fn_get};
static void *g_set_vtbl[6] = {(void *)fn_copy, (void *)fn_copy, (void *)set_call,
                              (void *)fn_target_type, (void *)fn_delete_this, (void *)fn_get};

typedef unsigned char (*bindfunc_fn)(void *ctor, const msstring_t *name, msfunc_t *get, msfunc_t *set);
static bindfunc_fn g_orig_bind;

static const char *ms_data(const msstring_t *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

static void bind_our_variables(void *ctor)
{
    int ok = 0;
    for (int v = 0; v < NVAR; v++) {
        msstring_t name;
        memset(&name, 0, sizeof name);
        name.size = strlen(VAR_NAME[v]);
        name.cap = 15;
        memcpy(name.u.buf, VAR_NAME[v], name.size);

        msfunc_t get, set;
        memset(&get, 0, sizeof get);
        memset(&set, 0, sizeof set);
        get.u.impl.vtbl = g_get_vtbl; get.u.impl.var = v; get.ptr = &get.u.impl;
        set.u.impl.vtbl = g_set_vtbl; set.u.impl.var = v; set.ptr = &set.u.impl;
        ok += g_orig_bind(ctor, &name, &get, &set) ? 1 : 0;
    }
    g_vars_bound = ok == NVAR;
    mlog("menu: %d of %d variables added to the options model%s", ok, NVAR,
         g_vars_bound ? "" : " - the menus are left unchanged");
}

static unsigned char hook_bind(void *ctor, const msstring_t *name, msfunc_t *get, msfunc_t *set)
{
    int is_difficulty = name && name->size == 10 && memcmp(ms_data(name), "difficulty", 10) == 0;
    unsigned char r = g_orig_bind(ctor, name, get, set);
    if (is_difficulty) {
        /* Always added: the model is built before the player can switch the mod on. */
        if (cd_live()) ensure_quest_hooks();
        bind_our_variables(ctor);
    }
    return r;
}

/* ------------------------------------------------------------------------------------
 * menu files
 *
 * The game loads menu documents through kexShock2RmlFileInterface (an Rml::FileInterface).
 * Its vtable is patched so that our dialog is served from this DLL, and new_game.rml and
 * options.rml are loaded from the game as usual and then edited in memory.
 * vtable: 0 dtor  1 Open(path)  2 Close(h)  3 Read(buf, size, h)  4 Seek(h, offset, origin)
 *         5 Tell(h)  6 Length(h)
 * ---------------------------------------------------------------------------------- */
__asm__(".section .rdata,\"dr\"\n"
        "cd_dialog_rml:\n"
        ".incbin \"custom_difficulty/dialog_custom_difficulty.rml\"\n"
        "cd_dialog_rml_end:\n"
        ".byte 0\n"
        "cd_autosave_rml:\n"
        ".incbin \"custom_difficulty/dialog_extra_autosaves.rml\"\n"
        "cd_autosave_rml_end:\n"
        ".byte 0\n"
        ".text\n");
extern const char cd_dialog_rml[], cd_dialog_rml_end[], cd_autosave_rml[], cd_autosave_rml_end[];

#define DIALOG_FILE "dialog_custom_difficulty.rml"
#define DIALOG_FILE_AS "dialog_extra_autosaves.rml"
#define DIALOG_FILE_RUN "dialog_custom_difficulty_run.rml" /* same page, the host in a running co-op game */
#define DIALOG_FILE_MP "dialog_custom_difficulty_mp.rml" /* same page, opened from the co-op lobby */

static const char NEWGAME_INSERT[] =
    "<kex_button class=\"game_config hide_console hide_mp nav_auto\" "
    "style=\"position: absolute; top: 392dp; right: 40dp;\" "
    "data-class-selected=\"cd_any == 1\" onclick=\"ev_dialog\" "
    "kex-dialog-next=\"" DIALOG_FILE "\">Custom Difficulty</kex_button>\n"
    "            <div class=\"help_difficulty\" data-class-show=\"cd_any == 1\">"
    "Difficulty: {{ cd_name }}.<span data-if=\"cd_on == 1\"> Named after the hardest standard "
    "difficulty whose settings it all meets or exceeds.</span><span data-if=\"cd_iron == 1\"> Iron "
    "Man: only autosaves.</span><span data-if=\"cd_iron == 2\"> Hardcore: only autosaves, and the "
    "save is deleted when you die for good.</span></div>\n            ";

/* Replaces the Difficulty selector of the Options menu. The autosave ticks are also shown to a
 * co-op host in the middle of a game; not to players who joined, whose game never saves. */
static const char OPTIONS_LINK[] =
    "<menulink class=\"nav_auto hide_mp\" onclick=\"ev_dialog\" "
    "kex-dialog-next=\"" DIALOG_FILE "\">Difficulty: {{ cd_name }}</menulink>\n"
    "                    <menulink class=\"nav_auto mp_host_only\" onclick=\"ev_dialog\" "
    "kex-dialog-next=\"" DIALOG_FILE_RUN "\">Difficulty: {{ cd_run_name }}</menulink>\n"
    "                    <menulink class=\"mp_peer_only\">Difficulty: {{ cd_run_name }}</menulink>\n"
    "                    <menulink class=\"nav_auto hide_mp_peer\" onclick=\"ev_dialog\" "
    "kex-dialog-next=\"" DIALOG_FILE_AS "\">Extra Autosaves</menulink>";

/* Co-op host lobby: the chosen difficulty, in the empty space above the room code. */
static const char LOBBY_LABEL[] =
    "<div data-model=\"shock2_options\" style=\"display: block; width: 290dp; text-align: center; "
    "font-family: Square721 BT; font-size: 22dp; line-height: 30dp; color: #c7c8d1;\">"
    "Difficulty:<br />{{ cd_mp_name }}"
    /* The menu engine takes an element with a display style of its own as already hidden, so
     * data-if must sit on one without. */
    "<div data-if=\"cd_death == 1\"><div style=\"display: block; font-size: 18dp;\">Stay dead until revived</div></div>"
    "</div>\n"
    "                    ";

/* Co-op host lobby: a button left of "Session name". */
static const char LOBBY_INSERT[] =
    "<kex_button class=\"legend nav_auto\" "
    "style=\"position: absolute; right: 642dp; bottom: 35dp; width: 293dp;\" "
    "onclick=\"ev_dialog\" kex-dialog-next=\"" DIALOG_FILE_MP "\">$options:difficulty</kex_button>\n"
    "            ";

/* Replaces every `find` in src with `rep`. Returns a new buffer (caller frees). */
static char *replace_all(const char *src, size_t n, const char *find, const char *rep, size_t *outn, int *count)
{
    size_t fl = strlen(find), rl = strlen(rep);
    int hits = 0;
    for (size_t i = 0; i + fl <= n;) {
        if (memcmp(src + i, find, fl) == 0) { hits++; i += fl; }
        else i++;
    }
    char *out = malloc(n + (size_t)hits * rl + 1);
    if (!out) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        if (i + fl <= n && memcmp(src + i, find, fl) == 0) {
            memcpy(out + o, rep, rl);
            o += rl;
            i += fl;
        } else {
            out[o++] = src[i++];
        }
    }
    out[o] = 0;
    *outn = o;
    if (count) *count = hits;
    return out;
}

typedef struct { const char *find; const char *rep; int expect; } edit_t;

/* Applies the edits in order. Takes ownership of buf. If an anchor is missing the file is
 * returned unchanged, so a game update that rewrites a menu cannot leave it half edited. */
static char *apply_edits(const char *file, char *buf, size_t *n, const edit_t *edits, int nedits)
{
    char *cur = malloc(*n + 1);
    if (!cur) return buf;
    memcpy(cur, buf, *n);
    cur[*n] = 0;
    size_t cn = *n;
    for (int i = 0; i < nedits; i++) {
        int hits = 0;
        size_t nn;
        char *next = replace_all(cur, cn, edits[i].find, edits[i].rep, &nn, &hits);
        if (!next || hits != edits[i].expect) {
            mlog("menu: %s: expected %d of `%s`, found %d - file left unchanged", file,
                 edits[i].expect, edits[i].find, hits);
            free(next);
            free(cur);
            return buf;
        }
        free(cur);
        cur = next;
        cn = nn;
    }
    free(buf);
    *n = cn;
    mlog("menu: %s edited", file);
    return cur;
}

static char *g_tmp_a; /* concatenation for the "insert before" edit */

static char *patch_menu_file(const char *file, char *buf, size_t *n)
{
    if (ieq(file, "new_game.rml")) {
        const char *anchor = "<kex_button class=\"game_config campaign";
        if (!g_tmp_a) {
            g_tmp_a = malloc(sizeof NEWGAME_INSERT + strlen(anchor) + 1);
            if (!g_tmp_a) return buf;
            strcpy(g_tmp_a, NEWGAME_INSERT);
            strcat(g_tmp_a, anchor);
        }
        const edit_t edits[] = {
            {"difficulty == ", "cd_stock == ", 8},
            {"difficulty = ", "cd_preset = ", 4},
            {anchor, g_tmp_a, 1},
        };
        return apply_edits(file, buf, n, edits, 3);
    }
    if (ieq(file, "options.rml")) {
        /* Cut the whole <label ...>...</label> of the selector and put the link there. */
        const char *start = "<label class=\"select hide_mp\" for=\"difficulty\"";
        char *a = strstr(buf, start);
        char *b = a ? strstr(a, "</label>") : NULL;
        if (!a || !b || strstr(a + 1, start) || (size_t)(b - a) > 2000 ||
            !strstr(a, "data-value=\"difficulty\"") || strstr(a, "data-value=\"difficulty\"") > b) {
            mlog("menu: %s: the Difficulty selector was not found as expected - file left unchanged", file);
            return buf;
        }
        b += strlen("</label>");
        size_t head = (size_t)(a - buf), tail = *n - (size_t)(b - buf), ll = sizeof OPTIONS_LINK - 1;
        char *out = malloc(head + ll + tail + 1);
        if (!out) return buf;
        memcpy(out, buf, head);
        memcpy(out + head, OPTIONS_LINK, ll);
        memcpy(out + head + ll, b, tail);
        out[head + ll + tail] = 0;
        free(buf);
        *n = head + ll + tail;
        mlog("menu: %s edited", file);
        return out;
    }
    if (ieq(file, "sim.rml")) {
        /* Pause menu. While the game being played is Iron Man or Hardcore: no Save Game entry and
         * no quick save hint, the entries below Save Game take the next lower number picture, and
         * End Game says what it does. Everything hangs on cd_iron_live, so the same page is right
         * for any game. */
        const edit_t edits[] = {
            {"<div class=\"container sim_menu\">",
             "<div class=\"container sim_menu\" data-model=\"shock2_options\">", 1},
            {"<kex_button class=\"nav_auto main_menu hide_mp\" onclick=\"ev_push_menu\" kex-menu-next=\"save_game.rml\">",
             "<kex_button class=\"nav_auto main_menu hide_mp\" data-if=\"cd_iron_live == 0\" onclick=\"ev_push_menu\" kex-menu-next=\"save_game.rml\">", 1},
            {"<kex_button class=\"nav_auto main_menu mp_host_only\" onclick=\"ev_push_menu\" kex-menu-next=\"save_game.rml\">",
             "<kex_button class=\"nav_auto main_menu mp_host_only\" data-if=\"cd_iron_live == 0\" onclick=\"ev_push_menu\" kex-menu-next=\"save_game.rml\">", 1},
            {"<div class=\"quick_label ", "<div data-if=\"cd_iron_live == 0\" class=\"quick_label ", 2},
            {"<span class=\"menu_slot slot_4\"></span><span>$main:options</span>",
             "<span class=\"menu_slot\" data-class-slot_4=\"cd_iron_live == 0\" data-class-slot_3=\"cd_iron_live != 0\"></span><span>$main:options</span>", 1},
            {"<span class=\"menu_slot slot_4\"></span><span>$main:players</span>",
             "<span class=\"menu_slot\" data-class-slot_4=\"cd_iron_live == 0\" data-class-slot_3=\"cd_iron_live != 0\"></span><span>$main:players</span>", 1},
            {"<span class=\"menu_slot slot_5\"></span><span>$main:options</span>",
             "<span class=\"menu_slot\" data-class-slot_5=\"cd_iron_live == 0\" data-class-slot_4=\"cd_iron_live != 0\"></span><span>$main:options</span>", 1},
            {"<span class=\"menu_slot slot_5\"></span><span>$main:endGame</span>",
             "<span class=\"menu_slot\" data-class-slot_5=\"cd_iron_live == 0\" data-class-slot_4=\"cd_iron_live != 0\"></span>"
             "<span data-if=\"cd_iron_live == 0\">$main:endGame</span><span data-if=\"cd_iron_live != 0\">Save and End Game</span>", 1},
            {"<span class=\"menu_slot slot_6\"></span><span>$main:endGame</span>",
             "<span class=\"menu_slot\" data-class-slot_6=\"cd_iron_live == 0\" data-class-slot_5=\"cd_iron_live != 0\"></span>"
             "<span data-if=\"cd_iron_live == 0\">$main:endGame</span><span data-if=\"cd_iron_live != 0\">Save and End Game</span>", 1},
        };
        return apply_edits(file, buf, n, edits, (int)(sizeof edits / sizeof edits[0]));
    }
    if (ieq(file, "multi_create_lobby.rml")) {
        const char *anchor = "<kex_button class=\"legend changesess\"";
        static char rep_buf[1200];
        snprintf(rep_buf, sizeof rep_buf, "%s%s", LOBBY_INSERT, anchor);
        const char *anchor2 = "<kex_button class=\"mp_joininfo mp_show_roomcode\">";
        static char rep_buf2[1000];
        snprintf(rep_buf2, sizeof rep_buf2, "%s%s", LOBBY_LABEL, anchor2);
        const edit_t edits[] = {{anchor, rep_buf, 1}, {anchor2, rep_buf2, 1}};
        return apply_edits(file, buf, n, edits, 2);
    }
    return buf;
}

typedef struct { int used; char *data; size_t len, pos; } vfile_t;
#define VFILE_MAX 16
static vfile_t g_vf[VFILE_MAX];

static vfile_t *vf_from_handle(uintptr_t h)
{
    if (h < (uintptr_t)&g_vf[0] || h >= (uintptr_t)&g_vf[VFILE_MAX]) return NULL;
    return (vfile_t *)h;
}

static uintptr_t vf_new(char *data, size_t len)
{
    for (int i = 0; i < VFILE_MAX; i++)
        if (!g_vf[i].used) {
            g_vf[i].used = 1; g_vf[i].data = data; g_vf[i].len = len; g_vf[i].pos = 0;
            return (uintptr_t)&g_vf[i];
        }
    free(data);
    return 0;
}

typedef uintptr_t (*fi_open_fn)(void *self, const msstring_t *path);
typedef void (*fi_close_fn)(void *self, uintptr_t h);
typedef size_t (*fi_read_fn)(void *self, void *buf, size_t size, uintptr_t h);
typedef unsigned char (*fi_seek_fn)(void *self, uintptr_t h, long offset, int origin);
typedef size_t (*fi_tell_fn)(void *self, uintptr_t h);

static fi_open_fn g_fi_open;
static fi_close_fn g_fi_close;
static fi_read_fn g_fi_read;
static fi_seek_fn g_fi_seek;
static fi_tell_fn g_fi_tell, g_fi_length;

static uintptr_t hook_fi_open(void *self, const msstring_t *path)
{
    if (!cd_live()) return g_fi_open(self, path);
    ensure_quest_hooks();
    const char *p = ms_data(path);
    size_t n = path->size;
    const char *base = p;
    for (size_t i = 0; i < n; i++)
        if (p[i] == '/' || p[i] == '\\') base = p + i + 1;
    char file[64];
    size_t bn = (size_t)(p + n - base);
    if (bn >= sizeof file) return g_fi_open(self, path);
    memcpy(file, base, bn);
    file[bn] = 0;
    if (ieq(file, "multi_create_lobby.rml") || ieq(file, "multi_load_lobby.rml")) {
        int load = ieq(file, "multi_load_lobby.rml");
        if (g_lobby_host != 1 || g_lobby_load != load)
            mlog("co-op: this machine hosts the session (%s)", load ? "loaded game" : "new game");
        g_lobby_host = 1;
        g_lobby_load = load;
        g_rehold = 0;
        g_stamp_pending = load ? 0 : 2;
    } else if (ieq(file, "multi_join_lobby.rml")) {
        if (g_lobby_host != 0) mlog("co-op: this machine joined someone else's session");
        g_lobby_host = 0;
        g_stamp_pending = 0;
        g_rehold = 0;
    }
    /* Which menu was opened last tells whether a game is running. */
    if (ieq(file, "sim.rml")) g_in_game = 1;
    else if (ieq(file, "main.rml") || ieq(file, "new_game.rml") || ieq(file, "multi_main.rml")) g_in_game = 0;
    /* Without our variables the edited menus would refer to things that do not exist. */
    if (!g_vars_bound) return g_fi_open(self, path);

    if (ieq(file, DIALOG_FILE_MP) || ieq(file, "multi_create_lobby.rml")) {
        g_run_dirty = 0; /* the game it was for is over */
        lobby_sel_restore();
    }
    if (ieq(file, DIALOG_FILE) || ieq(file, DIALOG_FILE_MP) || ieq(file, DIALOG_FILE_RUN)) {
        if (ieq(file, DIALOG_FILE_RUN)) run_open();
        else g_ctx_mp = ieq(file, DIALOG_FILE_MP);
        size_t len = (size_t)(cd_dialog_rml_end - cd_dialog_rml);
        char *copy = malloc(len + 1);
        if (!copy) return 0;
        memcpy(copy, cd_dialog_rml, len);
        return vf_new(copy, len);
    }
    if (ieq(file, DIALOG_FILE_AS)) { /* only opened from the Options menu */
        g_ctx_mp = 0;
        size_t len = (size_t)(cd_autosave_rml_end - cd_autosave_rml);
        char *copy = malloc(len + 1);
        if (!copy) return 0;
        memcpy(copy, cd_autosave_rml, len);
        return vf_new(copy, len);
    }
    if (ieq(file, "new_game.rml") || ieq(file, "options.rml") || ieq(file, "multi_create_lobby.rml") ||
        ieq(file, "sim.rml")) {
        /* These single-player pages show the single-player selection. */
        if (ieq(file, "new_game.rml") || ieq(file, "options.rml")) g_ctx_mp = 0;
        uintptr_t h = g_fi_open(self, path);
        if (!h) return 0;
        size_t len = g_fi_length(self, h);
        char *buf = malloc(len + 1);
        if (!buf || len == 0 || len > (4u << 20)) { free(buf); return h; }
        size_t got = g_fi_read(self, buf, len, h);
        if (got != len) {
            /* Could not read it all: hand the game its own file back, rewound. */
            free(buf);
            g_fi_seek(self, h, 0, 0);
            return h;
        }
        g_fi_close(self, h);
        buf[len] = 0;
        buf = patch_menu_file(file, buf, &len);
        return vf_new(buf, len);
    }
    return g_fi_open(self, path);
}

static void hook_fi_close(void *self, uintptr_t h)
{
    vfile_t *f = vf_from_handle(h);
    if (!f) { g_fi_close(self, h); return; }
    free(f->data);
    memset(f, 0, sizeof *f);
}

static size_t hook_fi_read(void *self, void *buf, size_t size, uintptr_t h)
{
    vfile_t *f = vf_from_handle(h);
    if (!f) return g_fi_read(self, buf, size, h);
    size_t left = f->len - f->pos;
    if (size > left) size = left;
    memcpy(buf, f->data + f->pos, size);
    f->pos += size;
    return size;
}

static unsigned char hook_fi_seek(void *self, uintptr_t h, long offset, int origin)
{
    vfile_t *f = vf_from_handle(h);
    if (!f) return g_fi_seek(self, h, offset, origin);
    long long pos = origin == 0 ? offset : origin == 1 ? (long long)f->pos + offset : (long long)f->len + offset;
    if (pos < 0 || (size_t)pos > f->len) return 0;
    f->pos = (size_t)pos;
    return 1;
}

static size_t hook_fi_tell(void *self, uintptr_t h)
{
    vfile_t *f = vf_from_handle(h);
    return f ? f->pos : g_fi_tell(self, h);
}

static size_t hook_fi_length(void *self, uintptr_t h)
{
    vfile_t *f = vf_from_handle(h);
    return f ? f->len : g_fi_length(self, h);
}

/* Finds a class's vtable from its RTTI name (".?AVname@@"). */
static void **find_vtable(uint8_t *image, const char *rtti_name)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(image + ((IMAGE_DOS_HEADER *)image)->e_lfanew);
    size_t size = nt->OptionalHeader.SizeOfImage, nl = strlen(rtti_name);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    uint8_t *rd = NULL;
    size_t rdn = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (memcmp(sec[i].Name, ".rdata", 6) == 0) { rd = image + sec[i].VirtualAddress; rdn = sec[i].Misc.VirtualSize; }
    if (!rd) return NULL;

    uint8_t *name = NULL;
    for (int i = 0; i < nt->FileHeader.NumberOfSections && !name; i++) {
        if (memcmp(sec[i].Name, ".data", 5) != 0) continue;
        uint8_t *b = image + sec[i].VirtualAddress;
        size_t n = sec[i].SizeOfRawData < sec[i].Misc.VirtualSize ? sec[i].SizeOfRawData : sec[i].Misc.VirtualSize;
        for (size_t k = 0; k + nl < n; k++)
            if (b[k] == '.' && memcmp(b + k, rtti_name, nl + 1) == 0) { name = b + k; break; }
    }
    if (!name) return NULL;
    uint32_t td_rva = (uint32_t)(name - 16 - image);
    if (td_rva >= size) return NULL;

    /* RTTICompleteObjectLocator: signature(1), offset, cdOffset, typeDescriptor RVA, classDescriptor RVA, self RVA */
    for (size_t k = 0; k + 24 <= rdn; k += 4) {
        uint32_t *col = (uint32_t *)(rd + k);
        if (col[0] != 1 || col[3] != td_rva || col[5] != (uint32_t)((uint8_t *)col - image)) continue;
        for (size_t j = 0; j + 16 <= rdn; j += 8)
            if (*(uint8_t **)(rd + j) == (uint8_t *)col) return (void **)(rd + j + 8);
    }
    return NULL;
}

static int install_file_hooks(void)
{
    void **vt = find_vtable(g_exe, ".?AVkexShock2RmlFileInterface@@");
    if (!vt) { mlog("menu file interface not found"); return 0; }
    if ((uint8_t *)vt[1] != RVA(RVA_FILEIF_OPEN)) { mlog("menu file interface: unexpected Open function"); return 0; }
    g_fi_open = (fi_open_fn)vt[1];
    g_fi_close = (fi_close_fn)vt[2];
    g_fi_read = (fi_read_fn)vt[3];
    g_fi_seek = (fi_seek_fn)vt[4];
    g_fi_tell = (fi_tell_fn)vt[5];
    g_fi_length = (fi_tell_fn)vt[6];
    DWORD old;
    if (!VirtualProtect(vt, 8 * sizeof(void *), PAGE_READWRITE, &old)) return 0;
    vt[1] = (void *)hook_fi_open;
    vt[2] = (void *)hook_fi_close;
    vt[3] = (void *)hook_fi_read;
    vt[4] = (void *)hook_fi_seek;
    vt[5] = (void *)hook_fi_tell;
    vt[6] = (void *)hook_fi_length;
    VirtualProtect(vt, 8 * sizeof(void *), old, &old);
    mlog("menu file interface hooked (vtable at exe+0x%llx)", (unsigned long long)((uint8_t *)vt - g_exe));
    return 1;
}

/* ------------------------------------------------------------------------------------
 * start-up
 * ---------------------------------------------------------------------------------- */
static void start(void)
{
    g_exe = (uint8_t *)GetModuleHandleA(NULL);
    mlog("custom difficulty %s", CD_VERSION);
    if (!verify_image(g_exe)) {
        mlog("this is not a game build the mod was made for - nothing changed");
        return;
    }
    g_real = (diff_table_t *)RVA(RVA_DIFF_TABLE);
    g_shadow = (diff_table_t *)alloc_near_image(PAGE_READWRITE);
    if (!g_shadow) { mlog("could not allocate memory near the exe - nothing changed"); return; }

    init_cfg_path();
    load_cfg();
    for (int p = 0; p < NPARAM; p++) g_mp_cur[p] = STOCK[5][p];
    mlog("settings: %s", g_on ? "custom difficulty selected for new games" : "standard difficulty");

    g_orig_bind = (bindfunc_fn)hook_entry(RVA(RVA_BINDFUNC), (void *)hook_bind, 15);
    if (!g_orig_bind) { mlog("could not hook the menu variable binder - nothing changed"); return; }
    if (!install_file_hooks()) { mlog("menus not changed"); return; }
    if (!mod_live_init()) return;
    install_save_hooks();
    mlog("ready: starts working once Custom Difficulty is in the Mods menu's installed list");
}

/* ------------------------------------------------------------------------------------
 * tests (tools/selftest.c)
 * ---------------------------------------------------------------------------------- */

/* Checks a mapped copy of the game exe without changing it. Bit 0: all byte checks pass.
 * Bit 1: the menu file interface vtable was found and its Open is the expected function. */
__declspec(dllexport) int cd_selftest(HMODULE image, const char *log_path)
{
    if (log_path) snprintf(g_log_path, sizeof g_log_path, "%s", log_path);
    int r = 0;
    if (verify_image((uint8_t *)image)) r |= 1;
    void **vt = find_vtable((uint8_t *)image, ".?AVkexShock2RmlFileInterface@@");
    if (vt && (uint8_t *)vt[1] == (uint8_t *)image + RVA_FILEIF_OPEN) r |= 2;
    void **slots[2];
    int nq = find_quicksave_cmds((uint8_t *)image, slots);
    if (nq == 2) r |= 4;
    mlog("selftest: quick save command entries found: %d", nq);
    mlog("selftest: result=%d", r);
    return r;
}

/* Applies the menu edits to a file's text. Returns a malloc'd buffer. */
__declspec(dllexport) char *cd_test_patch(const char *file, const char *src, size_t n, size_t *outn)
{
    char *buf = malloc(n + 1);
    memcpy(buf, src, n);
    buf[n] = 0;
    *outn = n;
    return patch_menu_file(file, buf, outn);
}

/* Classifies eight values (cost, hp, hp/END, psi, psi/PSI, loot, replicator, reconstruction) against the
 * stock table. Returns tier (0..4) + 10 * exact preset (0..5). */
__declspec(dllexport) int cd_test_classify(const float *v)
{
    float t[NPARAM];
    for (int p = 0; p < NPARAM; p++) t[p] = tidy(p, v[p]);
    return find_tier(t) + 10 * find_exact(t);
}

/* The autosave decision with the given tick boxes. */
__declspec(dllexport) int cd_test_autosave(int normal, int ironman, int iron, int due, int clock, int bits)
{
    g_as[0] = normal;
    g_as[1] = ironman;
    return autosave_reasons(iron, due, clock, bits);
}

/* Which name a running co-op game's settings get: preset t (1..5), with one value made easier. */
__declspec(dllexport) int cd_test_runcode(int t, int easier, int death)
{
    float v[NPARAM];
    for (int p = 0; p < NPARAM; p++) v[p] = preset(t, p);
    if (easier) v[P_COST] -= 0.05f;
    return run_code(v, 1, death);
}

/* Runs the Hardcore delete against a mapped copy of the game exe: single player with the given
 * slot (coop = 0), or the co-op session number found in the image (coop = 1). Returns the number
 * of files deleted. Only for the offline test: it deletes real files in the save folder. */
__declspec(dllexport) int cd_test_wipe(HMODULE image, int slot, int coop, const char *log_path)
{
    if (log_path) snprintf(g_log_path, sizeof g_log_path, "%s", log_path);
    g_exe = (uint8_t *)image;
    if (!verify_image(g_exe)) return -1;
    g_run_slot = slot;
    g_run_kind = coop & 2 ? 2 : 1; /* 2: a co-op game reaching the single-player path */
    return hardcore_wipe(coop & 1);
}

/* Offline test of the Iron Man slot choice and save label: returns the slot a game that was
 * loaded from run_slot (-100: a new game) would save to, and writes the labelled description. */
__declspec(dllexport) int cd_test_slot(HMODULE image, int run_slot, const char *desc, int iron, char *out80, const char *log_path)
{
    if (log_path) snprintf(g_log_path, sizeof g_log_path, "%s", log_path);
    g_exe = (uint8_t *)image;
    if (!verify_image(g_exe)) return -99;
    g_run_slot = run_slot;
    const char *d = iron_desc(desc, iron, out80);
    if (d != out80) snprintf(out80, 80, "%s", d);
    return iron_slot();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_log_cs);
        init_log_path();
        /* The hooks pass everything through unless "Custom Difficulty" is in the Mods menu's list. */
        if (host_is_ss2r()) start();
    }
    return TRUE;
}
