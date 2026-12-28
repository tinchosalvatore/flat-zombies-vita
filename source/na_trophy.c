/*
 * Trophies of the port. The game has none: what it already saves (kills, money, levels) is read from its
 * preferences, and the rest is counted with hooks on a few of its methods. Offsets of Flat Zombies 2.0.8.
 *
 * The counts of the port are in trofeos.txt. Writing it and talking to the system take a while, so a
 * thread of its own does both.
 */
#include "na_trophy.h"
#include "na_game.h"
#include "na_modules.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <psp2/common_dialog.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>

int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest);
int na_prefs_int(const char *key, int otherwise); // na_java.c

// Not in vitasdk's headers
typedef struct {
    int sdkVersion;
    SceCommonDialogParam commonParam;
    int context;
    int options;
    uint8_t reserved[128];
} SceNpTrophySetupDialogParam;
int sceNpTrophyInit(void *);
int sceNpTrophyCreateContext(int *context, const char *id, const void *signature, uint64_t options);
int sceNpTrophyCreateHandle(int *handle);
int sceNpTrophyDestroyHandle(int handle);
int sceNpTrophyUnlockTrophy(int context, int handle, int id, int *platinum);
int sceNpTrophySetupDialogInit(SceNpTrophySetupDialogParam *);
SceCommonDialogStatus sceNpTrophySetupDialogGetStatus(void);
int sceNpTrophySetupDialogTerm(void);
#define ALREADY_UNLOCKED ((int)0x8055160F)

enum { NONE, KILLS, BOUGHT, MONEY, EVENT, LEVEL, WEAPON };
enum { HANDGUN, SHOTGUN, RIFLE, SNIPER, SPECIAL, MELEE, TYPES };
enum { CORRIDORS, HOSPITAL, DEFENSE, OFFICE, ROOMS, MODES };
enum { SILENCED, MELEE_ONLY, UNHURT, STREET, PARK, RESCUE, BRIDGE };

static const struct { uint8_t what, which; int many; const char *name; } trophies[] = {
#define T(grade, what, which, many, name, detail) { what, which, many, name },
#include "trofeos.def"
#undef T
};
#define COUNT ((int)(sizeof(trophies) / sizeof(trophies[0])))
_Static_assert(sizeof(trophies) / sizeof(trophies[0]) <= 64, "the earned ones are bits of a 64-bit number");

// The names the game saves each mode under
static const char *const modes[MODES] = { "cleanup", "hospital", "defense", "office", "rooms" };
static const char *const other_modes[] = { "crowd", "park", "rescue", "waves" };

// As in the game's shop
static const char *const weapons[TYPES] = {
    " deagle p226 pp90m1 glock18c sr2veresk glockDouble sw686 pp19bizon p90 sigmpx ump45 waltherP99 mp5 czEvo3A1 ",
    " srm1216 six12 mossberg590 mr27 saiga12 benelli-m4 aa12 ksg forigin12 xtr12 dp12 grizzly85 vepr12 fd12 srm1212 rem870dm ",
    " ak74u imbelai2 mk18 rpk16 ares16 ak12 scarh czbren2 f2000 galilace21 aug mk46 scarlcqc amb17 lr300 g36c ak308 mk48 shak12 sr3m ",
    " sv98 barrettM107A at308 scarssr m200 barrettM99 remR11rsass barrettMRAD m110 ",
    " hk69 cougarms gm94 bow ",
    " axe lopata katana ",
};

#define FILE_NAME DATA_PATH "trofeos.txt"
#define MAX_BOUGHT 96
typedef struct {
    int kills, by_type[TYPES], events, n_bought;
    char bought[MAX_BOUGHT][24];
    uint64_t earned;
} counts;

static counts now;                  // main thread
static counts to_write;             // under `lock`
static uint64_t to_give = 0;        // likewise
static int write_it = 0;            // likewise
static SceUID lock = -1, wake = -1;
static int loaded = 0, context = -1, ready = 0; // ready: the system takes trophies
static int changed = 0, last_level[MODES];
static struct { int kills, other_than_melee, hurt; } level;
static uint64_t silenced_shot = 0;
static size_t off_weapon, off_prefab, off_behaviour;
static void *player = NULL;

/*
 * The system
 */
static int worker(SceSize args, void *argp) {
    static counts c;
    uint64_t given = 0;
    for (;;) {
        sceKernelWaitSema(wake, 1, NULL);
        sceKernelWaitSema(lock, 1, NULL);
        int save = write_it;
        if (save) c = to_write;
        write_it = 0;
        uint64_t give = to_give & ~given;
        sceKernelSignalSema(lock, 1);
        if (save) {
            FILE *f = fopen(FILE_NAME ".tmp", "w");
            if (f) {
                fprintf(f, "kills %d\nevents %d\nearned %llx\ntypes", c.kills, c.events, (unsigned long long)c.earned);
                for (int i = 0; i < TYPES; i++) fprintf(f, " %d", c.by_type[i]);
                fprintf(f, "\n");
                for (int i = 0; i < c.n_bought; i++) fprintf(f, "bought %s\n", c.bought[i]);
                int ok = !ferror(f);
                if (fclose(f) == 0 && ok) {
                    remove(FILE_NAME);
                    rename(FILE_NAME ".tmp", FILE_NAME);
                }
            }
        }
        for (int id = 1; ready && id < COUNT; id++) {
            if (!(give >> id & 1)) continue;
            int handle = -1, platinum = -1, r = sceNpTrophyCreateHandle(&handle);
            if (r >= 0) {
                r = sceNpTrophyUnlockTrophy(context, handle, id, &platinum);
                sceNpTrophyDestroyHandle(handle);
            }
            if (r < 0 && r != ALREADY_UNLOCKED) l_warn("[TROPHY] %d \"%s\": 0x%08x", id, trophies[id].name, (unsigned)r);
            else if (r >= 0) l_info("[TROPHY] unlocked: %d \"%s\"%s", id, trophies[id].name, platinum >= 0 ? ", and the platinum" : "");
            given |= 1ull << id; // one that failed is tried again at the next start
        }
    }
    return 0;
}

static int read_counts(void) {
    FILE *f = fopen(FILE_NAME, "r");
    if (!f) f = fopen(FILE_NAME ".tmp", "r"); // turned off between removing one and renaming the other
    if (!f) return 0;
    char line[160];
    unsigned long long earned;
    while (fgets(line, sizeof(line), f)) {
        int *t = now.by_type;
        if (sscanf(line, "kills %d", &now.kills) == 1 || sscanf(line, "events %d", &now.events) == 1) continue;
        if (sscanf(line, "earned %llx", &earned) == 1) now.earned = earned;
        else if (sscanf(line, "types %d %d %d %d %d %d", t, t + 1, t + 2, t + 3, t + 4, t + 5) >= 1) continue;
        else if (now.n_bought < MAX_BOUGHT && sscanf(line, "bought %23s", now.bought[now.n_bought]) == 1) now.n_bought++;
    }
    fclose(f);
    return 1;
}

void na_trophy_load(void) {
    if (file_exists(DATA_PATH "sin_trofeos.txt")) {
        l_info("[TROPHY] sin_trofeos.txt: left out");
        return;
    }
    lock = sceKernelCreateSema("trophy lock", 0, 1, 1, NULL);
    wake = sceKernelCreateSema("trophy wake", 0, 0, 1, NULL);
    SceUID thread = sceKernelCreateThread("trophies", worker, 0x10000100 + 20, 0x10000, 0, 0, NULL);
    if (lock < 0 || wake < 0 || thread < 0) return;
    loaded = 1;
    if (file_exists("app0:sce_sys/trophy/" TITLE_ID "_00/TROPHY.TRP")) {
        static const uint8_t signature[160] = { 0xb9, 0xdd, 0xe1, 0x3b, 0x01, 0x00 }; // the plugin skips its check
        int r = sceSysmoduleLoadModule(SCE_SYSMODULE_NP_TROPHY);
        if (r >= 0) r = sceNpTrophyInit(NULL);
        if (r >= 0) r = sceNpTrophyCreateContext(&context, TITLE_ID, signature, 0);
        if (r < 0) {
            context = -1;
            l_warn("[TROPHY] not available (0x%08x): is NoTrpDrm in the *main section of config.txt?", (unsigned)r);
        }
    } else l_info("[TROPHY] this package has no trophy pack");
    sceKernelStartThread(thread, 0, NULL);
}

void na_trophy_setup(void) {
    if (context < 0) return;
    SceNpTrophySetupDialogParam p;
    memset(&p, 0, sizeof(p));
    _sceCommonDialogSetMagicNumber(&p.commonParam);
    p.sdkVersion = PSP2_SDK_VERSION;
    p.context = context;
    int r = sceNpTrophySetupDialogInit(&p);
    if (r < 0) {
        l_warn("[TROPHY] the setup dialog failed: 0x%08x", (unsigned)r);
        return;
    }
    uint64_t start = sceKernelGetProcessTimeWide();
    while (sceNpTrophySetupDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        glClear(GL_COLOR_BUFFER_BIT);
        vglSwapBuffers(GL_TRUE);
        if (sceKernelGetProcessTimeWide() - start < 60 * 1000000ull) continue;
        l_warn("[TROPHY] the setup dialog did not end in 60 s");
        break;
    }
    sceNpTrophySetupDialogTerm();
    ready = 1;
    l_info("[TROPHY] ready, %d trophies", COUNT);
}

/*
 * What counts
 */
static int is_word(const char *list, const char *word) { // in " one two "
    char spaced[40];
    snprintf(spaced, sizeof(spaced), " %s ", word);
    return word[0] && strstr(list, spaced) != NULL;
}

static void ascii(void *s, char *out, int size) { // a System.String
    int n = s ? *(int *)((uint8_t *)s + 8) : 0;
    if (n > size - 1) n = size - 1;
    for (int i = 0; i < n; i++) out[i] = (char)((uint16_t *)((uint8_t *)s + 12))[i];
    out[n] = 0;
}

static const char *class_name(void *object) {
    static const char *(*name)(void *) = NULL;
    if (!name) name = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_class_get_name");
    return object && name ? name(*(void **)object) : "";
}

static int prefs_of(const char *mode, const char *what) {
    char key[64];
    snprintf(key, sizeof(key), "%s%s", mode, what);
    return na_prefs_int(key, 0);
}

static void happened(int event) {
    if (now.events >> event & 1) return;
    now.events |= 1 << event;
    changed = 1;
}

static void cleared(void) {
    if (level.kills > 0) {
        l_info("[TROPHY] level cleared: %d kills, %s, %s", level.kills, level.hurt ? "hurt" : "not hurt",
               level.other_than_melee ? "with firearms" : "only melee");
        if (!level.hurt) happened(UNHURT);
        if (!level.other_than_melee) happened(MELEE_ONLY);
    }
    na_trophy_new_level();
}

void na_trophy_new_level(void) { memset(&level, 0, sizeof(level)); }
void na_trophy_player(void *p) { player = p; }

static int reached(int i) {
    int n = 0, which = trophies[i].which;
    switch (trophies[i].what) {
        case KILLS: n = now.kills; break;
        case BOUGHT: n = now.n_bought; break;
        case WEAPON: n = now.by_type[which]; break;
        case EVENT: n = now.events >> which & 1; break;
        case LEVEL: n = prefs_of(modes[which], "StatisticMaxLevel."); break;
        case MONEY:
            for (int m = 0; m < MODES; m++) if (m != OFFICE) n += prefs_of(modes[m], "StatisticTotalMoney"); // Office gives $25,000
            for (int m = 0; m < 4; m++) n += prefs_of(other_modes[m], "StatisticTotalMoney");
            break;
        default: return 0;
    }
    return n >= trophies[i].many;
}

// Test: with limpiar.txt every zombie on the scene dies once a second, to reach the end of the levels
static void clean_up(void) {
#ifndef NA_RELEASE
    static int on = -1, wait = 0;
    static void *search, *type;
    if (on < 0) on = file_exists(DATA_PATH "limpiar.txt");
    if (!on || ++wait < 60) return;
    wait = 0;
    if (!type) {
        void *(*get_type)(void *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_class_get_type");
        void *(*get_object)(void *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_type_get_object");
        uint32_t (*keep)(void *, int) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_new");
        void *(*method)(void *, const char *, int) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_class_get_method_from_name");
        type = get_object(get_type(na_game_class("", "ZombieInHome")));
        keep(type, 1);
        search = method(na_game_class("UnityEngine", "Object"), "FindObjectsOfType", 1);
    }
    uint8_t *all = na_game_call(search, NULL, type, NULL);
    void (*die)(void *, void *) = (void *)(na_libs[NA_LIB_IL2CPP].load_addr + 0xac57c4);
    int found = all ? *(int *)(all + 12) : 0, killed = 0;
    for (int i = 0; i < found; i++) {
        void *z = ((void **)(all + 16))[i];
        if (!na_game_alive(z) || *((uint8_t *)z + 28) || strcmp(class_name(na_game_field(z, off_behaviour)), "AliveDoctorBehaviour") == 0) continue;
        die(z, NULL);
        killed++;
    }
    l_info("[TROPHY] clean up: %d zombies, %d killed now, %d in the level", found, killed, level.kills);
#endif
}

void na_trophy_frame(int playing) {
    static int started = 0, wait = 0, was_playing = 0;
    if (!loaded || !off_weapon) return;
    if (playing) clean_up();
    int stopped = was_playing && !playing;
    was_playing = playing;
    // In a fight, only what changed is looked at, and not in every frame
    if (!stopped && ++wait < (playing ? 60 : 20)) return;
    wait = 0;
    uint64_t before = now.earned;
    if (!started) {
        started = 1;
        if (!read_counts()) { // first time: what was played before counts
            for (int m = 0; m < MODES; m++) now.kills += prefs_of(modes[m], "StatisticTotalKills");
            for (int m = 0; m < 4; m++) now.kills += prefs_of(other_modes[m], "StatisticTotalKills");
            changed = 1;
        }
        for (int m = 0; m < MODES; m++) last_level[m] = prefs_of(modes[m], "idGameLevel");
        before = 0; // those earned without the plugin are given now
        l_info("[TROPHY] %d kills, %d weapons bought, earned %llx", now.kills, now.n_bought, (unsigned long long)now.earned);
    }
    if (!playing)
        for (int m = 0; m < MODES; m++) {
            int n = prefs_of(modes[m], "idGameLevel");
            if (n > last_level[m]) cleared();
            last_level[m] = n;
        }
    if (playing && !changed) return;
    for (int i = 1; i < COUNT; i++)
        if (!(now.earned >> i & 1) && (!playing || trophies[i].what == KILLS || trophies[i].what == WEAPON || trophies[i].what == EVENT) && reached(i)) {
            now.earned |= 1ull << i;
            l_info("[TROPHY] earned: %d \"%s\"", i, trophies[i].name);
        }
    int news = now.earned != before;
    if (!news && (playing || !changed)) return; // the memory card is left alone in a fight
    sceKernelWaitSema(lock, 1, NULL);
    to_write = now;
    write_it = 1;
    to_give |= now.earned;
    sceKernelSignalSema(lock, 1);
    sceKernelSignalSema(wake, 1);
    changed = 0;
}

/*
 * Hooks
 */
__attribute__((used)) uintptr_t na_trophy_death_rest, na_trophy_damage_rest, na_trophy_complete_rest, na_trophy_buy_rest, na_trophy_silencer_rest;
void t_death_real(void *zombie, void *method);
void t_damage_real(void *p, uint32_t damage, void *method);
void t_complete_real(void *title, void *listener, void *method);
int t_buy_real(void *weapon, void *store, void *method);
void t_silencer_real(void *silencer, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type t_death_real, %function\nt_death_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #4\n ldr r12, =na_trophy_death_rest\n ldr pc, [r12]\n"
        ".type t_damage_real, %function\nt_damage_real: push {r4, r5, r6, lr}\n vpush {d8-d9}\n ldr r12, =na_trophy_damage_rest\n ldr pc, [r12]\n"
        ".type t_complete_real, %function\nt_complete_real: push {r4, r5, r6, r7, r11, lr}\n ldr r12, =na_trophy_complete_rest\n ldr r12, [r12]\n ldr r6, [r12, #0x1f4]\n bx r12\n"
        ".type t_buy_real, %function\nt_buy_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #12\n ldr r12, =na_trophy_buy_rest\n ldr pc, [r12]\n"
        ".type t_silencer_real, %function\nt_silencer_real: vmov.f32 s2, #1.0\n vldr s4, [r0, #28]\n ldr r12, =na_trophy_silencer_rest\n ldr pc, [r12]\n.ltorg\n");

static void death_na(void *zombie, void *method) {
    int counts = !*((uint8_t *)zombie + 28); // Entity.isDead
    // the people to rescue are "zombies" too
    if (counts && off_behaviour && strcmp(class_name(na_game_field(zombie, off_behaviour)), "AliveDoctorBehaviour") == 0) counts = 0;
    t_death_real(zombie, method);
    if (!counts) return;
    void *weapon = na_game_field(na_game_alive(player), off_weapon);
    if (!weapon) return;
    char id[24];
    ascii(*(void **)((uint8_t *)weapon + off_prefab), id, sizeof(id));
    int type = 0;
    while (type < TYPES && !is_word(weapons[type], id)) type++;
    now.kills++;
    level.kills++;
    if (type != MELEE) level.other_than_melee++;
    if (type < TYPES) now.by_type[type]++;
    else {
        static int told = 0;
        if (told++ < 5) l_warn("[TROPHY] weapon \"%s\" is of no known type", id);
    }
    if (silenced_shot && sceKernelGetProcessTimeWide() - silenced_shot < 700000) happened(SILENCED);
    changed = 1;
}

static void damage_na(void *p, uint32_t damage, void *method) {
    if ((int32_t)damage > 0) level.hurt = 1; // a float above zero
    t_damage_real(p, damage, method);
}

static void complete_na(void *title, void *listener, void *method) {
    // the delegate's target is what runs the level
    const char *by = class_name(listener ? *(void **)((uint8_t *)listener + 16) : NULL);
    l_info("[TROPHY] completed: %s", by);
    if (strcmp(by, "ZombiesCrowd") == 0) happened(STREET);
    else if (strcmp(by, "ZombiesRandomWeapon") == 0) happened(PARK);
    else if (strcmp(by, "GameSavingPeople") == 0) happened(RESCUE);
    else if (strcmp(by, "ZombiesAreaWave") == 0) happened(BRIDGE);
    cleared();
    t_complete_real(title, listener, method);
}

static int buy_na(void *weapon, void *store, void *method) {
    int bought = t_buy_real(weapon, store, method) & 0xFF;
    char id[24];
    ascii(*(void **)((uint8_t *)weapon + 16), id, sizeof(id)); // WeaponOfStore.id
    l_info("[TROPHY] buying %s: %d", id, bought);
    if (!bought || !id[0] || strpbrk(id, " \n")) return bought;
    for (int i = 0; i < now.n_bought; i++) if (strcmp(now.bought[i], id) == 0) return bought;
    if (now.n_bought < MAX_BOUGHT) {
        strcpy(now.bought[now.n_bought++], id);
        changed = 1;
    }
    return bought;
}

static void silencer_na(void *silencer, void *method) {
    silenced_shot = sceKernelGetProcessTimeWide();
    t_silencer_real(silencer, method);
}

void na_trophy_hooks(void) {
    if (!loaded) return;
    static const uint32_t death_old[2] = { 0xE92D4FF0, 0xE24DD004 }, damage_old[2] = { 0xE92D4070, 0xED2D8B04 },
                          complete_old[2] = { 0xE92D48F0, 0xE59F61F0 }, buy_old[2] = { 0xE92D4FF0, 0xE24DD00C },
                          silencer_old[2] = { 0xEEB71A00, 0xED902A07 };
    int n = na_tune_redirect(0xac57c4, death_old, death_na, &na_trophy_death_rest);
    if (!file_exists(DATA_PATH "inmortal.txt")) n += na_tune_redirect(0xa90190, damage_old, damage_na, &na_trophy_damage_rest);
    n += na_tune_redirect(0xab92b4, complete_old, complete_na, &na_trophy_complete_rest);
    n += na_tune_redirect(0xc1748c, buy_old, buy_na, &na_trophy_buy_rest);
    n += na_tune_redirect(0xbbcf14, silencer_old, silencer_na, &na_trophy_silencer_rest);
    l_info("[TROPHY] %d of 5 hooks", n);
}

void na_trophy_look_up(void) { // the fields, once the classes can be found
    off_behaviour = na_game_offset(na_game_class("", "ZombieInHome"), "entityBehaviour");
    off_prefab = na_game_offset(na_game_class("", "Weapon"), "prefabName");
    off_weapon = off_prefab ? na_game_offset(na_game_class("", "Player"), "currentWeapon") : 0;
}
