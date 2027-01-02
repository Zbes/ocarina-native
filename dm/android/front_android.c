// Android front end (NativeActivity, libdmhost.so): the app's window, input, lifecycle and log, around the host's main() (main.c).
//   This library is one game's host, libdmhost_<title ID>.so, started by the loader (loader.c) for the game the launcher picked (java Launcher.java).
//   Game files: <external files>/games/<title ID>/ — code/ (the modules rewritten with DM_TARGET=android: <name>.patched.bin, .fixups.tsv, .gates.tsv ...),
//   RomFS/ or RomFS.img, optionally aoc/, and launcher.txt (the settings screen's choices); switches for every game in <external files>/env.txt (KEY=VALUE per line,
//   as the iPhone's Documents/env.txt). Save data stays in the app's internal storage, a folder per game (saves/<title ID>), and so does the driver's pipeline cache
//   (cache/<title ID>). Without its game (or with DM_FORCE_SELFTEST, the launcher's self test) the host runs the built-in self test (assets/selftest:
//   dm/android/tests/selftest_nso.py, rewritten).
//   Log: the host's stderr goes to logcat (tag OcarinaNative; DroidPlay before 2026-12-15, nxnative before 0.5.0) and to <external files>/log.txt.
//   Window: Vulkan, on the NVN replay's device (gfx_vk.c). The window texture the game presented last is drawn scaled to fit (vkb_frame_lock);
//   before the first one, and without a game, a status screen. The device's Vulkan capabilities are written to the log at start.
//   Input: touches go to the virtual gamepad (Gamepad.java), and only to DM_REC beyond it (hle_touch.c: the game reads no touch screen); a physical controller is
//   player 1's (buttons by position, Nintendo's layout).
#include "dm.h"
#include "prev_file.h"   // the previous start's log and dumps (android_main)
#include "front.h"
#include "dm_input.h"
#include "nvn_obj.h"
#include <android/bitmap.h>
#include <android/log.h>
#include <android/window.h>   // AWINDOW_FLAG_KEEP_SCREEN_ON
#include <android_native_app_glue.h>
#include <jni.h>
#include <stdatomic.h>
#include <math.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include "gfx_vk.h"
#include "game_profile.h"   // DM_GAME_PAD_LAYOUT
#include "hle_haptics.h"
#include "app_version.h"
#include "front_hitch.h"
#include "scene_lab.h"
#include "fg_present.h"
#include "pace_borrow.h"   // the generalised pace-slack borrow and its scoring (1.9.9)
#include "fg_fence_wait.h"

int main(int argc, char **argv);   // main.c
void dm_focus_set(int st);
void dm_audio_suspend(int on);
void dm_gfx_suspend(int on);
void guest_clock_freeze_for(int reason, int on);   // hle_os.c

enum { ST_START, ST_SELFTEST, ST_PASS, ST_FAIL, ST_GAME, ST_ENDED, ST_CRASHED, ST_DEMO, ST_PREP };   // ST_PREP: the start-up list compiling before the game (prep_thread)
static int g_demo_frames;   // frames the NVN picture check presented (nvn_demo.c)
static _Atomic int g_state = ST_START;
static _Atomic int g_bg, g_side;
static _Atomic unsigned menu_changes;
static _Atomic uint64_t g_frames;
static char g_ext[512], g_int[512], g_game[600], g_last[160];   // g_game: <external files>/games/<title ID>
const char *dm_android_ext_dir(void) { return g_ext; }   // sprof.c
const char *dm_android_int_dir(void) { return g_int; }   // gfx_vk_npu.inc (the NPU's runtime, in the app's own folder)
static pthread_mutex_t g_txt_mu = PTHREAD_MUTEX_INITIALIZER;
static struct android_app *g_app;

// ---------- Log: stderr → logcat and log.txt ----------
// log.txt's lines carry the seconds since the app's start, "[  83.712] " (logcat has its own times): a stall, a scene's long frames or a compile is placed in time from the
// log alone (DM_LOG_TIME=0: without them). Every start's log is also kept as logs/<date>-<time>.txt, the newest LOG_KEEP of them, as peanuts-native keeps them, so a run
// the player made is there to read after later ones
#define LOG_KEEP 30
static int name_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void logs_prune(const char *dir) {   // the oldest of logs/*.txt past LOG_KEEP (their names sort by time)
    DIR *d = opendir(dir); if (!d) return; char *nm[512]; int n = 0; struct dirent *e;
    while ((e = readdir(d)) && n < 512) { size_t l = strlen(e->d_name); if (l > 4 && !strcmp(e->d_name + l - 4, ".txt")) nm[n++] = strdup(e->d_name); }
    closedir(d); qsort(nm, (size_t)n, sizeof *nm, name_cmp);
    for (int i = 0; i < n; i++) { if (i < n - LOG_KEEP) { char q[700]; snprintf(q, sizeof q, "%s/%s", dir, nm[i]); unlink(q); } free(nm[i]); }
}
static void *log_reader(void *p) {
    int fd = (int)(intptr_t)p; char path[600]; snprintf(path, sizeof path, "%s/log.txt", g_ext);
    FILE *f = fopen(path, "w"); char buf[4096]; size_t n = 0;
    const char *lt = getenv("DM_LOG_TIME"); int stamp = !(lt && *lt == '0');
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    FILE *kept = NULL; { char dir[600]; snprintf(dir, sizeof dir, "%s/logs", g_ext); mkdir(dir, 0777);
        time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm); char kp[700];
        snprintf(kp, sizeof kp, "%s/%04d%02d%02d-%02d%02d%02d.txt", dir, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        kept = fopen(kp, "w"); logs_prune(dir); }
    for (;;) {
        ssize_t k = read(fd, buf + n, sizeof buf - 1 - n);
        if (k <= 0) break;
        n += (size_t)k; buf[n] = 0;
        char *s = buf, *e;
        while ((e = memchr(s, '\n', buf + n - s))) {
            *e = 0;
            __android_log_write(strstr(s, "[RED]") || strstr(s, "FATAL") || strstr(s, "CRASH") ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, "OcarinaNative", s);   // the app's name (adb logcat -s OcarinaNative), as Launcher.TAG
            if (f || kept) { char ts[24] = ""; if (stamp) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
                    snprintf(ts, sizeof ts, "[%8.3f] ", (double)(t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9); }
                if (f) { fputs(ts, f); fputs(s, f); fputc('\n', f); fflush(f); }
                if (kept) { fputs(ts, kept); fputs(s, kept); fputc('\n', kept); fflush(kept); } }
            if (strstr(s, "selftest: PASS")) atomic_store(&g_state, ST_PASS);
            else if (strstr(s, "selftest: FAIL")) atomic_store(&g_state, ST_FAIL);
            if (strstr(s, "CRASH") || strstr(s, "FATAL")) atomic_store(&g_state, ST_CRASHED);
            pthread_mutex_lock(&g_txt_mu); snprintf(g_last, sizeof g_last, "%s", s); pthread_mutex_unlock(&g_txt_mu);
            s = e + 1;
        }
        n -= (size_t)(s - buf); memmove(buf, s, n);
        if (n == sizeof buf - 1) n = 0;   // a line longer than the buffer: dropped
    }
    if (f) fclose(f);
    if (kept) fclose(kept);
    return NULL;
}
static void log_start(void) {
    int pfd[2]; if (pipe(pfd)) return;
    dup2(pfd[1], 2); close(pfd[1]); setvbuf(stderr, NULL, _IOLBF, 0);
    pthread_t th; pthread_create(&th, NULL, log_reader, (void *)(intptr_t)pfd[0]); pthread_detach(th);
}

// ---------- Files ----------
static int exists(const char *p) { struct stat st; return !stat(p, &st); }
static void mkdirs(const char *p) { char b[600]; snprintf(b, sizeof b, "%s", p); for (char *s = b + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0755); *s = '/'; } mkdir(b, 0755); }
// <external files>/env.txt: KEY=VALUE per line; # comments. Then the game's launcher.txt, the settings screen's choices (java Launcher.java), the switches its profile
// asks for as this host was built (env_profile), and its defaults.txt, the language and the profile's switches when the game's files were pushed (build_android_from_nsp.py
// defaults_text), each without overriding what came before.
// One setting with two variables counts as one there (env_twin): the 3D size is DM_RENDER_ROWS (rows, the settings screen's) or DM_RENDER_SCALE (a factor), and the loader
// takes the rows first (loader.c dm_fps_state_apply), so a later file's rows must not come in beside an earlier file's factor: a test run's env.txt DM_RENDER_SCALE would
// lose to the launcher.txt of the player's last Play
static const char *env_twin(const char *key) { return !strcmp(key, "DM_RENDER_ROWS") ? "DM_RENDER_SCALE" : !strcmp(key, "DM_RENDER_SCALE") ? "DM_RENDER_ROWS" : NULL; }
static void env_line(const char *name, char *line, int over) {   // one KEY=VALUE line of name (its line end already cut)
    char *eq = strchr(line, '=');
    if (line[0] == '#' || !eq) return;
    *eq = 0; if (!over && getenv(line)) return;
    const char *twin = over ? NULL : env_twin(line);
    if (twin && getenv(twin)) { LOG("%s: %s=%s not taken: %s is set already, the same setting", name, line, eq + 1, twin); return; }
    setenv(line, eq + 1, 1); LOG("%s: %s=%s", name, line, eq + 1);
}
static void env_file(const char *dir, const char *name, int over) {
    char path[700]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "r"); if (!f) return;
    char line[1024];
    while (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; env_line(name, line, over); }
    fclose(f);
}
// The profile's Android switches as this host was built with them (game.py DM_GAME_ANDROID_DEFAULTS, from android_defaults.txt), before the game folder's defaults.txt:
// that file is written when the game's files are pushed (build_android_from_nsp.py defaults_text), so an app installed later kept the switches of that day. The phone's
// copy left out every switch added since: on the Odin 3s Ocarina of Time ran without DM_VK_UP_RANGE (2026-12-09), each texture upload waiting for the GPU's every pending
// write-back, about five times a second in Castle Town (2026-12-11). defaults.txt still gives the language and the RomFS path, and any key the profile no longer has.
// The launcher reads the same lines: they follow a marker line here, by which build_apk.py profile_text finds them in this library and packs them beside it as
// assets/profile/<title ID>.txt (Launcher.profileKeys). The settings screen took its choices, their defaults and Ocarina of Time's 3D sizes from defaults.txt alone, so a
// trimmed size list (2026-12-14) reached the in-game menu but not the launcher. The marker is a comment line, which env_line passes over
static const char g_android_profile[] = "#nxnative android profile\n" DM_GAME_ANDROID_DEFAULTS;
static void env_profile(void) {
    const char *p = g_android_profile; char line[1024];
    while (*p) { size_t n = strcspn(p, "\n"); if (n < sizeof line) { memcpy(line, p, n); line[n] = 0; env_line("profile", line, 0); } p += n; if (*p) p++; }
}
static int copy_assets(const char *dir, const char *to) {   // assets/<dir>/* → <to>/
    AAssetDir *d = AAssetManager_openDir(g_app->activity->assetManager, dir); if (!d) return 0;
    mkdirs(to); const char *name; int n = 0;
    while ((name = AAssetDir_getNextFileName(d))) {
        char a[300], o[700]; snprintf(a, sizeof a, "%s/%s", dir, name); snprintf(o, sizeof o, "%s/%s", to, name);
        AAsset *as = AAssetManager_open(g_app->activity->assetManager, a, AASSET_MODE_STREAMING); if (!as) continue;
        FILE *f = fopen(o, "wb"); char buf[65536]; int k;
        while (f && (k = AAsset_read(as, buf, sizeof buf)) > 0) fwrite(buf, 1, (size_t)k, f);
        if (f) fclose(f);
        AAsset_close(as); n++;
    }
    AAssetDir_close(d); return n;
}

// ---------- Sandbox checks (after the self test, with the host's handlers installed): what an app process may refuse that adb's shell allowed ----------
static volatile uint8_t *g_ck_page; static volatile int g_ck_hits, g_ck_write;
static int ck_fault(void *addr, int is_write, void *uc) {   // crash.c fault hook: a write to the read-only test page is let through
    (void)uc;
    if (!g_ck_page || (uint8_t *)addr < g_ck_page || (uint8_t *)addr >= g_ck_page + 4096) return 0;
    g_ck_hits++; g_ck_write = is_write; mprotect((void *)g_ck_page, 4096, PROT_READ | PROT_WRITE); return 1;
}
static int ck_file(const char *p, const char *want) { char b[64] = ""; FILE *f = fopen(p, "r"); if (!f) return 0; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; return !strcmp(b, want); }
static int ck_write(const char *p, const char *s) { FILE *f = fopen(p, "w"); if (!f) return 0; fputs(s, f); return !fclose(f); }
static void sandbox_checks(void) {
    char why[256] = ""; int ok = 1; LOG("sandbox checks: start");
#define CK(c, msg) do { if (!(c)) { ok = 0; snprintf(why + strlen(why), sizeof why - strlen(why), " %s (errno %d);", msg, errno); } } while (0)
    // 1. a write fault on a read-only page reaches the host's handler (the dirty-page tracker of the NVN layer works this way), past ART's signal chain
    g_ck_page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CK(g_ck_page != MAP_FAILED, "mmap");
    if (g_ck_page != MAP_FAILED) {
        dm_fault_hook_register(ck_fault);
        mprotect((void *)g_ck_page, 4096, PROT_READ);
        g_ck_page[100] = 42;
        CK(g_ck_hits == 1 && g_ck_write && g_ck_page[100] == 42, "write fault hook");
    }
    LOG("sandbox checks: write fault hook done (%d)", ok);
    // 2. the save transaction of hle_fs.c in the app's internal storage: a tree copy with its extended attributes, an atomic swap of two directories
    char a[600], b[600], f[700];
    snprintf(a, sizeof a, "%s/sbx_a", g_int); snprintf(b, sizeof b, "%s/sbx_b", g_int);
    snprintf(f, sizeof f, "rm -rf '%s' '%s'", a, b); system(f);
    CK(!mkdir(a, 0755), "mkdir");
    snprintf(f, sizeof f, "%s/f.txt", a); CK(ck_write(f, "one"), "write");
    CK(!setxattr(f, "org.d2rmobile.guest-name", "Name", 4, 0, XATTR_NOFOLLOW), "setxattr");
    CK(!clonefile(a, b, 0), "tree copy");
    snprintf(f, sizeof f, "%s/f.txt", b); char v[16] = ""; ssize_t k = getxattr(f, "org.d2rmobile.guest-name", v, sizeof v - 1, 0, XATTR_NOFOLLOW);
    CK(ck_file(f, "one") && k == 4 && !memcmp(v, "Name", 4), "copy content and xattr");
    CK(ck_write(f, "two"), "write copy");
    CK(!renamex_np(b, a, RENAME_SWAP), "renameat2 RENAME_EXCHANGE");
    snprintf(f, sizeof f, "%s/f.txt", a); CK(ck_file(f, "two"), "swapped content");
    snprintf(f, sizeof f, "rm -rf '%s' '%s'", a, b); system(f);
    LOG("sandbox checks: save transaction done (%d)", ok);
    // 3. a read of unmapped memory fails instead of faulting (crash reports, probes)
    uint64_t w; vm_size_t got = 0; CK(vm_read_overwrite(mach_task_self(), 8, 8, (vm_address_t)&w, &got) != KERN_SUCCESS, "unmapped read");
#undef CK
    if (ok) LOG("sandbox checks: PASS (write fault hook, save tree copy + xattr + atomic swap, unmapped read)");
    else { LOG("[RED] sandbox checks: FAIL:%s", why); atomic_store(&g_state, ST_FAIL); }
}

// ---------- The guest ----------
static int g_argc; static char *g_argv[8];
static void *guest_thread(void *p) {
    (void)p;
    int rc = main(g_argc, g_argv);
    LOG("host main returned %d", rc);
    // the self test's verdict is read off the log by log_reader, on its own thread: wait for it to have seen the line (up to 2 s)
    for (int i = 0; i < 200 && atomic_load(&g_state) == ST_SELFTEST; i++) usleep(10000);
    if (atomic_load(&g_state) == ST_PASS) sandbox_checks();
    if (atomic_load(&g_state) == ST_PASS) {   // the picture path: NVN calls → the Vulkan replay → this window (about 10 s)
        int nvn_demo_run(int frames);
        char d[600]; snprintf(d, sizeof d, "%s/demo", g_int);   // the synthetic shaders and their translation (tests/synth_shaders.py, tools/spv_android.py)
        if (copy_assets("demo", d)) setenv("DM_SPV_DIR", d, 0);
        atomic_store(&g_state, ST_DEMO); g_demo_frames = nvn_demo_run(600);
        atomic_store(&g_state, g_demo_frames == 600 ? ST_PASS : ST_FAIL);
        vkb_pipeline_cache_save();   // the demo's pipelines: the next start loads them
        const char *rt = getenv("DM_RUMBLE_TEST");   // env.txt: a game's vibration, as hle_hid.c sends it: both motors at 0.8 for half a second, then off
        if (rt && atoi(rt)) {
            dm_vibration_update u[2] = {{0, 0, {0.8f, 160, 0.8f, 320}}, {0, 1, {0.8f, 160, 0.8f, 320}}}; dm_haptics_send(u, 2); LOG("rumble check: on");
            usleep(500000); u[0].value = u[1].value = (dm_vibration){0, 160, 0, 320}; dm_haptics_send(u, 2); LOG("rumble check: off");
        }
    }
    int st = atomic_load(&g_state); if (st == ST_GAME || st == ST_SELFTEST) atomic_store(&g_state, ST_ENDED);
    return NULL;
}
// The guest's main thread is the thread main() runs on: it returns into bionic afterwards, so x18 goes back to bionic's value (dm.h dm_slots_x18_restore)
void front_run(void (*guest)(void)) { guest(); dm_slots_x18_restore(); }
static void guest_start(void) {
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8 << 20);
    pthread_t th; if (pthread_create(&th, &a, guest_thread, NULL)) { LOG("[RED] cannot start the guest thread"); atomic_store(&g_state, ST_FAIL); return; }
    pthread_detach(th);
}
// Before the game's thread: the start-up list compiles what the driver's cache lacks (gfx_vk_draw.inc vk_prewarm_first), on the start screen (status_draw, ST_PREP),
// rather than beside play; with nothing to compile, the game starts at once and the list runs at its 30th present, as before
static void *prep_thread(void *p) {
    (void)p; pthread_setname_np(pthread_self(), "prep");
    int vk_prewarm_first(void);
    int r = vk_prewarm_first();
    LOG("[perf] prewarm=%d driver=%s", r, vk_driver_name() ? "custom" : "system");
    if (r == 1) LOG("start-up list: compiled before the game; the game starts now");
    if (r == 2) LOG("start-up list: Play now: the game starts; the rest compiles beside play");
    if (atomic_load(&g_state) == ST_PREP) atomic_store(&g_state, ST_GAME);
    guest_start();
    return NULL;
}
static void start_host(void) {
    char code[700], buf[700];
    snprintf(code, sizeof code, "%s/code", g_game);
    // a folder per game: saves/<id> (hle_fs.c makes <DM_SAVE>_device beside it for a device save), the driver's pipeline cache in cache/<id>
    snprintf(buf, sizeof buf, "%s/saves", g_int); mkdirs(buf);
    snprintf(buf, sizeof buf, "%s/saves/%s", g_int, DM_GAME_ID); setenv("DM_SAVE", buf, 0);
    snprintf(buf, sizeof buf, "%s/temp", g_int); mkdirs(buf); setenv("DM_TEMP", buf, 0);
    // The game's driver cache, or the self test's own: the self test has none of the game's shaders and a list of its own, and on the game's cache its start-up list and
    // lean copies (gfx_vk_pcx.inc) took both shards to 0 MB while the seeds' markers stayed, so every place compiled in play after it (the second Odin 3, 2026-12-16)
    snprintf(buf, sizeof buf, "%s/main.fixups.tsv", code); int game = exists(buf) && !getenv("DM_FORCE_SELFTEST");
    const char *cdir = game ? DM_GAME_ID : "selftest";
    snprintf(buf, sizeof buf, "%s/cache/%s", g_int, cdir); mkdirs(buf);
    snprintf(buf, sizeof buf, "%s/cache/%s/pipeline.cache", g_int, cdir); setenv("DM_PIPELINE_CACHE", buf, 0);   // gfx_vk_draw.inc
    { void vk_pcache_preload(void); vk_pcache_preload(); }   // its file read now, beside the boot, not by the first pipeline (gfx_vk_draw.inc)
    setenv("DM_AUDIO", "1", 0);
    // the NPU's runtime (gfx_vk_npu.inc, npu_rt.c): the DSP's loader reads QNN's skel from the folders here, the app's own first. Set now, before the host's threads
    snprintf(buf, sizeof buf, "%s/npu;/vendor/dsp/cdsp;/vendor/lib/rfsa/adsp;/vendor/dsp;/system/lib/rfsa/adsp", g_int); setenv("ADSP_LIBRARY_PATH", buf, 0);
    setenv("DM_OPMODE", "0", 0);   // a phone is a handheld: games draw at the panel's 720p, not the TV's 1080p (the Adreno 619 cannot keep docked passes at 60 fps); env.txt DM_OPMODE=1 overrides
    // gfx_vk_draw.inc dump_write; made at every start: the request files beside it (shot_now, dump_now, threads_now, vk_mid) are looked up as <DM_DUMP_DIR>/../<name>,
    // which does not resolve while the folder is missing, so on a fresh install none of them was ever seen
    snprintf(buf, sizeof buf, "%s/dump", g_ext); setenv("DM_DUMP_DIR", buf, 0); mkdirs(buf);
    if (game) {
        setenv("DM_ROOT", g_game, 0);
        // An image somewhere else, which env.txt, launcher.txt or defaults.txt names (build_android_from_nsp.py --romfs-dir: an SD card's folder), wins over the game folder's.
        // Said here in the player's words: the host's mount only finds no game files
        const char *rf = getenv("DM_ROMFS");
        if (rf && *rf && strncmp(rf, "fd:", 3) && access(rf, R_OK))
            LOG("[RED] the game's RomFS %s (DM_ROMFS) %s: copy the game's RomFS.img there, or install the game again without --romfs-dir", rf, errno == EACCES
                ? "can't be read by the app: Android 11 and later let it read only its own folders, Android/data/<its package> on the phone or its SD card"
                : "is missing (the SD card taken out, or the image not copied yet)");
        snprintf(buf, sizeof buf, "%s/RomFS", g_game);   // a RomFS folder, or the packing script's RomFS image (hle_fs.c reads one as it is)
        if (!exists(buf)) snprintf(buf, sizeof buf, "%s/RomFS.img", g_game);
        // or the index over the player's .nup that the phone's own Prepare made (phone_pack.py, DMROMFS2): GameActivity gives the .nup as DM_ROMFS_BASE
        if (!exists(buf)) {
            snprintf(buf, sizeof buf, "%s/RomFS.nup.img", g_game);
            if (exists(buf) && !getenv("DM_ROMFS_BASE")) LOG("[RED] the game reads its files from your .nup, which could not be opened: pick it again in the launcher");
        }
        if (exists(buf)) setenv("DM_ROMFS", buf, 0);
        snprintf(buf, sizeof buf, "%s/aoc", g_game); if (exists(buf)) setenv("DM_AOC_DIR", buf, 0);
        snprintf(buf, sizeof buf, "%s/spv", g_game); setenv("DM_SPV_DIR", buf, 0);   // the game's shaders translated for Vulkan (gfx_vk_draw.inc)
        // the pipelines of this build recorded on another device, made at the first start behind this device's own list (gfx_vk_draw.inc prewarm_thread): the install copies
        // the game profile's pipelines.keys4 here
        snprintf(buf, sizeof buf, "%s/pipelines.keys4", g_game); if (exists(buf)) setenv("DM_VK_PREWARM_SEED", buf, 0);
        snprintf(buf, sizeof buf, "%s/pipelines_cs.txt", g_game); if (exists(buf)) setenv("DM_VK_PREWARM_CS_SEED", buf, 0);   // and its compute shaders' keys
        // Shaders the game compiles at run time with its own GLSLC are saved there (hle_glslc.c: only new ones, and only a game that calls glslcCompile writes any); the packing
        // script pulls the new ones on its next build or install and translates them (build_android_from_nsp.py pull_captures). env.txt can point it elsewhere
        snprintf(buf, sizeof buf, "%s/glslc_capture", g_game); setenv("DM_GLSLC_CAPTURE", buf, 0);
        // Shared fonts (hle_sdk16.c): the packing script's nintendo_ext.ttf (the button icons) and standard.ttf (a hinted TrueType font). The system's Roboto only stands
        // in for a game packed without a standard.ttf: it has no TrueType hinting, and Super Smash Bros. Ultimate crashes at boot on an unhinted font
        snprintf(buf, sizeof buf, "%s/font", g_game); if (exists(buf)) setenv("DM_FONT_DIR", buf, 0);
        snprintf(buf, sizeof buf, "%s/font/standard.ttf", g_game);
        if (!exists(buf) && exists("/system/fonts/Roboto-Regular.ttf")) setenv("DM_SHARED_FONT", "/system/fonts/Roboto-Regular.ttf", 0);
        g_argv[0] = "dmhost"; g_argv[1] = strdup(code); g_argc = 2;
        atomic_store(&g_state, ST_PREP); LOG("game in %s", code);
    } else {
        { struct stat st; snprintf(buf, sizeof buf, "%s/main.fixups.tsv", code);   // a game copied there that the app may not read (folders adb made without access for it: Android 15)
          if (stat(buf, &st) && errno == EACCES) LOG("[RED] the game in %s cannot be read by the app (permission denied): run the packing script again, or chmod its folders 0777 from adb shell", code); }
        snprintf(buf, sizeof buf, "%s/selftest", g_int);
        if (!copy_assets("selftest", buf)) { LOG("[RED] no game in %s and no self test in the app's assets", code); atomic_store(&g_state, ST_FAIL); return; }
        setenv("DM_DBG", "1", 1);
        g_argv[0] = "dmhost"; g_argv[1] = strdup(buf); g_argv[2] = "main"; g_argc = 3;
        atomic_store(&g_state, ST_SELFTEST); LOG("no game in %s: running the self test", code);
    }
    if (atomic_load(&g_state) == ST_PREP) { pthread_t th; if (!pthread_create(&th, NULL, prep_thread, NULL)) { pthread_detach(th); return; } atomic_store(&g_state, ST_GAME); }
    guest_start();
}

// ---------- Front end interface (front.h) ----------
int front_has_window(void) { return 1; }
int front_screen_max_fps(void) { return 0; }
int front_ctrl_support(int min, int max) { (void)min; (void)max; return -1; }   // no controller prompt yet: the applet closes as the player would (hle_hid.c ctrl_support)
static jclass g_gp;   // org.nxnative.android.Gamepad (java/), from the activity's class loader
// The replay's present: a frame for the main thread to show (frame_draw). Its loop slept up to 4 ms in ALooper_pollOnce between looks, so each frame went to the swapchain
// 0-4 ms after it was ready; the pacer asks for it half a refresh before its vsync (gfx_vk_vsync.inc vs_show_time), and in Ocarina of Time's intro movie (60 pictures a
// second at 120 Hz, the Odin 3) 331 of 1800 presents came after that time and 181 of 2100 pictures stayed 3 refreshes, the next 1 (2026-12-11). The looper is woken now.
// DM_VK_PRESENT_WAKE=0: as before (a diagnostic)
static int present_wake_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_PRESENT_WAKE"); v = !(e && *e == '0'); if (!v) LOG("[front] DM_VK_PRESENT_WAKE=0: a frame is shown at the main loop's next look, up to 4 ms later"); } return v; }
void front_android_present(const tex_t *t, const int crop[4]) {
    (void)t; (void)crop; atomic_fetch_add(&g_frames, 1);
    if (g_app && g_app->looper && present_wake_on()) ALooper_wake(g_app->looper);
}

// ---------- Vulkan ----------
static VkInstance g_inst; static VkPhysicalDevice g_pd; static VkDevice g_dev; static VkQueue g_q; static uint32_t g_qf;
#include "window_extent.h"
static VkSurfaceKHR g_surf; static VkSwapchainKHR g_sc; static VkImage g_img[8]; static uint32_t g_nimg; static VkFormat g_fmt; static VkExtent2D g_ext2;
static VkExtent2D g_window_extent;
// The HUD bitmap is built on the UI thread. Publish a consistent pair only
// after the actual swapchain (including a native-size fallback) is ready.
static _Atomic uint64_t g_hud_widths;
static int g_sc_srgb, g_sc_has_srgb;   // the swapchain made in R8G8B8A8_SRGB; the surface lists it (sc_encoding)
static VkCommandPool g_cpool; static VkCommandBuffer g_cb; static VkBuffer g_stg; static VkDeviceMemory g_stgm; static void *g_stgp; static VkDeviceSize g_stg_sz;
// The submit fence protects the acquire semaphore. The compositor may
// still be waiting on a render-finished semaphore after that fence. Reuse
// each only when the matching swapchain image is acquired again.
static VkCommandBuffer fg_prefix;
static VkFence g_copy_fence;
static VkFence g_fence; static VkSemaphore g_acq, g_done[8];
static int g_submit_broken, g_async_fence; // status or FG history still in flight
static fg_waiter mid_waiter=FG_WAITER_INIT;
static int mid_wait_enabled;
static struct mid_stats {
    uint64_t waits, delays, peak_delay;
    unsigned instant, complete, timed_out, fallback;
} mid_stats;
static void fg_window_down(void);
static void compose_down(void);
static char g_vk_why[160];   // the call that failed last, for the fallback's line (vk_window_first)
static int vk_bad(const char *call, VkResult r) {
    LOG("[RED] Vulkan: %s = %d", call, r);
    snprintf(g_vk_why, sizeof g_vk_why, "%.*s: %s", (int)strcspn(call, "("), call, vk_result_str(r));
    return 0;
}
#define VKC(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) return vk_bad(#x, r_); } while (0)

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name) { for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1; return 0; }
// What the NVN replay will need from this GPU (BC textures, bindless descriptor pools, geometry and transform feedback, border colors)
static void vk_probe(void) {
    VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(g_pd, &pr);
    VkPhysicalDeviceDescriptorIndexingFeatures di = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
    VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &di};
    vkGetPhysicalDeviceFeatures2(g_pd, &f2);
    VkPhysicalDeviceFeatures *f = &f2.features;
    uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(g_pd, NULL, &ne, NULL);
    VkExtensionProperties *e = calloc(ne ? ne : 1, sizeof *e); vkEnumerateDeviceExtensionProperties(g_pd, NULL, &ne, e);
    LOG("vulkan: %s, API %u.%u.%u, driver %#x, vendor %#x device %#x", pr.deviceName, VK_API_VERSION_MAJOR(pr.apiVersion), VK_API_VERSION_MINOR(pr.apiVersion),
        VK_API_VERSION_PATCH(pr.apiVersion), pr.driverVersion, pr.vendorID, pr.deviceID);
    LOG("vulkan textures: BC %d, ETC2 %d, ASTC LDR %d; geometry shader %d, tessellation %d, storage image write without format %d, fragment stores %d, independent blend %d, depth clamp %d, logic op %d, multi viewport %d, wide lines %d",
        f->textureCompressionBC, f->textureCompressionETC2, f->textureCompressionASTC_LDR, f->geometryShader, f->tessellationShader, f->shaderStorageImageWriteWithoutFormat,
        f->fragmentStoresAndAtomics, f->independentBlend, f->depthClamp, f->logicOp, f->multiViewport, f->wideLines);
    LOG("vulkan descriptor indexing: runtime arrays %d, partially bound %d, update after bind sampled images %d, nonuniform sampled image indexing %d, variable count %d",
        di.runtimeDescriptorArray, di.descriptorBindingPartiallyBound, di.descriptorBindingSampledImageUpdateAfterBind, di.shaderSampledImageArrayNonUniformIndexing, di.descriptorBindingVariableDescriptorCount);
    LOG("vulkan limits: per stage samplers %u, sampled images %u, storage buffers %u, uniform buffers %u; max image 2D %u, push constants %u, compute shared memory %u",
        pr.limits.maxPerStageDescriptorSamplers, pr.limits.maxPerStageDescriptorSampledImages, pr.limits.maxPerStageDescriptorStorageBuffers, pr.limits.maxPerStageDescriptorUniformBuffers,
        pr.limits.maxImageDimension2D, pr.limits.maxPushConstantsSize, pr.limits.maxComputeSharedMemorySize);
    static const char *want[] = {"VK_EXT_custom_border_color", "VK_EXT_transform_feedback", "VK_EXT_descriptor_indexing", "VK_KHR_dynamic_rendering", "VK_EXT_extended_dynamic_state",
                                 "VK_EXT_extended_dynamic_state2", "VK_EXT_extended_dynamic_state3", "VK_KHR_push_descriptor", "VK_EXT_index_type_uint8", "VK_EXT_depth_clip_enable",
                                 "VK_EXT_provoking_vertex", "VK_EXT_vertex_attribute_divisor", "VK_KHR_draw_indirect_count", "VK_EXT_conditional_rendering", "VK_KHR_shader_float16_int8",
                                 "VK_EXT_external_memory_host", "VK_KHR_buffer_device_address", "VK_EXT_descriptor_buffer",
                                 "VK_EXT_vertex_input_dynamic_state", "VK_EXT_graphics_pipeline_library", "VK_EXT_shader_object", "VK_KHR_pipeline_binary"};
    char line[1400]; int k = snprintf(line, sizeof line, "vulkan extensions (%u):", ne);
    for (unsigned i = 0; i < sizeof want / sizeof *want && k < (int)sizeof line - 64; i++) k += snprintf(line + k, sizeof line - k, " %s %s", want[i] + 3, has_ext(e, ne, want[i]) ? "yes" : "no");
    LOG("%s", line); free(e);
}
static int vk_init(void) {   // the NVN replay's device (gfx_vk.c vkb): the window's swapchain and the game's textures are on one queue
    if (g_inst) return 1;
    vkb_ctx *c = vkb();
    if (!c || !c->has_surface || !c->has_swapchain) { LOG("[RED] Vulkan: no device with a window surface"); snprintf(g_vk_why, sizeof g_vk_why, "no device with a window surface"); return 0; }
    g_inst = c->inst; g_pd = c->pd; g_dev = c->dev; g_q = c->q; g_qf = c->qf;
    vk_probe();
    VkCommandPoolCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = g_qf};
    VKC(vkCreateCommandPool(g_dev, &pc, NULL, &g_cpool));
    VkCommandBufferAllocateInfo ca = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = g_cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    VKC(vkAllocateCommandBuffers(g_dev, &ca, &g_cb));
    VkFenceCreateInfo fc = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT}; VKC(vkCreateFence(g_dev, &fc, NULL, &g_fence));
    // Keep the one-submit path on allocation failure or explicit opt-out.
    const char *split=getenv("DM_VK_FG_SPLIT");
    VkFence copy_fence;
    if ((!split || strcmp(split,"0")) && vkCreateFence(g_dev,&fc,NULL,&copy_fence)==VK_SUCCESS) {
        VkCommandBuffer prefix;
        if (vkAllocateCommandBuffers(g_dev,&ca,&prefix)==VK_SUCCESS) {
            fg_prefix=prefix; g_copy_fence=copy_fence;
        } else vkDestroyFence(g_dev,copy_fence,NULL);
    }
    VkSemaphoreCreateInfo sc = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}; VKC(vkCreateSemaphore(g_dev, &sc, NULL, &g_acq));
    return 1;
}
static void hud_window_down(void);   // the performance overlay's views and framebuffers on the swapchain's images (below)
static void vk_window_down(void) {
    if (!g_dev) return;
    fg_wait_stop(&mid_waiter);
    mid_stats=(struct mid_stats){0};
    pthread_mutex_lock(&vkb()->qmu); vkDeviceWaitIdle(g_dev); pthread_mutex_unlock(&vkb()->qmu);
    g_async_fence=0;
    hud_window_down();
    fg_window_down();
    for (unsigned i=0; i<8; ++i) {
        if (g_done[i]) vkDestroySemaphore(g_dev,g_done[i],NULL);
        g_done[i]=VK_NULL_HANDLE;
    }
    if (g_stg) { vkDestroyBuffer(g_dev, g_stg, NULL); vkFreeMemory(g_dev, g_stgm, NULL); g_stg = VK_NULL_HANDLE; g_stgp = NULL; }
    if (g_sc) { vkDestroySwapchainKHR(g_dev, g_sc, NULL); g_sc = VK_NULL_HANDLE; }
    if (g_surf) { vkDestroySurfaceKHR(g_inst, g_surf, NULL); g_surf = VK_NULL_HANDLE; }
}
static int vk_window_up(ANativeWindow *w) {
    if (!vk_init()) return 0;
    VkAndroidSurfaceCreateInfoKHR si = {.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = w};
    VKC(vkCreateAndroidSurfaceKHR(g_inst, &si, NULL, &g_surf));
    VkBool32 ok = 0; vkGetPhysicalDeviceSurfaceSupportKHR(g_pd, g_qf, g_surf, &ok);
    if (!ok) { LOG("[RED] Vulkan: the queue cannot present"); snprintf(g_vk_why, sizeof g_vk_why, "the queue cannot present"); return 0; }
    VkSurfaceCapabilitiesKHR cap; VKC(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_pd, g_surf, &cap));
    uint32_t nf = 0; vkGetPhysicalDeviceSurfaceFormatsKHR(g_pd, g_surf, &nf, NULL);
    VkSurfaceFormatKHR fm[32]; if (nf > 32) nf = 32; vkGetPhysicalDeviceSurfaceFormatsKHR(g_pd, g_surf, &nf, fm);
    g_fmt = fm[0].format; VkColorSpaceKHR cs = fm[0].colorSpace; g_sc_has_srgb = 0;
    for (uint32_t i = 0; i < nf; i++) if (fm[i].format == VK_FORMAT_R8G8B8A8_SRGB) g_sc_has_srgb = 1;
    VkFormat want = g_sc_srgb && g_sc_has_srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;   // the frame's encoding (sc_encoding)
    for (uint32_t i = 0; i < nf; i++) if (fm[i].format == want) { g_fmt = fm[i].format; cs = fm[i].colorSpace; }
    g_ext2 = cap.currentExtent.width != 0xFFFFFFFFu ? cap.currentExtent : (VkExtent2D){(uint32_t)ANativeWindow_getWidth(w), (uint32_t)ANativeWindow_getHeight(w)};
    g_window_extent=g_ext2;
    const char *window_rows=getenv("DM_WINDOW_ROWS");
    unsigned requested_rows=window_rows ? (unsigned)strtoul(window_rows,NULL,10) : 0;
    int scaled=window_extent(g_ext2.width,g_ext2.height,requested_rows,
        cap.minImageExtent.width,cap.minImageExtent.height,cap.maxImageExtent.width,cap.maxImageExtent.height,
        &g_ext2.width,&g_ext2.height);
    // The picture is drawn upright in the window's orientation (the extent above) with the identity transform, and the compositor rotates it for the
    // display; the current transform (90° in landscape) would ask for a picture drawn pre-rotated
    VkSurfaceTransformFlagBitsKHR xf = cap.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : cap.currentTransform;
    VkSwapchainCreateInfoKHR sc = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = g_surf, .minImageCount = cap.minImageCount < 3 && cap.maxImageCount >= 3 ? 3 : cap.minImageCount,
        .imageFormat = g_fmt, .imageColorSpace = cs, .imageExtent = g_ext2, .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE, .preTransform = xf, .compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = 1};
    if (!(cap.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)) sc.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (vk_driver_fail("swapchain")) { snprintf(g_vk_why, sizeof g_vk_why, "DM_VK_DRIVER_FAIL=swapchain"); return 0; }   // a test, with the surface made: its teardown is tried too
    if (scaled) {
        VkResult created=vkCreateSwapchainKHR(g_dev,&sc,NULL,&g_sc);
        if (created!=VK_SUCCESS) {
            LOG("[RED] window size rejected (%d), retrying native extent",created);
            sc.imageExtent=g_ext2=g_window_extent;
            g_sc=VK_NULL_HANDLE;
            VKC(vkCreateSwapchainKHR(g_dev,&sc,NULL,&g_sc));
        }
    } else {
        VKC(vkCreateSwapchainKHR(g_dev,&sc,NULL,&g_sc));
    }
    LOG("[perf] display_target docked=%d window_rows=%u surface=%ux%u swap=%ux%u",
        getenv("DM_OPMODE") && !strcmp(getenv("DM_OPMODE"),"1"),requested_rows,
        g_window_extent.width,g_window_extent.height,g_ext2.width,g_ext2.height);
    g_nimg = 8; VKC(vkGetSwapchainImagesKHR(g_dev, g_sc, &g_nimg, g_img));
    VkSemaphoreCreateInfo done = {.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (uint32_t i=0; i<g_nimg; ++i) {
        VkResult made = vkCreateSemaphore(g_dev,&done,NULL,&g_done[i]);
        if (made!=VK_SUCCESS) {
            g_done[i]=VK_NULL_HANDLE;
            vk_window_down();
            return vk_bad("vkCreateSemaphore",made);
        }
    }
    // Staging buffer the status picture is drawn into (host visible), copied to the swapchain image each refresh
    g_stg_sz = (VkDeviceSize)g_ext2.width * g_ext2.height * 4;
    VkBufferCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = g_stg_sz, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VKC(vkCreateBuffer(g_dev, &bc, NULL, &g_stg));
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(g_dev, g_stg, &mr);
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
    uint32_t mt = 0; for (; mt < mp.memoryTypeCount; mt++) if ((mr.memoryTypeBits >> mt & 1) && (mp.memoryTypes[mt].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) break;
    VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt};
    VKC(vkAllocateMemory(g_dev, &ma, NULL, &g_stgm)); VKC(vkBindBufferMemory(g_dev, g_stg, g_stgm, 0)); VKC(vkMapMemory(g_dev, g_stgm, 0, g_stg_sz, 0, &g_stgp));
    LOG("window %ux%u, swapchain %u images, format %d", g_ext2.width, g_ext2.height, g_nimg, g_fmt);
    atomic_store(&g_hud_widths, ((uint64_t)g_window_extent.width << 32) | g_ext2.width);
    return 1;
}
static void vk_front_down(void) {   // everything vk_init and vk_window_up made, so the device can be made again (vk_window_first)
    vk_window_down();
    if (g_dev) {
        compose_down();
        if (g_copy_fence) vkDestroyFence(g_dev,g_copy_fence,NULL);
        fg_prefix=VK_NULL_HANDLE; g_copy_fence=VK_NULL_HANDLE;
        if (g_acq) vkDestroySemaphore(g_dev, g_acq, NULL);
        if (g_fence) vkDestroyFence(g_dev, g_fence, NULL);
        if (g_cpool) vkDestroyCommandPool(g_dev, g_cpool, NULL);   // and g_cb with it
    }
    g_acq = VK_NULL_HANDLE; g_fence = VK_NULL_HANDLE; g_cpool = VK_NULL_HANDLE; g_cb = VK_NULL_HANDLE;
    g_inst = VK_NULL_HANDLE; g_pd = VK_NULL_HANDLE; g_dev = VK_NULL_HANDLE; g_q = VK_NULL_HANDLE;
}
// The first window comes before the host starts (on_cmd), so the front end's are the only Vulkan objects yet. When a DM_VK_DRIVER driver makes the device but can't put a
// picture on the window (a surface or swapchain it fails), they, the device and the instance are destroyed and made again on the system's driver (gfx_vk.c vkb_fallback):
// before this, the game ran with no picture. A later window can't do this, as the game's textures, buffers and pipelines live on the device by then
static void vk_window_first(ANativeWindow *w) {
    g_vk_why[0] = 0;
    if (vk_window_up(w) || !vk_driver_name()) return;
    char why[200]; snprintf(why, sizeof why, "the first window failed (%s)", g_vk_why[0] ? g_vk_why : "the line above says where");
    vk_front_down();
    if (vkb_fallback(why)) vk_window_up(w);
}

// ---------- Status picture: text drawn with android.graphics (JNI) into a bitmap, copied into the staging buffer ----------
static JNIEnv *g_env; static jobject g_bmp, g_canvas, g_paint; static jmethodID g_drawText, g_drawColor, g_setColor, g_setTextSize, g_drawRect, g_drawRRect;
static int status_canvas(uint32_t w, uint32_t h) {
    JNIEnv *e = g_env;
    if (g_bmp) { (*e)->DeleteGlobalRef(e, g_bmp); (*e)->DeleteGlobalRef(e, g_canvas); (*e)->DeleteGlobalRef(e, g_paint); g_bmp = NULL; }
    jclass cfg = (*e)->FindClass(e, "android/graphics/Bitmap$Config"), bmp = (*e)->FindClass(e, "android/graphics/Bitmap");
    jclass cv = (*e)->FindClass(e, "android/graphics/Canvas"), pt = (*e)->FindClass(e, "android/graphics/Paint");
    if (!cfg || !bmp || !cv || !pt) { (*e)->ExceptionClear(e); return 0; }
    jobject argb = (*e)->GetStaticObjectField(e, cfg, (*e)->GetStaticFieldID(e, cfg, "ARGB_8888", "Landroid/graphics/Bitmap$Config;"));
    jobject b = (*e)->CallStaticObjectMethod(e, bmp, (*e)->GetStaticMethodID(e, bmp, "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;"), (jint)w, (jint)h, argb);
    jobject c = (*e)->NewObject(e, cv, (*e)->GetMethodID(e, cv, "<init>", "(Landroid/graphics/Bitmap;)V"), b);
    jobject p = (*e)->NewObject(e, pt, (*e)->GetMethodID(e, pt, "<init>", "(I)V"), (jint)1);   // ANTI_ALIAS_FLAG
    if ((*e)->ExceptionCheck(e) || !b || !c || !p) { (*e)->ExceptionClear(e); return 0; }
    g_bmp = (*e)->NewGlobalRef(e, b); g_canvas = (*e)->NewGlobalRef(e, c); g_paint = (*e)->NewGlobalRef(e, p);
    g_drawText = (*e)->GetMethodID(e, cv, "drawText", "(Ljava/lang/String;FFLandroid/graphics/Paint;)V");
    g_drawColor = (*e)->GetMethodID(e, cv, "drawColor", "(I)V");
    g_drawRect = (*e)->GetMethodID(e, cv, "drawRect", "(FFFFLandroid/graphics/Paint;)V");
    g_drawRRect = (*e)->GetMethodID(e, cv, "drawRoundRect", "(FFFFFFLandroid/graphics/Paint;)V");
    g_setColor = (*e)->GetMethodID(e, pt, "setColor", "(I)V");
    g_setTextSize = (*e)->GetMethodID(e, pt, "setTextSize", "(F)V");
    return 1;
}
static void text(const char *s, float x, float y, float size, uint32_t argb) {
    JNIEnv *e = g_env; jstring js = (*e)->NewStringUTF(e, s);
    (*e)->CallVoidMethod(e, g_paint, g_setColor, (jint)argb); (*e)->CallVoidMethod(e, g_paint, g_setTextSize, (jfloat)size);
    (*e)->CallVoidMethod(e, g_canvas, g_drawText, js, (jfloat)x, (jfloat)y, g_paint); (*e)->DeleteLocalRef(e, js);
}
static void rect(float x0, float y0, float x1, float y1, uint32_t argb) {
    JNIEnv *e = g_env; if (!g_drawRect) return;
    (*e)->CallVoidMethod(e, g_paint, g_setColor, (jint)argb); (*e)->CallVoidMethod(e, g_canvas, g_drawRect, (jfloat)x0, (jfloat)y0, (jfloat)x1, (jfloat)y1, g_paint);
}
static void rrect(float x0, float y0, float x1, float y1, float r, uint32_t argb) {
    JNIEnv *e = g_env; if (!g_drawRRect) { rect(x0, y0, x1, y1, argb); return; }
    (*e)->CallVoidMethod(e, g_paint, g_setColor, (jint)argb); (*e)->CallVoidMethod(e, g_canvas, g_drawRRect, (jfloat)x0, (jfloat)y0, (jfloat)x1, (jfloat)y1, (jfloat)r, (jfloat)r, g_paint);
}
// The bitmap is rendered by the same UI code as the launcher. Only normalized
// hit coordinates cross over to the touch window on Android's UI thread.
static _Atomic float g_prep_btn[4];
int vk_prewarm_progress(int *done, int *total);
static void prep_draw(float u, int d, int n) {
    double vk_prewarm_secs(void);
    double s = vk_prewarm_secs();
    int minutes = 0;
    // the minutes left at the pace of the graphics pipelines over the last two minutes. Not before them: the compute pipelines come first, quick ones (or what an
    // earlier start left in the cache: 4,000 in 3 s after a stop, when the pace since the start said "about 1 min left" of 10) and then the largest kernels one at a
    // time (on the Odin 3, 250 pipelines in two minutes, which would have said 80 minutes), while the graphics pipelines go at a steady pace
    int vk_prewarm_compute(void); int cc = vk_prewarm_compute();
    static double ht[16]; static int hd[16], hn; static double hlast = -1;
    if (s < hlast) hn = 0;   // (another run of the list)
    if (d >= cc && (hn == 0 || s - hlast >= 10)) { if (hn == 16) { memmove(ht, ht + 1, 15 * sizeof *ht); memmove(hd, hd + 1, 15 * sizeof *hd); hn--; } ht[hn] = s; hd[hn++] = d; hlast = s; }
    int o = 0; while (o < hn - 1 && s - ht[o + 1] >= 120) o++;   // the newest sample two minutes old or more (or the first)
    if (hn > 1 && d > hd[o] && d < n && s - ht[o] >= 30) {
        minutes = (int)((s - ht[o]) * (n - d) / (d - hd[o]) / 60.0 + 0.5);
        if (minutes < 1) minutes = 1;
    }
    JNIEnv *e = g_env;
    jobject act = g_app->activity->clazz;
    static jmethodID draw;
    static int unavailable;
    if (!draw && !unavailable) {
        jclass cl = (*e)->GetObjectClass(e, act);
        if (cl) {
            draw = (*e)->GetMethodID(e, cl, "drawPreparation", "(Landroid/graphics/Canvas;IIIIZ)[F");
            (*e)->DeleteLocalRef(e, cl);
        }
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        unavailable = !draw;
    }
    if (draw && !unavailable) {
        jfloatArray target = (jfloatArray)(*e)->CallObjectMethod(e, act, draw, g_canvas, d, n, (jint)s, minutes,
            (jboolean)(vk_driver_name() != NULL));
        if (!(*e)->ExceptionCheck(e) && target && (*e)->GetArrayLength(e, target) == 4) {
            jfloat r[4];
            (*e)->GetFloatArrayRegion(e, target, 0, 4, r);
            (*e)->DeleteLocalRef(e, target);
            if (!(*e)->ExceptionCheck(e)) {
                g_prep_btn[0] = r[0]; g_prep_btn[1] = r[1]; g_prep_btn[3] = r[3]; g_prep_btn[2] = r[2];
                return;
            }
        } else if (target) (*e)->DeleteLocalRef(e, target);
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        unavailable = 1;
        LOG("[front] preparation canvas unavailable");
    }
    // Keep Play now available on an older Java front end.
    (*e)->CallVoidMethod(e, g_canvas, g_drawColor, (jint)0xFFF4F8F6);
    char progress[128];
    snprintf(progress, sizeof progress, "Preparing shaders   %d of %d", d, n);
    text(progress, u, 5*u, u, 0xFF142F42);
    float w = (float)g_ext2.width, h = (float)g_ext2.height;
    rrect(u, 8*u, 8*u, 10*u, u, 0xFFD43648);
    text("Play now", 2*u, 9.3f*u, .8f*u, 0xFFFFFFFF);
    g_prep_btn[0] = u/w; g_prep_btn[1] = 8*u/h; g_prep_btn[3] = 10*u/h; g_prep_btn[2] = 8*u/w;
}
// Play now from the start screen: A or Start (as the controller's face buttons are set), or a tap on its button. The key's release starts it, so the game never sees it.
// Taps come from the touch controls' window (Gamepad.java, n_prep_tap), which covers the screen and takes every touch; the activity's own only where it is not shown
static int prep_now(const char *how) {
    int vk_prewarm_beside(void);
    if (atomic_load(&g_state) != ST_PREP || !(g_prep_btn[2] > 0) || !vk_prewarm_beside()) return 0;
    g_prep_btn[2] = 0; LOG("start-up list: Play now (%s) on the start screen", how); return 1;
}
static int prep_tap(float x, float y) {   // x, y: fractions of the screen
    return x >= g_prep_btn[0] && x <= g_prep_btn[2] && y >= g_prep_btn[1] && y <= g_prep_btn[3] && prep_now("a tap");
}
static jboolean JNICALL n_prep_tap(JNIEnv *e, jclass c, jfloat x, jfloat y) { (void)e; (void)c; return (jboolean)prep_tap(x, y); }
static uint64_t key_button(int32_t code);
static int32_t prep_input(struct android_app *app, AInputEvent *ev) {
    const char *how = NULL;
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        if (!(key_button(AKeyEvent_getKeyCode(ev)) & (DM_BTN_A | DM_BTN_PLUS))) return 0;
        if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_UP) how = "a button";
    } else if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION && (AInputEvent_getSource(ev) & AINPUT_SOURCE_TOUCHSCREEN)) {
        if ((AMotionEvent_getAction(ev) & AMOTION_EVENT_ACTION_MASK) == AMOTION_EVENT_ACTION_UP && app->window) {
            prep_tap(AMotionEvent_getX(ev, 0) / (float)ANativeWindow_getWidth(app->window), AMotionEvent_getY(ev, 0) / (float)ANativeWindow_getHeight(app->window));
        }
    } else return 0;
    if (how) prep_now(how);
    return 1;
}
static uint64_t mono_ns(void);
static uint64_t status_next;
static void status_draw(void) {
    if (!g_sc || !g_stgp) return;
    static uint32_t cw, ch; if ((cw != g_ext2.width || ch != g_ext2.height) && status_canvas(g_ext2.width, g_ext2.height)) { cw = g_ext2.width; ch = g_ext2.height; }
    if (!g_bmp) return;
    JNIEnv *e = g_env; int st = atomic_load(&g_state);
    // A full-resolution CPU bitmap upload can otherwise run every game-loop
    // poll before the first frame. Never rewrite staging while the GPU reads it.
    static int previous = -1;
    uint64_t now = mono_ns();
    if (st == previous && now < status_next) return;
    if (vkWaitForFences(g_dev, 1, &g_fence, 1, 0) != VK_SUCCESS) return;
    previous = st;
    status_next = now + (st == ST_PREP ? 200000000ull : 400000000ull);
    // While the game loads (the host starting, the game up before its first picture, a start-up list with nothing to compile): black, as a console shows nothing
    // between its menu and a game's first picture. It showed the app's name, "Loading the game...", the state, the frames so far and the log's last line, DroidPlay's
    // debug screen, until 2026-12-16. The compile before the game (Play now), the self test and a crash keep their words
    int pd = 0, pn = 0;
    if (st == ST_START || st == ST_GAME || (st == ST_PREP && !(vk_prewarm_progress(&pd, &pn) && pn > 0))) {
        g_prep_btn[2] = 0; (*e)->CallVoidMethod(e, g_canvas, g_drawColor, (jint)0xFF000000);
        int warn; const char *vn = vk_driver_note(&warn); float u = (float)(g_ext2.width < g_ext2.height ? g_ext2.width : g_ext2.height) / 20.f;
        if (vn && warn) text(vn, u, 2.2f * u, 0.55f * u, 0xFFFFD080);   // a player's driver skipped after a crash (README: The GPU driver) still says so
        goto shown;
    }
    static const uint32_t bg[] = {0xFF101820, 0xFF101820, 0xFF0E3B1E, 0xFF4A1010, 0xFF101820, 0xFF202020, 0xFF4A1010, 0xFF101820, 0xFF0B0B0C};
    (*e)->CallVoidMethod(e, g_canvas, g_drawColor, (jint)bg[st]);
    float u = (float)(g_ext2.width < g_ext2.height ? g_ext2.width : g_ext2.height) / 20.f, y = 2.2f * u;
    if (st == ST_PREP) {
        prep_draw(u, pd, pn);
        int warn; const char *note = vk_driver_note(&warn);
        if (note && warn) text(note, u, (float)g_ext2.height-0.4f*u, 0.45f*u, 0xFF9C3415);
        goto shown;
    }
    text("Ocarina Android", u, y, 1.4f * u, 0xFFFFFFFF); y += 1.6f * u;
    static const char *what[] = {"starting", "self test running", "self test PASSED", "self test FAILED", "game running", "host finished", "host crashed: see log.txt", "NVN picture check",
                                 "preparing"};
    char line[256];
    { snprintf(line, sizeof line, "state: %s", what[st]); text(line, u, y, 0.9f * u, 0xFFE0E0E0); y += 1.2f * u; }
    if (st == ST_PASS) { text("Switch code ran natively: x18 slots, TLS, gates, imports, threads", u, y, 0.6f * u, 0xFFB0FFB0); y += 0.9f * u; }
    if (g_demo_frames) { snprintf(line, sizeof line, "NVN \u2192 Vulkan picture path: %d frames presented", g_demo_frames); text(line, u, y, 0.6f * u, 0xFFB0FFB0); y += 0.9f * u; }
    if (st == ST_GAME) {
        snprintf(line, sizeof line, "frames presented: %llu", (unsigned long long)atomic_load(&g_frames)); text(line, u, y, 0.9f * u, 0xFFE0E0E0); y += 1.2f * u;
        text("Loading the game...", u, y, 0.55f * u, 0xFFFFD080); y += 0.8f * u;
    }
    if (st == ST_SELFTEST || st == ST_PASS) { text(getenv("DM_FORCE_SELFTEST") ? "Self test (from the launcher)" : "No game in Android/data/org.nxnative.android/files/games/" DM_GAME_ID "/", u, y, 0.55f * u, 0xFFA0A0A0); y += 0.8f * u; }
    { int warn; const char *vn = vk_driver_note(&warn); if (vn) { text(vn, u, y, 0.55f * u, warn ? 0xFFFFD080 : 0xFFA0A0A0); y += 0.8f * u; } }   // the DM_VK_DRIVER driver, or why not
    pthread_mutex_lock(&g_txt_mu); snprintf(line, sizeof line, "%.120s", g_last); pthread_mutex_unlock(&g_txt_mu);
    text(line, u, (float)g_ext2.height - u, 0.45f * u, 0xFF909090);
shown:;
    // bitmap → staging buffer (RGBA bytes; swapped to BGRA for a BGRA swapchain)
    void *px = NULL; AndroidBitmapInfo bi;
    if (AndroidBitmap_getInfo(e, g_bmp, &bi) || AndroidBitmap_lockPixels(e, g_bmp, &px) || !px) return;
    uint8_t *dst = g_stgp; const uint8_t *src = px; int swap = g_fmt == VK_FORMAT_B8G8R8A8_UNORM || g_fmt == VK_FORMAT_B8G8R8A8_SRGB;
    for (uint32_t r = 0; r < g_ext2.height && r < bi.height; r++) {
        const uint8_t *s = src + (size_t)r * bi.stride; uint8_t *d = dst + (size_t)r * g_ext2.width * 4;
        if (!swap) memcpy(d, s, (size_t)g_ext2.width * 4);
        else for (uint32_t x = 0; x < g_ext2.width; x++) { d[4 * x] = s[4 * x + 2]; d[4 * x + 1] = s[4 * x + 1]; d[4 * x + 2] = s[4 * x]; d[4 * x + 3] = s[4 * x + 3]; }
    }
    AndroidBitmap_unlockPixels(e, g_bmp);
    // The status fence was already checked before the staging write.
    uint32_t idx; VkResult r = vkAcquireNextImageKHR(g_dev, g_sc, 100000000ull, g_acq, VK_NULL_HANDLE, &idx);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
    vkResetFences(g_dev, 1, &g_fence);
    vkResetCommandBuffer(g_cb, 0);
    VkCommandBufferBeginInfo cbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vkBeginCommandBuffer(g_cb, &cbi);
    VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = g_img[idx],
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    VkBufferImageCopy cp = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {g_ext2.width, g_ext2.height, 1}};
    vkCmdCopyBufferToImage(g_cb, g_stg, g_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = 0; b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    vkEndCommandBuffer(g_cb);
    VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &g_acq, .pWaitDstStageMask = &ws, .commandBufferCount = 1, .pCommandBuffers = &g_cb,
                       .signalSemaphoreCount = 1, .pSignalSemaphores = &g_done[idx]};
    pthread_mutex_lock(&vkb()->qmu);
    VkResult submit=vkQueueSubmit(g_q, 1, &si, g_fence);
    if (submit!=VK_SUCCESS) {
        pthread_mutex_unlock(&vkb()->qmu); g_submit_broken=1;
        vk_bad("vkQueueSubmit",submit); vk_driver_lost(submit); return;
    }
    VkPresentInfoKHR pi = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &g_done[idx], .swapchainCount = 1, .pSwapchains = &g_sc, .pImageIndices = &idx};
    g_async_fence=1;
    vkQueuePresentKHR(g_q, &pi); pthread_mutex_unlock(&vkb()->qmu);
}

// ---------- The game's picture: its last presented window texture, scaled to fit the window (16:9 letterboxed), on black ----------
static uint64_t g_shown;
// The swapchain follows the window: made again when the window's size differs from it, or when presenting reports it out of date. Launched while the screen was
// locked, the app got a 1x1 window first and kept a 1x1 swapchain, which the compositor stretched over the screen (one texel of the picture: whole-screen colour flicker)
static int g_sc_stale;
// The swapchain in the presented frame's encoding. A blit from an sRGB image decodes it to linear, and one into a UNORM image stores linear values unencoded, so
// Link's Awakening's RGBA8_SRGB window shown in a UNORM swapchain was a gamma too dark (its bytes are right: the dump's present.png showed them). With the
// swapchain in sRGB as well, the blit decodes and encodes again and carries the frame's bytes. Made again when the frame's encoding changes, where the surface
// lists R8G8B8A8_SRGB (Android's surfaces do); DM_VK_SC_SRGB=0 keeps UNORM, as before
static int sc_encoding(VkFormat f) {   // 1: the swapchain is to be made again (the frame not shown)
    static int on = -1; if (on < 0) { const char *e = getenv("DM_VK_SC_SRGB"); on = !(e && *e == '0'); }
    int srgb = on && (f == VK_FORMAT_R8G8B8A8_SRGB || f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_A8B8G8R8_SRGB_PACK32);
    if (srgb == g_sc_srgb || (srgb && !g_sc_has_srgb)) return 0;
    LOG("[front] the frame is %s (format %d): swapchain made again in %s", srgb ? "sRGB" : "not sRGB", (int)f, srgb ? "R8G8B8A8_SRGB" : "R8G8B8A8_UNORM");
    g_sc_srgb = srgb; g_sc_stale = 1; return 1;
}
static void sc_follow_window(void) {
    if (!g_app || !g_app->window || !g_sc) return;
    int ww = ANativeWindow_getWidth(g_app->window), wh = ANativeWindow_getHeight(g_app->window);
    // Different window backends report the requested buffer or the surface
    // size. Neither is a resize. Always honor OUT_OF_DATE from the driver.
    if (!g_sc_stale && (ww <= 1 || wh <= 1 ||
        ((uint32_t)ww == g_window_extent.width && (uint32_t)wh == g_window_extent.height) ||
        ((uint32_t)ww == g_ext2.width && (uint32_t)wh == g_ext2.height))) return;
    LOG("window now %dx%d (swapchain %ux%u%s): swapchain made again", ww, wh, g_ext2.width, g_ext2.height, g_sc_stale ? ", out of date" : "");
    g_sc_stale = 0; vk_window_down(); vk_window_up(g_app->window); g_shown = 0;
}
// ---------- The display's vsyncs, for frames shown on them (VK_GOOGLE_display_timing) ----------
// gfx_vk.c locks the host's pacing grid to the display's vsyncs and gives each frame the time it is to be shown (vkb_frame.show_at; gfx_vk_vsync.inc says why). This side
// reads the vsyncs from the swapchain: its refresh period (vkGetRefreshCycleDurationGOOGLE) and the vsync the newest shown frame came up at (vkGetPastPresentationTimingGOOGLE),
// on the main thread before each present, for the replay thread to read (front_vsync); and it presents each frame with its time
#include "display_pace.h"
// Android's UI looper publishes just a snapshot. The Vulkan owner samples
// it between source images, never in the middle of an interpolation pair.
static _Atomic uint64_t g_display_mode;
static uint64_t g_display_seen, g_display_retry;
static unsigned g_display_checks;
static int g_display_grid;
static void JNICALL n_window_refresh(JNIEnv *e, jclass c, jint id, jlong ns) {
    (void)e; (void)c;
    uint64_t period=dp_valid((uint64_t)ns) ? (uint64_t)ns : 0;
    uint64_t mode=((uint64_t)(uint32_t)id<<32) | period;
    atomic_store_explicit(&g_display_mode,mode,memory_order_release);
}
static _Atomic uint64_t g_vs_at, g_vs_r;   // a vsync the swapchain reported, and the refresh period: as the swapchain reports it, then as fitted (vs_fit) (CLOCK_MONOTONIC ns; 0 = not known)
static _Atomic uint64_t g_vs_host;   // the refresh the host's frame pacing counts in once the fit has one (VS_FAST less), else 0: g_vs_r
uint64_t front_screen_refresh_ns(void) {   // hle_nvn.c ul_tick, present_period: the unlocked frame rate's holds count in these
    uint64_t h = atomic_load_explicit(&g_vs_host, memory_order_relaxed); return h ? h : atomic_load_explicit(&g_vs_r, memory_order_relaxed);
}
static PFN_vkGetRefreshCycleDurationGOOGLE g_vs_refresh; static PFN_vkGetPastPresentationTimingGOOGLE g_vs_past;
static VkSwapchainKHR g_vs_sc; static uint32_t g_vs_id;
static uint64_t g_vs_n[2];   // frames presented with a time, of them presented after it
static uint64_t g_vs_h[6];   // the present call against that time: 4 ms or more before it, 2-4, 0-2 before; 0-2 after, 2-4, 4 or more after (the line every 1800)
uint64_t front_vsync(uint64_t *refresh) { *refresh = atomic_load_explicit(&g_vs_r, memory_order_relaxed); return atomic_load_explicit(&g_vs_at, memory_order_relaxed); }
static uint64_t mono_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }   // the swapchain's clock
// The refresh the display keeps, fitted to the vsyncs frames came up at. The swapchain's (vkGetRefreshCycleDurationGOOGLE) is often its mode's nominal one: the Odin 3
// reported 8.333 ms in 32 of 39 starts and 8.309-8.317 ms in the others, while the vsyncs frames come up at are 8.316-8.322 ms apart (about 120.2 Hz), and drift by a few
// microseconds as it warms (8.3211 ms 5 s into a start, 8.3171 ms three minutes later). The host paces the game on its own clock in these refreshes (hle_nvn.c
// present_period: the hold times the refresh), and its pacer keeps its phase for a frame late by less than a period (nvn_pace.h), so a period longer than the display's
// sets the rate whenever the game is ahead of the replay: a hold of 4 at 33.333 ms came about 0.07 ms later against the vsyncs each frame and slid across them (Ocarina
// of Time's Ice Cavern, from about the second minute of runs whose start reported 8.333 ms: 8 to 14 % of the pictures on screen for 3 or 5 refreshes instead of 4; none
// in 100 s of one that reported 8.313 ms). The fit counts the refreshes from each vsync to the next (a whole number of the fitted refresh apart: within 0.05 ms of it on
// the Odin 3) and takes the refresh over the last VS_FIT_WIN of them, 10 s at 120 Hz, so it follows the drift; it is used once 600 refreshes are counted (5 s) and passed
// on when it moved by a fifth of VS_FAST. A gap the fit so far cannot count safely (more than 120 refreshes before it is used, a stall at a load) counts afresh from there.
// Vsyncs more than a quarter refresh off the grid, 4 in the time 12 on it would make up (the display changed its mode: at 90 Hz about half fall within it), ask the
// swapchain again and start over. A refresh under 8 ms (a variable-rate panel's timeline, gfx_vk_vsync.inc VS_MIN_R) or a fit more than 1 % from the reported refresh is
// left as reported. DM_VK_REFRESH_FIT=0: as reported, as before
// The host's pacing counts in the fitted refresh less VS_FAST: a period a shade shorter than the display's has the game ready early, so the replay's wait for its
// vsync (gfx_vk_vsync.inc) holds it back and the display sets the rate, as in the start that reported 8.313 ms; a little longer (8.317 against 8.316 ms) would set
// it on the host's clock again and slide a refresh every 70 s. It also covers the window's lag behind the drift (about 0.4 us). The game then steps 0.012 % short of
// what is shown, which the unlocked frame rate's catch-up (hle_nvn.c ul_step) pays a refresh at a time, about one every 70 s at a hold of 4
#define VS_FAST 1000ull
#define VS_FIT_K 600   // refreshes counted before the fit is used
#define VS_FIT_WIN 1200   // refreshes the fit is taken over
#define VS_FIT_CP 16   // the window's starting points kept, one every 120 refreshes or more
static struct { uint64_t rep, last, k, pub, said, cpa[VS_FIT_CP], cpk[VS_FIT_CP]; double r, dev; int off, resets, far, ncp, moves; } g_vf;   // the reported refresh; the newest
    // vsync; the refreshes counted to it; the refresh passed on (0 = none); when that was last logged; starting points (vsync, count); the grid's refresh (the reported one,
    // then fitted); the largest distance of a vsync from it since then; vsyncs off it (4 each, 1 less each on it); starts over; logged as too far; points kept; moves not logged
static int g_vs_again;   // the fit asks the swapchain again (vs_read)
static int vs_fit_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DM_VK_REFRESH_FIT"); v = !(e && *e == '0'); if (!v) LOG("[front] DM_VK_REFRESH_FIT=0: frames are paced in the refresh the swapchain reports, as before"); }
    return v;
}
static void vs_fit_start(uint64_t rep) { memset(&g_vf, 0, sizeof g_vf); g_vf.rep = rep; g_vf.r = (double)rep; atomic_store(&g_vs_host, 0); }
static void vs_fit_from(uint64_t a) { g_vf.last = a; g_vf.k = 0; g_vf.ncp = 1; g_vf.cpa[0] = a; g_vf.cpk[0] = 0; }   // count afresh from vsync a (the refresh found so far kept)
static int vs_fit(uint64_t a) {   // a vsync a frame came up at (the main thread, in order); 1: ask the swapchain again
    if (!g_display_grid || !vs_fit_on() || g_vf.rep < DP_GRID_MIN_NS || a <= g_vf.last) return 0;
    if (!g_vf.last) { vs_fit_from(a); return 0; }
    double d = (double)(a - g_vf.last), n = floor(d / g_vf.r + 0.5), res = d - n * g_vf.r;
    if ((!g_vf.pub && n > 120) || n > 20000) { vs_fit_from(a); return 0; }
    if (fabs(res) > g_vf.r / 4) {   // not used; counted 4, and 1 off for each on the grid
        if ((g_vf.off += 4) < 16) return 0;
        if (++g_vf.resets <= 3) LOG("[front] vsyncs off the refresh %.4f ms (the display changed its mode?): the swapchain is asked again and the fit starts over", g_vf.r / 1e6);
        return 1;
    }
    if (g_vf.off) g_vf.off--;
    if (n < 1) return 0;
    if (fabs(res) > g_vf.dev) g_vf.dev = fabs(res);
    g_vf.last = a; g_vf.k += (uint64_t)n;
    if (g_vf.k - g_vf.cpk[g_vf.ncp - 1] >= 120) {   // a starting point
        if (g_vf.ncp == VS_FIT_CP) { memmove(g_vf.cpa, g_vf.cpa + 1, sizeof g_vf.cpa - sizeof g_vf.cpa[0]); memmove(g_vf.cpk, g_vf.cpk + 1, sizeof g_vf.cpk - sizeof g_vf.cpk[0]); g_vf.ncp--; }
        g_vf.cpa[g_vf.ncp] = a; g_vf.cpk[g_vf.ncp++] = g_vf.k;
    }
    int i = 0; while (i < g_vf.ncp - 1 && g_vf.k - g_vf.cpk[i] > VS_FIT_WIN) i++;   // the oldest point within the window (else the newest)
    uint64_t span = g_vf.k - g_vf.cpk[i];
    if (span < 16) return 0;   // the reported refresh counts the first ones (16 refreshes within a quarter of one while it is less than 1 % off); then the fit
    double r = (double)(a - g_vf.cpa[i]) / (double)span; g_vf.r = r;
    if (span < VS_FIT_K) return 0;
    if (fabs(r - (double)g_vf.rep) > g_vf.rep / 100.0) {
        if (!g_vf.far) LOG("[front] the vsyncs frames came up at are %.4f ms apart, more than 1 %% from the %.3f ms the swapchain reports: frames are paced in the reported refresh", r / 1e6, g_vf.rep / 1e6);
        g_vf.far = 1; return 0;
    }
    uint64_t p = (uint64_t)llround(r);
    if (g_vf.pub && (p > g_vf.pub ? p - g_vf.pub : g_vf.pub - p) < VS_FAST / 5) return 0;
    if (!g_vf.pub || a - g_vf.said >= 60000000000ull) {   // the first, then at most a line a minute
        LOG("[front] the display refreshes every %.4f ms, fitted to the vsyncs frames came up at over the last %llu refreshes (the swapchain reports %.3f ms; %d moves since the last line, the vsyncs at most %.3f ms off the grid): frames are shown on that grid and the game paced in %.4f ms (DM_VK_REFRESH_FIT=0: as reported)",
            r / 1e6, (unsigned long long)span, g_vf.rep / 1e6, g_vf.moves, g_vf.dev / 1e6, (p - VS_FAST) / 1e6);
        g_vf.said = a; g_vf.moves = 0; g_vf.dev = 0;
    } else g_vf.moves++;
    g_vf.pub = p;
    atomic_store(&g_vs_r, p); atomic_store(&g_vs_host, p - VS_FAST);
    return 0;
}
static void vs_lq_add(const VkPastPresentationTimingGOOGLE *t, uint64_t R);
// The existing display timing query reports scanouts (including FG).
// Ignore stale notifications left over from a previous foreground session.
static struct display_samples {
    uint64_t since, last, total, longest;
    unsigned gaps, slow;
} scan;
static fg_tracker reports;
// The generalised pace borrow (pace_borrow.h): the window thread owns
// the tracker and publishes a short lease; the replay thread only
// reads the atomics in front_pace_wake. DM_VK_PACE_BORROW=0 turns it
// off, DM_VK_PACE_BORROW_MS lowers the 3 ms cap (android_main).
static pb_tracker pb;
static _Atomic int g_pace_borrow_on;
static _Atomic uint64_t g_pace_borrow_cap_ns = 3000000;
static _Atomic uint64_t pb_early_until, pb_early_source[8], pb_backoff_until;
static _Atomic int pb_blocked;
static int g_pb_lease_span;   // DM_VK_PACE_BORROW_LEASE=4/3: two lates in four/three (pace_borrow.h); 0: one late earns a trial since 1.9.11
static int g_pb_legacy_backoff;   // DM_VK_PACE_BORROW_BACKOFF=1: expiry backs off and guarded stops the trial, as before 1.9.12
static int pb_allowed(void);
static void pb_publish(uint64_t now);
static void pb_reset(void) {
    pb = (pb_tracker){0};
    atomic_store(&pb_early_until, 0);
    atomic_store(&pb_backoff_until, 0);
    atomic_store(&pb_blocked, 0);
}
static uint64_t fg_epoch;
static int g_fg_guard, g_fg_relock, g_fg_spacing, g_fg_margin, g_fg_slack, g_fg_phase;
static int g_fg_odd_grid, g_fg_rebase, g_fg_quality;   // DM_VK_FG_ODD_GRID / DM_VK_FG_REBASE, off unless asked (fg_present.h)
// Scanouts the compositor reported, and how many of their gaps were
// even against the cap's promise (fg_count_even), cumulative for the
// overlay's OUT rate and EVEN share; the even counters restart when
// generation is toggled, the cap changes or the display changes, and
// their window is capped (fg_even_window), so the share is the
// current mode's recent gaps. Written on the window thread, read by
// the overlay.
static _Atomic int64_t g_scanouts;
static _Atomic unsigned g_even_ok, g_even_n;
// The overlay's FG status row (1.9.20): cumulative generated frames submitted and generated
// frames the compositor reported seen/late, and the generation state (0 off, 1 generating,
// 2 adaptive hold, 3 quality hold), so the HUD can say whether generation is actually running,
// how many frames it adds a second, and how many of them land late -- the 1.9.19 log's generated
// frames were seen 99.8% of the time but 58% of them late, which the old summary never showed.
static _Atomic int64_t g_fg_gen_total, g_fg_mid_seen, g_fg_mid_late;
static _Atomic int g_fg_hud_state;
static _Atomic unsigned g_fg_request, g_fg_active;   // JNI owns the selection; the window thread owns all GPU resources
int dm_fps_fixed(void);
static int g_fg_trial, g_fg_match, g_fg_credit, g_fg_headroom;
static void fg_display_change(uint64_t now);
static void vs_prepare(uint64_t now) {
    vkb_ctx *c = vkb(); if (!c) return;
    uint64_t mode=atomic_load_explicit(&g_display_mode,memory_order_acquire);
    uint64_t app=(uint32_t)mode, old_app=(uint32_t)g_display_seen;
    int moved=(mode>>32)!=(g_display_seen>>32);
    int changed=moved || !dp_same(app,old_app);
    int again=g_vs_sc==g_sc;
    int retry=g_display_retry && now>=g_display_retry;
    if (again && !changed && !g_vs_again && !retry) return;
    if (c->has_display_timing && !g_vs_past) {
        g_vs_refresh = (PFN_vkGetRefreshCycleDurationGOOGLE)vkGetDeviceProcAddr(g_dev, "vkGetRefreshCycleDurationGOOGLE");
        g_vs_past = (PFN_vkGetPastPresentationTimingGOOGLE)vkGetDeviceProcAddr(g_dev, "vkGetPastPresentationTimingGOOGLE");
        if (!g_vs_refresh || !g_vs_past) { c->has_display_timing=0; LOG("[front] no Vulkan display timing functions, using window period"); }
    }
    VkRefreshCycleDurationGOOGLE rc={0};
    uint64_t vk=c->has_display_timing && g_vs_refresh(g_dev,g_sc,&rc)==VK_SUCCESS ? rc.refreshDuration : 0;
    dp_choice pick=dp_pick(app,vk);
    if (changed || !again) g_display_checks=0;
    uint64_t wait=c->has_display_timing ? dp_retry_ns(app,vk,g_display_checks) : 0;
    if (wait) ++g_display_checks;
    g_display_retry=wait ? now+wait : 0;
    g_display_seen=mode;
    uint64_t old=atomic_load(&g_vs_r);
    if (again && (moved || !dp_same(old,pick.period) || g_display_grid!=pick.grid)) {
        fg_display_change(now);
    }
    g_vs_sc=g_sc; g_vs_again=0;
    atomic_store(&g_vs_at,0);
    g_display_grid=pick.grid;
    int resets=g_vf.resets;
    vs_fit_start(pick.period);
    if (again && !changed) g_vf.resets=resets;
    atomic_store(&g_vs_r,pick.period);
    if (!again || changed || resets<=3)
        LOG("[perf] display_mode id=%u app_hz=%.2f vk_hz=%.2f pace_hz=%.2f grid=%d recheck=%u",
            (unsigned)(mode>>32), app ? 1e9/app : 0.0, vk ? 1e9/vk : 0.0,
            pick.period ? 1e9/pick.period : 0.0, pick.grid, g_display_checks);
}
static void vs_read(void) {   // the main thread, before a present
    vkb_ctx *c = vkb(); if (!c || !c->has_display_timing || !g_vs_past) return;
    VkPastPresentationTimingGOOGLE past[16]; uint32_t n = 16;
    VkResult r = g_vs_past(g_dev, g_sc, &n, past);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !n) return;
    if (r == VK_INCOMPLETE) ++reports.count.partial;
    uint64_t newest = atomic_load_explicit(&g_vs_at, memory_order_relaxed);
    uint64_t period = atomic_load_explicit(&g_vs_r, memory_order_relaxed);
    int again = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t at=past[i].actualPresentTime;
        if (fg_before_epoch(&reports,at,fg_epoch)) continue;
        {   // the pace borrow learns from originals only, before the
            // report consumes the record (pace_borrow.h)
            const fg_present_record *rec=&reports.slot[past[i].presentID%FG_RECORDS];
            if (rec->used && rec->id==past[i].presentID && rec->kind!=FG_MID && at) {
                pb.lease_span=g_pb_lease_span;
                pb.legacy_backoff=g_pb_legacy_backoff;
                pb_observe(&pb, rec->original ? rec->original : rec->target, at, period,
                           rec->borrowed ? PB_BORROWED : rec->preroll ? PB_OTHER : PB_PLAIN,
                           pb_allowed());
            }
        }
        { unsigned seen0=reports.count.seen[FG_MID], late0=reports.count.late[FG_MID];
          fg_track_report(&reports, past[i].presentID, at, period);
          atomic_fetch_add(&g_fg_mid_seen, reports.count.seen[FG_MID]-seen0);
          atomic_fetch_add(&g_fg_mid_late, reports.count.late[FG_MID]-late0); }
        if (at<=scan.since || at<=scan.last) continue;
        if (at > newest) newest = at;
        again |= vs_fit(at);
        ++reports.count.scanout;
        atomic_fetch_add(&g_scanouts,1);
        if (scan.last) {
            uint64_t gap=at-scan.last;
            fg_count_gap(&reports.count,gap,period);
            unsigned before_n=reports.count.even_n, before_ok=reports.count.even;
            int cap=dm_fps_fixed(), gen=(atomic_load(&g_fg_active)&1u)!=0;
            // The promise the gaps are scored against: a cap or
            // generation change restarts the overlay's share, as a
            // display change does, instead of mixing two promises.
            static int even_cap=-1, even_gen=-1;
            if (cap!=even_cap || gen!=even_gen) {
                even_cap=cap; even_gen=gen;
                atomic_store(&g_even_ok,0); atomic_store(&g_even_n,0);
            }
            fg_count_even(&reports.count,gap,period,cap,gen);
            unsigned ok=atomic_load(&g_even_ok)+(reports.count.even-before_ok);
            unsigned n=atomic_load(&g_even_n)+(reports.count.even_n-before_n);
            fg_even_window(&ok,&n);   // recent gaps, not the whole session (fg_present.h)
            atomic_store(&g_even_ok,ok); atomic_store(&g_even_n,n);
            scan.total+=gap;
            if (gap>scan.longest) scan.longest=gap;
            scan.slow+=gap>50000000ull; scan.gaps++;
        }
        scan.last=at;
    }
    if (newest && g_display_grid) atomic_store_explicit(&g_vs_at, newest, memory_order_relaxed);
    pb_publish(mono_ns());   // a fresh lease/backoff state for the replay's next sleep
    if (again) g_vs_again = 1;   // asked again before the next present
    // DM_VK_PRESENT_STATS=1: how long each picture was on screen, in refreshes, from the times the swapchain reports, and how many came up more than a refresh after
    // the time asked for; a line every 600 pictures
    static int stats = -1; if (stats < 0) { const char *e = getenv("DM_VK_PRESENT_STATS"); stats = e && *e == '1'; }
    uint64_t R = atomic_load_explicit(&g_vs_r, memory_order_relaxed);
    for (uint32_t i = 0; i < n; i++) if (past[i].actualPresentTime>fg_epoch) vs_lq_add(&past[i], R);   // the display's latch (vs_lq_look)
    if (stats && R) {
        static uint64_t last, hist[8], late, cnt, timed;
        for (uint32_t i = 0; i < n; i++) { uint64_t a = past[i].actualPresentTime; if (!a) continue;
            if (last && a > last) { uint64_t k = (a - last + R / 2) / R; hist[k < 7 ? k : 7]++; cnt++; }
            if (past[i].desiredPresentTime) { timed++; late += a > past[i].desiredPresentTime + R; }
            last = a;
            if (cnt && !(cnt % 600)) { LOG("[front] pictures on screen: %llu; for 1 refresh %llu, 2 %llu, 3 %llu, 4 %llu, 5 %llu, 6 %llu, more %llu; of %llu given a time, %llu came up over a refresh after it (since the last line; refresh %.4f ms)",
                    (unsigned long long)cnt, (unsigned long long)hist[1], (unsigned long long)hist[2], (unsigned long long)hist[3], (unsigned long long)hist[4], (unsigned long long)hist[5], (unsigned long long)hist[6],
                    (unsigned long long)(hist[7] + hist[0]), (unsigned long long)timed, (unsigned long long)late, R / 1e6); memset(hist, 0, sizeof hist); late = timed = 0; cnt = 0; } }
    }
}
// The display's latch. The replay aims each frame at a vsync and asks for half a refresh before it (gfx_vk_vsync.inc vs_show_time), but the compositor takes a buffer for
// a vsync only when it was queued some time before it: on the Odin 3 at 120 Hz, more than a refresh. In Ocarina of Time's intro movie (60 pictures a second, 7 in 10
// frames queued 4 ms or more before the time asked for) 73-87 % of the pictures still came up a vsync after the one aimed at, and the rest on it: each one on it among
// late ones stayed 1 refresh and the next 3 (2026-12-11). The swapchain reports each present's time asked for and when it came up (vkGetPastPresentationTimingGOOGLE, by
// present ID), and this side notes when it was queued. Over the last VS_LQ_N frames given a time:
//   - when half of them or more came up after the vsync aimed at, the aim is wrong for most frames: they are aimed a refresh later from then on (VS_LEAD_MAX at most).
//     The latency is then the one most frames already had, and the few that made the earlier vsync no longer stay a refresh short and leave the next one long;
//   - where frames fell on both sides, the deadline is learned: the margin before the vsync aimed at that best splits those that made it from those that did not (the
//     larger of equals); a refresh less is aimed at again once VS_LQ_DOWN looks in a row find that no more than VS_LQ_BACK of the window's frames would miss it with
//     that deadline. A game whose frames mostly make their vsync is aimed as before: Castle Town after the movie went back to it. Kept at the movie's lead (a first
//     version moved back only when 97 % would make it), play there showed pictures held 3 refreshes 0-5 in each 600 instead of 11-28, but each frame a refresh (8.3 ms)
//     later than it could be: DM_VK_PRESENT_LEAD=1 keeps that.
// Off by default (2026-12-12): most of the movie's late pictures came from the present period on the host's 60 Hz clock (hle_nvn.c present_period), and with that
// fitted to the screen the movie made its vsyncs with the latch never moving. In play the frames that come up late are mostly late from the GPU, not from the
// latch, and a play session in Castle Town (unlocked frame rate, GPU-bound) had the learning aim frames 1 and then 2 refreshes later (8-17 ms of latency)
// for frames that a later aim does not make sooner.
// DM_VK_PRESENT_LEAD unset or 0: as the replay asks, as before; =learn: learned as above; =<n>: always n refreshes later
#define VS_LQ_N 240
#define VS_LQ_EVERY 120
#define VS_LQ_BACK 0.25
#define VS_LQ_DOWN 3
#define VS_LEAD_MAX 2
static struct { uint32_t id; uint8_t lead, used; uint64_t p, d, r; } g_vq[64];   // presents given a time: their ID, the lead, a slot in use; when queued, the time asked (the lead in it), the refresh
static struct { int64_t qa[VS_LQ_N], q0[VS_LQ_N]; uint8_t late[VS_LQ_N]; unsigned n, i, fresh, down; int64_t dl_mixed; uint64_t r; } g_lq;   // the window: each frame's margin before
    // the vsync aimed at (qa) and before the replay's (q0: qa less its lead), whether it came up after it; samples since the last look; looks in a row for one less; the deadline
static _Atomic int g_vs_lead;   // refreshes past the replay's vsync each frame is aimed at
static int vs_lead_fixed(void) {   // -1: learned; else the fixed lead (DM_VK_PRESENT_LEAD)
    static int v = -2; if (v == -2) { const char *e = getenv("DM_VK_PRESENT_LEAD"); v = 0;
        if (e && !strcmp(e, "learn")) { v = -1; LOG("[front] DM_VK_PRESENT_LEAD=learn: frames aimed later when most come up after the vsync aimed at (the display's latch learned)"); }
        else if (e && *e) { v = atoi(e); if (v < 0) v = 0; if (v > 4) v = 4; atomic_store(&g_vs_lead, v);
            LOG("[front] DM_VK_PRESENT_LEAD=%d: %s", v, v ? "frames always aimed that many refreshes past the vsync the replay asks for" : "frames aimed at the vsync the replay asks for, as before"); } }
    return v;
}
static int lq_cmp(const void *a, const void *b) { int64_t x = *(const int64_t *)a, y = *(const int64_t *)b; return x < y ? -1 : x > y; }
static void vs_lq_look(uint64_t R) {   // every VS_LQ_EVERY samples
    unsigned n = g_lq.n, nl = 0; for (unsigned i = 0; i < n; i++) nl += g_lq.late[i];
    g_lq.fresh = 0;
    if (nl >= 8 && n - nl >= 8) {   // the deadline: the made frame's margin t with the fewest errors (late ones at or over t, made ones under it), the larger of equals
        int64_t best = 0; unsigned be = ~0u;
        for (unsigned c = 0; c < n; c++) { if (g_lq.late[c]) continue; int64_t t = g_lq.qa[c]; unsigned e = 0;
            for (unsigned i = 0; i < n; i++) e += g_lq.late[i] ? g_lq.qa[i] >= t : g_lq.qa[i] < t;
            if (e < be || (e == be && t > best)) { be = e; best = t; } }
        g_lq.dl_mixed = g_lq.dl_mixed ? (3 * g_lq.dl_mixed + best) / 4 : best;
    }
    int cur = atomic_load(&g_vs_lead), want = cur;
    if (2 * nl >= n && cur < VS_LEAD_MAX) want = cur + 1, g_lq.down = 0;
    else if (cur > 0 && g_lq.dl_mixed) {
        unsigned miss = 0; for (unsigned i = 0; i < n; i++) miss += g_lq.q0[i] + (int64_t)(cur - 1) * (int64_t)R < g_lq.dl_mixed;
        if (miss > VS_LQ_BACK * n) g_lq.down = 0; else if (++g_lq.down >= VS_LQ_DOWN) { want = cur - 1; g_lq.down = 0; }
    }
    if (want == cur) return;
    int64_t q[VS_LQ_N]; memcpy(q, g_lq.q0, n * sizeof *q); qsort(q, n, sizeof *q, lq_cmp);
    LOG("[front] frames are now aimed %d refresh%s past the vsync the replay asks for, was %d: of the last %u frames given a time %u came up after the vsync aimed at; their margins "
        "before the replay's vsync p10 %.1f, p50 %.1f ms; the display takes a frame for a vsync when it was queued %.1f ms or more before it (learned where frames fell on both sides; DM_VK_PRESENT_LEAD=0: as the replay asks)",
        want, want == 1 ? "" : "es", cur, n, nl, q[n / 10] / 1e6, q[n / 2] / 1e6, g_lq.dl_mixed / 1e6);
    atomic_store(&g_vs_lead, want);
}
static void vs_lq_add(const VkPastPresentationTimingGOOGLE *t, uint64_t R) {   // vs_read: one frame the swapchain reported
    if (vs_lead_fixed() >= 0 || !t->desiredPresentTime || !t->actualPresentTime || !R) return;
    unsigned k = t->presentID % 64; if (!g_vq[k].used || g_vq[k].id != t->presentID || g_vq[k].d != t->desiredPresentTime) return;
    g_vq[k].used = 0;
    if ((g_vq[k].r > R ? g_vq[k].r - R : R - g_vq[k].r) > R / 100) return;   // asked in another refresh
    if (g_lq.r && (g_lq.r > R ? g_lq.r - R : R - g_lq.r) > R / 100) { memset(&g_lq, 0, sizeof g_lq); atomic_store(&g_vs_lead, 0); }   // the display changed its refresh: learned afresh
    g_lq.r = R;
    uint64_t aim = t->desiredPresentTime + R / 2;   // the vsync aimed at (the lead in it)
    int64_t qa = (int64_t)(aim - g_vq[k].p);
    g_lq.qa[g_lq.i] = qa; g_lq.q0[g_lq.i] = qa - (int64_t)g_vq[k].lead * (int64_t)R; g_lq.late[g_lq.i] = t->actualPresentTime > aim + R / 2;
    g_lq.i = (g_lq.i + 1) % VS_LQ_N; if (g_lq.n < VS_LQ_N) g_lq.n++;
    if (++g_lq.fresh >= VS_LQ_EVERY && g_lq.n >= VS_LQ_EVERY) vs_lq_look(R);
}
static uint64_t vs_show_at(uint64_t at, uint32_t id) {   // the main thread: the present time a frame is given (its show_at; 0 = as soon as it can), counted
    if (!at || !g_display_grid || !vkb()->has_display_timing) return 0;
    uint64_t R = atomic_load_explicit(&g_vs_r, memory_order_relaxed); int lead = (vs_lead_fixed(), atomic_load(&g_vs_lead));
    if (R) at += (uint64_t)lead * R;
    uint64_t now = mono_ns(); int64_t d = (int64_t)(now - at);   // > 0: after it
    g_vq[id % 64] = (__typeof__(g_vq[0])){id, (uint8_t)lead, 1, now, at, R};
    g_vs_n[0]++; g_vs_n[1] += now > at;
    g_vs_h[d <= -4000000 ? 0 : d <= -2000000 ? 1 : d <= 0 ? 2 : d <= 2000000 ? 3 : d <= 4000000 ? 4 : 5]++;
    if (!(g_vs_n[0] % 1800)) { LOG("[front] frames given a time to be shown %llu, presented after it %llu (cumulative); the last 1800 presented 4+ ms before it %llu, 2-4 %llu, 0-2 %llu, after it 0-2 ms %llu, 2-4 %llu, 4+ %llu",
        (unsigned long long)g_vs_n[0], (unsigned long long)g_vs_n[1], (unsigned long long)g_vs_h[0], (unsigned long long)g_vs_h[1], (unsigned long long)g_vs_h[2],
        (unsigned long long)g_vs_h[3], (unsigned long long)g_vs_h[4], (unsigned long long)g_vs_h[5]); memset(g_vs_h, 0, sizeof g_vs_h); }
    return at;
}

// ---------- The performance overlay (Hud.java): its block drawn over each presented image ----------
// Hud.java draws the overlay's table into a bitmap (premultiplied RGBA, transparent where nothing is drawn, its background as transparent as DM_HUD_TRANSPARENCY asks)
// and hands it here (nativeHudSet). Each present draws it into the swapchain image's top-left corner over the picture the blit put there, in the present's own command
// buffer: a render pass that keeps the picture (LOAD, its render area the block alone) and one triangle over the block whose fragment shader reads the block's pixels
// from a storage buffer and blends them in premultiplied (shaders/hud.vert, hud.frag). Until 2026-12-16 the block was copied in (vkCmdCopyBufferToImage) over black,
// so its background could not let the game show through and its rounded corners were black squares; the copy stays for a device whose blend could not be made.
// As peanuts-native draws its overlay: an Android view over the game made the app's window draw a new buffer at every change and the compositor take a second changing
// layer, which cost a GPU-bound game frames (peanuts-native issue #34). The shown frames' intervals are kept for its frame-time graph and 1% low (nativeFrameTimes)
#define HUD_FT 512
static pthread_mutex_t g_hud_mu = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *g_hud_px; static int g_hud_w, g_hud_h; static size_t g_hud_cap; static uint64_t g_hud_gen, g_hud_up;   // the block as set: RGBA, premultiplied, as Hud.java drew it
static VkBuffer g_hud_buf; static VkDeviceMemory g_hud_mem; static void *g_hud_map; static VkDeviceSize g_hud_bcap;
static _Atomic float g_ft[HUD_FT]; static _Atomic uint32_t g_ft_n; static uint64_t g_ft_last;   // the shown frames' intervals (ms), the newest at g_ft_n - 1 (frame_draw, the main thread)
static int hud_bgra(void) { return g_fmt == VK_FORMAT_B8G8R8A8_UNORM || g_fmt == VK_FORMAT_B8G8R8A8_SRGB; }
static int hud_srgb(void) { return g_fmt == VK_FORMAT_R8G8B8A8_SRGB || g_fmt == VK_FORMAT_B8G8R8A8_SRGB; }
static jlong JNICALL n_hud_widths(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return (jlong)atomic_load(&g_hud_widths);
}
static jboolean JNICALL n_hud_set(JNIEnv *e, jclass c, jobject buf, jint w, jint h, jint stride) {
    (void)c; const uint8_t *px = buf ? (*e)->GetDirectBufferAddress(e, buf) : NULL;
    if (!px || w <= 0 || h <= 0 || stride < w * 4 || w > 4096 || h > 4096) w = h = 0;
    pthread_mutex_lock(&g_hud_mu);
    size_t need = (size_t)w * (size_t)h * 4;
    if (need > g_hud_cap) { uint8_t *q = realloc(g_hud_px, need); if (q) { g_hud_px = q; g_hud_cap = need; } else w = h = 0; }
    for (int y = 0; y < h; y++) memcpy(g_hud_px + (size_t)y * (size_t)w * 4, px + (size_t)y * (size_t)stride, (size_t)w * 4);
    g_hud_w = w; g_hud_h = h; g_hud_gen++;
    pthread_mutex_unlock(&g_hud_mu);
    return JNI_TRUE;
}
// The blend: a render pass and pipeline for the swapchain's format (made at the first block, again when the format changes: sc_encoding), its set (the block's buffer,
// written again when the buffer is made anew), and a view and framebuffer per swapchain image (hud_window_down lets them go with the swapchain)
static const uint32_t k_hud_vs[] =
#include "shaders/hud.vert.inc"
;
static const uint32_t k_hud_fs[] =
#include "shaders/hud.frag.inc"
;
static VkDevice g_hud_dev; static VkRenderPass g_hud_rp; static VkFormat g_hud_rp_fmt; static VkPipeline g_hud_pipe; static VkPipelineLayout g_hud_pl;
static VkDescriptorSetLayout g_hud_dsl; static VkDescriptorPool g_hud_dp; static VkDescriptorSet g_hud_ds; static VkBuffer g_hud_ds_buf;
static VkImageView g_hud_view[8]; static VkFramebuffer g_hud_fb[8];
static int g_hud_blend_bad;   // the blend could not be made: the block is copied in as before (solid, its corners black)
static void hud_window_down(void) {   // vk_window_down: the swapchain's images go, and their views and framebuffers with them
    for (int i = 0; i < 8; i++) {
        if (g_hud_fb[i]) vkDestroyFramebuffer(g_dev, g_hud_fb[i], NULL);
        if (g_hud_view[i]) vkDestroyImageView(g_dev, g_hud_view[i], NULL);
        g_hud_fb[i] = VK_NULL_HANDLE; g_hud_view[i] = VK_NULL_HANDLE;
    }
}
#include "gfx_vk_compose.inc"
static int hud_blend_ready(void) {   // -> 1: the render pass and pipeline for the swapchain's format are made
    if (g_hud_blend_bad) return 0;
    if (g_hud_dev != g_dev) {   // a device made anew (vkb_fallback): the old one's objects went with it
        g_hud_rp = VK_NULL_HANDLE; g_hud_pipe = VK_NULL_HANDLE; g_hud_pl = VK_NULL_HANDLE; g_hud_dsl = VK_NULL_HANDLE; g_hud_dp = VK_NULL_HANDLE; g_hud_ds = VK_NULL_HANDLE; g_hud_ds_buf = VK_NULL_HANDLE;
        memset(g_hud_view, 0, sizeof g_hud_view); memset(g_hud_fb, 0, sizeof g_hud_fb); g_hud_dev = g_dev;
    }
    if (g_hud_pipe && g_hud_rp_fmt == g_fmt) return 1;
    compose_down();
    hud_window_down();   // framebuffers of the render pass that goes
    if (g_hud_pipe) { vkDestroyPipeline(g_dev, g_hud_pipe, NULL); g_hud_pipe = VK_NULL_HANDLE; }
    if (g_hud_rp) { vkDestroyRenderPass(g_dev, g_hud_rp, NULL); g_hud_rp = VK_NULL_HANDLE; }
    VkResult r = VK_SUCCESS;
    if (!g_hud_ds) {
        VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
        VkDescriptorSetLayoutCreateInfo dl = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
        VkPushConstantRange pr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
        VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
        VkDescriptorPoolCreateInfo dp = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps};
        if (!g_hud_dsl) r = vkCreateDescriptorSetLayout(g_dev, &dl, NULL, &g_hud_dsl);
        VkPipelineLayoutCreateInfo pl = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_hud_dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
        if (r == VK_SUCCESS && !g_hud_pl) r = vkCreatePipelineLayout(g_dev, &pl, NULL, &g_hud_pl);
        if (r == VK_SUCCESS && !g_hud_dp) r = vkCreateDescriptorPool(g_dev, &dp, NULL, &g_hud_dp);
        VkDescriptorSetAllocateInfo da = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_hud_dp, .descriptorSetCount = 1, .pSetLayouts = &g_hud_dsl};
        if (r == VK_SUCCESS) r = vkAllocateDescriptorSets(g_dev, &da, &g_hud_ds);
    }
    // The attachment and subpass also describe the optional clear pass.
    {   // LOAD keeps the picture; left ready to present
        VkAttachmentDescription at = {.format = g_fmt, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR};
        VkAttachmentReference ar = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ar};
        VkSubpassDependency dep = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0, 0};
        VkRenderPassCreateInfo rp = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &at, .subpassCount = 1, .pSubpasses = &sp,
                                     .dependencyCount = 1, .pDependencies = &dep};
        if (r == VK_SUCCESS) r = vkCreateRenderPass(g_dev, &rp, NULL, &g_hud_rp);
        if (r == VK_SUCCESS) {
        VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
        VkShaderModuleCreateInfo mv = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof k_hud_vs, .pCode = k_hud_vs},
                                 mf = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof k_hud_fs, .pCode = k_hud_fs};
        if ((r = vkCreateShaderModule(g_dev, &mv, NULL, &vs)) == VK_SUCCESS && (r = vkCreateShaderModule(g_dev, &mf, NULL, &fs)) == VK_SUCCESS) {
            VkPipelineShaderStageCreateInfo st[2] = {{.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
                                                     {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
            VkPipelineVertexInputStateCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
            VkPipelineInputAssemblyStateCreateInfo ia = {.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
            VkPipelineViewportStateCreateInfo vp = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
            VkPipelineRasterizationStateCreateInfo rs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL,
                                                         .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1};
            VkPipelineMultisampleStateCreateInfo ms = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
            // premultiplied over; the image's alpha is left as the blit wrote it (the compositor may read it: VK_COMPOSITE_ALPHA_INHERIT)
            VkPipelineColorBlendAttachmentState ba = {.blendEnable = 1, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                .colorBlendOp = VK_BLEND_OP_ADD, .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .alphaBlendOp = VK_BLEND_OP_ADD,
                .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT};
            VkPipelineColorBlendStateCreateInfo cb = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
            VkDynamicState dy[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo ds = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dy};
            VkGraphicsPipelineCreateInfo gp = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
                .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .pDynamicState = &ds,
                .layout = g_hud_pl, .renderPass = g_hud_rp, .subpass = 0};
            r = vkCreateGraphicsPipelines(g_dev, VK_NULL_HANDLE, 1, &gp, NULL, &g_hud_pipe);
            if (r == VK_SUCCESS && g_fmt == VK_FORMAT_R8G8B8A8_UNORM) compose_create(rp,gp);
        }
        if (vs) vkDestroyShaderModule(g_dev, vs, NULL);
        if (fs) vkDestroyShaderModule(g_dev, fs, NULL);
        }
    }
    if (r != VK_SUCCESS || !g_hud_pipe) {
        g_hud_blend_bad = 1; g_hud_up = 0;   // uploaded again in the copy's form
        LOG("[RED] [front] performance overlay: its blend over the picture could not be made (%d): the block is copied in, its background solid", r); return 0;
    }
    g_hud_rp_fmt = g_fmt; LOG("[front] performance overlay: blended over the picture (swapchain format %d%s)", g_fmt, hud_srgb() ? ", sRGB" : "");
    return 1;
}
static jint JNICALL n_frame_times(JNIEnv *e, jclass c, jfloatArray out) {   // the newest shown frames' intervals in ms, oldest first: how many were written
    (void)c; jsize len = (*e)->GetArrayLength(e, out); uint32_t n = atomic_load(&g_ft_n), have = n < HUD_FT ? n : HUD_FT; if ((uint32_t)len < have) have = (uint32_t)len;
    float tmp[HUD_FT]; for (uint32_t i = 0; i < have; i++) tmp[i] = g_ft[(n - have + i) % HUD_FT];
    (*e)->SetFloatArrayRegion(e, out, 0, (jsize)have, tmp); return (jint)have;
}
static jfloat JNICALL n_gpu_ms(JNIEnv *e, jclass c) { (void)e; (void)c; double vk_hud_gpu_ms(void); return (jfloat)vk_hud_gpu_ms(); }
// The NPU's work for the overlay (Hud.java): the runs since the last ask, out = {their mean ms, their share of the time, %}; 0 when it did none (no row)
static jint JNICALL n_npu(JNIEnv *e, jclass c, jfloatArray out) {
    (void)c; int vk_hud_npu(float *ms, float *busy); float v[2] = {0, 0}; int n = vk_hud_npu(&v[0], &v[1]);
    if (n > 0 && out && (*e)->GetArrayLength(e, out) >= 2) (*e)->SetFloatArrayRegion(e, out, 0, 2, v);
    return n;
}
// The start-up list's progress for the overlay (Hud.java): its pipelines done << 32 | its count while it compiles; -2 before it starts, -1 once done, with nothing to
// make, or when it only makes again from the driver's cache what earlier play made (vk_prewarm_fresh: no PREP row then)
static jlong JNICALL n_prewarm(JNIEnv *e, jclass c) {
    (void)e; (void)c; int vk_prewarm_state(void), vk_prewarm_fresh(void), vk_prewarm_progress(int *done, int *total), d = 0, n = 0;
    int st = vk_prewarm_state(); if (st == 0) return -2; if (st == 2 || !vk_prewarm_fresh() || !vk_prewarm_progress(&d, &n)) return -1;
    return ((jlong)d << 32) | (jlong)(uint32_t)n;
}
static void hud_note_frame(void) { uint64_t t = mono_ns(); if (g_ft_last && t - g_ft_last < 5000000000ull) { g_ft[atomic_load(&g_ft_n) % HUD_FT] = (float)((t - g_ft_last) / 1e6); atomic_fetch_add(&g_ft_n, 1); } g_ft_last = t; }
// in frame_draw, after the frame's blit (the image in TRANSFER_DST_OPTIMAL); the last present's draw is done (its fence was waited for).
// -> 1: the block was blended in and the image left ready to present (the render pass's final layout); 0: the image still in TRANSFER_DST_OPTIMAL
static int hud_draw(uint32_t idx, VkImageView image, VkSampler sampler, VkRect2D picture, int flip) {
    pthread_mutex_lock(&g_hud_mu);
    int w = g_hud_w, h = g_hud_h; if (w > (int)g_ext2.width) w = (int)g_ext2.width; if (h > (int)g_ext2.height) h = (int)g_ext2.height;
    if (w <= 0 || h <= 0 || idx >= 8) { pthread_mutex_unlock(&g_hud_mu); return 0; }
    int blend = hud_blend_ready();
    // A failed composition probe must record nothing: the caller still blits.
    if (image && (!blend || !g_mix.pipe)) { pthread_mutex_unlock(&g_hud_mu); return 0; }
    VkDeviceSize need = (VkDeviceSize)g_hud_w * (VkDeviceSize)g_hud_h * 4;
    if (need > g_hud_bcap) {
        if (g_hud_buf) { vkDestroyBuffer(g_dev, g_hud_buf, NULL); vkFreeMemory(g_dev, g_hud_mem, NULL); g_hud_buf = VK_NULL_HANDLE; g_hud_mem = VK_NULL_HANDLE; g_hud_map = NULL; g_hud_bcap = 0; }
        g_hud_ds_buf = VK_NULL_HANDLE;   // the set is written again: a new buffer may get the old one's handle (the Odin 3's driver gave it back at once), and the set
                                         // kept the freed one: nothing drawn, and GPU page faults at every present
        VkDeviceSize cap = (need + 65535) & ~(VkDeviceSize)65535;
        VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = cap, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                 .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
        VkMemoryRequirements mr; VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(g_pd, &mp); uint32_t ty = UINT32_MAX;
        if (vkCreateBuffer(g_dev, &bi, NULL, &g_hud_buf) == VK_SUCCESS) {
            vkGetBufferMemoryRequirements(g_dev, g_hud_buf, &mr);
            for (uint32_t i = 0; i < mp.memoryTypeCount && ty == UINT32_MAX; i++)
                if ((mr.memoryTypeBits >> i & 1) && (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ty = i;
            VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = ty};
            if (ty == UINT32_MAX || vkAllocateMemory(g_dev, &ai, NULL, &g_hud_mem) != VK_SUCCESS || vkBindBufferMemory(g_dev, g_hud_buf, g_hud_mem, 0) != VK_SUCCESS
                || vkMapMemory(g_dev, g_hud_mem, 0, VK_WHOLE_SIZE, 0, &g_hud_map) != VK_SUCCESS) g_hud_map = NULL;
        }
        if (!g_hud_map) { static int said; if (!said++) LOG("[RED] [front] performance overlay: no buffer for its block: not drawn");
            if (g_hud_buf) vkDestroyBuffer(g_dev, g_hud_buf, NULL); if (g_hud_mem) vkFreeMemory(g_dev, g_hud_mem, NULL); g_hud_buf = VK_NULL_HANDLE; g_hud_mem = VK_NULL_HANDLE; g_hud_w = 0;
            pthread_mutex_unlock(&g_hud_mu); return 0; }
        g_hud_bcap = cap; g_hud_up = 0;
    }
    if (g_hud_up != g_hud_gen) {
        if (blend) memcpy(g_hud_map, g_hud_px, (size_t)need);
        else {   // the copy's form: the swapchain's channel order, opaque (premultiplied over black)
            int sw = hud_bgra(); const uint8_t *s = g_hud_px; uint8_t *d = g_hud_map;
            for (size_t i = 0; i < (size_t)need; i += 4) { d[i] = sw ? s[i + 2] : s[i]; d[i + 1] = s[i + 1]; d[i + 2] = sw ? s[i] : s[i + 2]; d[i + 3] = 255; }
        }
        g_hud_up = g_hud_gen;
    }
    int bw = g_hud_w;
    pthread_mutex_unlock(&g_hud_mu);
    if (blend && !g_hud_fb[idx]) {
        VkImageViewCreateInfo vc = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = g_img[idx], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = g_fmt,
                                    .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VkResult r = vkCreateImageView(g_dev, &vc, NULL, &g_hud_view[idx]);
        VkFramebufferCreateInfo fc = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_hud_rp, .attachmentCount = 1, .pAttachments = &g_hud_view[idx],
                                      .width = g_ext2.width, .height = g_ext2.height, .layers = 1};
        if (r == VK_SUCCESS) r = vkCreateFramebuffer(g_dev, &fc, NULL, &g_hud_fb[idx]);
        if (r != VK_SUCCESS) {
            LOG("[RED] [front] performance overlay: no framebuffer on swapchain image %u (%d): the block is copied in from now on, its background solid", idx, r);
            g_hud_blend_bad = 1; g_hud_fb[idx] = VK_NULL_HANDLE; pthread_mutex_lock(&g_hud_mu); g_hud_up = 0; pthread_mutex_unlock(&g_hud_mu);
            return 0;   // drawn from the next frame on
        }
    }
    if (!blend) {
        VkMemoryBarrier mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT};
        vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);   // after the frame's blit into the same image
        VkBufferImageCopy r = {.bufferOffset = 0, .bufferRowLength = (uint32_t)bw, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                               .imageOffset = {0, 0, 0}, .imageExtent = {(uint32_t)w, (uint32_t)h, 1}};   // the top-left corner: the in-game menu slides in from the right
        vkCmdCopyBufferToImage(g_cb, g_hud_buf, g_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        return 0;
    }
    if (g_hud_ds_buf != g_hud_buf) {   // the set names the block's buffer (the last present that read it is done)
        VkDescriptorBufferInfo bi = {g_hud_buf, 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet wr = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_hud_ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi};
        vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL); g_hud_ds_buf = g_hud_buf;
    }
    VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_img[idx], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &b);   // after the clear and the blit
    VkRect2D area = {{0, 0}, {(uint32_t)w, (uint32_t)h}};   // the block's rectangle alone: the rest of the picture is neither loaded nor stored
    VkRenderPassBeginInfo rb = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_hud_rp, .framebuffer = g_hud_fb[idx], .renderArea = area};
    VkClearValue black = {.color={{0,0,0,1}}};
    if (image) {
        compose_source(image,sampler);
        rb.renderPass=g_mix.rp;
        rb.renderArea.extent=g_ext2;
        rb.clearValueCount=1; rb.pClearValues=&black;
    }
    vkCmdBeginRenderPass(g_cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
    if (image) compose_draw(picture,flip);
    vkCmdBindPipeline(g_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_hud_pipe);
    vkCmdBindDescriptorSets(g_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_hud_pl, 0, 1, &g_hud_ds, 0, NULL);
    VkViewport v = {0, 0, (float)w, (float)h, 0, 1}; vkCmdSetViewport(g_cb, 0, 1, &v); vkCmdSetScissor(g_cb, 0, 1, &area);
    int32_t pc[4] = {bw, w, h, hud_srgb()}; vkCmdPushConstants(g_cb, g_hud_pl, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, pc);
    vkCmdDraw(g_cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(g_cb);
    return 1;
}
#include "fg_load.h"
#include "gfx_vk_fg.inc"
// Number of successful queue presents since process launch, distinct from
// simulated frames and from the compositor's actual scanouts.
static _Atomic int64_t g_submissions;
static int g_fg_recover;
static int g_fg_hold_relax; // 1.9.8's relaxed hold recovery (fg_load.h), DM_VK_FG_HOLD_RELAX=0 for the old test
static int g_fg_adaptive; // opt-in, set once by android_main on the window thread
static jlong JNICALL n_submissions(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return (jlong)atomic_load(&g_submissions);
}
static jlong JNICALL n_scanout(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return (atomic_load(&g_fg_active)&1u) ? (jlong)atomic_load(&g_scanouts) : -1;
}
static jint JNICALL n_fg_status(JNIEnv *e, jclass c, jlongArray out) {   // Hud.java's FG row
    (void)c;
    if (!(atomic_load(&g_fg_active)&1u)) return -1;
    jlong v[4] = { atomic_load(&g_fg_hud_state), atomic_load(&g_fg_gen_total),
                   atomic_load(&g_fg_mid_seen), atomic_load(&g_fg_mid_late) };
    if (out && (*e)->GetArrayLength(e, out) >= 4) (*e)->SetLongArrayRegion(e, out, 0, 4, v);
    return (jint)v[0];
}
static jint JNICALL n_even_permille(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    unsigned n=atomic_load(&g_even_n);
    if (!(atomic_load(&g_fg_active)&1u) || n<30) return -1;
    return (jint)fg_even_permille(atomic_load(&g_even_ok),n);
}
static jboolean JNICALL n_preparing(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return atomic_load(&g_state) == ST_PREP;
}
static jlong JNICALL n_presented(JNIEnv *e, jclass c) {
    (void)e; (void)c;
    return (atomic_load(&g_fg_active)&1u) ? n_submissions(e,c) : -1;
}
static struct {
    int bad;
    VkFormat failed_fmt;
    uint32_t failed_w, failed_h;
    fg_clock clock;
    fg_load load;
    fg_slot slot;
    fg_grid grid;
    int prompt;
    uint64_t source_seq;
    int refused;
    uint64_t half, start, resume_at, spacing_mid, mid_done;
    unsigned source, present, generated, skipped;
    uint32_t candidate_w, candidate_h;
    vkb_frame real;
} fg_state;
// The window thread publishes a short lease, not a mutable clock. The
// replay worker records which source actually got a shorter pacing wait.
// Only atomics cross this boundary, and skipped publications cannot alias.
static _Atomic uint64_t fg_early_until, fg_early_source[8];
// The borrow runs only on the display grid with no presentation lead
// (shifted targets are the lead's business) and stops while the
// delivery guard, suspect midpoints or the spacing controller say
// the pair is already tight. Generation need not be on.
static int pb_allowed(void) {
    return atomic_load(&g_pace_borrow_on) && g_display_grid &&
           vkb()->has_display_timing && vs_lead_fixed()==0 &&
           !atomic_load(&g_vs_lead) && !reports.guarded &&
           !reports.suspect && !reports.spacing;
}
static void pb_publish(uint64_t now) {
    int allowed=pb_allowed();
    pb.legacy_backoff=g_pb_legacy_backoff;
    atomic_store(&pb_blocked, atomic_load(&g_pace_borrow_on) && !allowed);
    atomic_store(&pb_early_until,
                 pb_request(&pb,now,atomic_load(&g_vs_r),allowed));
    atomic_store(&pb_backoff_until,pb.backoff_until);
}
// The replay thread's pace wake: the generation preroll first (its
// pattern is the narrower, older one), then the generalised borrow.
// Either way only the sleep shortens; the caller's grid still
// advances from next and show_at is never touched here. why is a
// chain_window.h reason for the window log.
uint64_t front_pace_wake(uint64_t next, uint64_t now, uint64_t period,
                         uint64_t source, int *why) {
    *why=CW_WHY_NO_LEASE;
    if (!source || atomic_load(&g_side) || atomic_load(&g_bg)) {
        *why=CW_WHY_GUARDED;
        return next;
    }
    uint64_t until=atomic_load_explicit(&fg_early_until,memory_order_relaxed);
    unsigned active=atomic_load(&g_fg_active);
    if (until && (active&1u) && active==atomic_load(&g_fg_request)) {
        uint64_t wake=fg_preroll_wake(next,now,period,atomic_load(&g_vs_r),until);
        if (wake!=next) {
            atomic_store(&fg_early_source[source%8],source);
            *why=CW_WHY_PREROLL;
            return wake;
        }
    }
    if (!atomic_load(&g_pace_borrow_on)) { *why=CW_WHY_OFF; return next; }
    if (atomic_load(&pb_blocked)) { *why=CW_WHY_GUARDED; return next; }
    until=atomic_load_explicit(&pb_early_until,memory_order_relaxed);
    if (!until) {
        *why=atomic_load(&pb_backoff_until)>now ? CW_WHY_BACKOFF : CW_WHY_NO_LEASE;
        return next;
    }
    uint64_t wake=pb_wake(next,now,period,atomic_load(&g_vs_r),until,
                          atomic_load(&g_pace_borrow_cap_ns),why);
    if (wake!=next) atomic_store(&pb_early_source[source%8],source);
    return wake;
}
static void fg_reset(void) {
    fg_state.real.img=VK_NULL_HANDLE;
    fg_state.load=(fg_load){0};
    fg_state.grid=(fg_grid){0};
    fg_state.prompt=0;
    fg_state.clock=(fg_clock){0}; fg.valid=0;
    fg_state.candidate_w=fg_state.candidate_h=0;
    fg_state.start=fg_state.resume_at=0;
    fg_state.spacing_mid=fg_state.mid_done=0;
    reports.wake_at=reports.margin_ns=0;
    reports.pressure=reports.reserve_ns=0;
    reports.phase_on=reports.phase_bias=0;
    reports.phase_history=0;
    fg_preroll_stop(&reports,0);
    atomic_store(&fg_early_until,0);
    pb_reset();
    reports.credit_due=0;
    reports.mid_start=reports.ready_cost=reports.ready_at=0;
    fg_trial_reset(&reports,0);
    fg_state.source=fg_state.present=fg_state.generated=fg_state.skipped=0;
}
// After the previous submission's fence, before taking the replay lock.
// Complete an already generated pair with its original picture first.
static void fg_apply_request(void) {
    unsigned request=atomic_load(&g_fg_request);
    if (request==atomic_load(&g_fg_active) || fg_state.real.img) return;
    fg_reset();
    fg_state.bad=0;
    if (!(request&1u)) { fg_gpu_down(); atomic_store(&g_fg_hud_state, 0); }
    else atomic_store(&g_fg_hud_state, 1);
    atomic_store(&g_even_ok,0); atomic_store(&g_even_n,0);
    atomic_store(&g_fg_active,request);
    LOG("[fg] enabled=%u mode=motion2x live=1",request&1u);
}
static struct front_window hitch;

static void fg_window_down(void) {
    hitch=(struct front_window){0};
    fg_gpu_down(); fg_reset(); fg_state.bad=0;
    scan=(struct display_samples){0};
    reports=(fg_tracker){0};
    g_vs_sc=VK_NULL_HANDLE;
    g_display_retry=0; g_display_grid=0;
    atomic_store(&g_vs_at,0); atomic_store(&g_vs_r,0); atomic_store(&g_vs_host,0);
}
// A retained swapchain can outlive the activity's display mode. Drop
// its old target and fitting history before replay starts pacing again.
// Keep scan.last across an in-game stall so its duration remains visible.
static void fg_relock_display(uint64_t now) {
    fg_epoch=now;
    fg_relock(&reports);
    atomic_store(&fg_early_until,0);
    pb_reset();
    fg_state.clock=(fg_clock){0};
    fg_state.grid=(fg_grid){0};
    fg.valid=0;
    atomic_store(&g_vs_at,0);
    atomic_store(&g_vs_host,0);
    g_vs_again=1;
    memset(g_vq,0,sizeof g_vq);
    memset(&g_lq,0,sizeof g_lq);
    if (vs_lead_fixed()<0) atomic_store(&g_vs_lead,0);
}
static void fg_display_change(uint64_t now) {
    // Keep GPU allocations. An old display's phase, pressure measurements
    // and interpolation history must not train the new display.
    fg_relock_display(now);
    fg_state.load=(fg_load){0};
    fg_state.spacing_mid=fg_state.mid_done=0;
    reports=(fg_tracker){0};
    pb_reset();
    atomic_store(&g_even_ok,0); atomic_store(&g_even_n,0);
    scan=(struct display_samples){.since=now};
}
static int fg_recovery_enabled(void) {
    return g_fg_adaptive && g_fg_recover && g_display_grid &&
           vkb()->has_display_timing && vs_lead_fixed()==0 && !atomic_load(&g_vs_lead);
}
static int fg_begin(vkb_frame *fr) {
    if (!(atomic_load(&g_fg_active)&1u) || atomic_load(&g_bg)) return 0;
    uint32_t w=(uint32_t)fr->crop[2], h=(uint32_t)fr->crop[3];
    if (fg_state.bad) {
        if (w==fg_state.failed_w && h==fg_state.failed_h && fr->fmt==fg_state.failed_fmt) return 0;
        fg_state.bad=0; fg_reset();
    }
    uint64_t now=mono_ns();
    if (!fg_state.start) fg_state.start=now;
    fg_state.source++;
    uint64_t refresh=atomic_load(&g_vs_r);
    int dm_fps_fixed(void);
    int credit=0;
    if (g_fg_adaptive) {
        int dm_fps_unlock_on(void);
        double mtl_gpu_ms(uint64_t);
        fg_load *l=&fg_state.load;
        l->no_relax=!g_fg_hold_relax;
        int was=l->hold;
        int eligible=fg_load_eligible(dm_fps_fixed(),refresh) && dm_fps_unlock_on();
        int hold=fg_load_tick_source(l,eligible,fr->n,now,fr->gpu_tag,mtl_gpu_ms,NULL,g_fg_recover);
        if (hold!=was) {
            // fg_begin is only reached after completing any pending original.
            // Retain the resources, but never interpolate across a hold.
            fg_state.clock=(fg_clock){0}; fg.valid=0;
        }
        if (l->reason)
            LOG("[fg] adaptive_hold=%d source_ms=%.2f gpu_ms=%.2f reason=%s baseline_ms=%.2f bypass=%d trial_gpu_ms=%.2f near_windows=%u gpu_samples=%u "
                "gpu_over30=%u source_over24=%u relief_windows=%u hold_windows=%u holds=%u resumes=%u hold_caps=%u",
                hold,l->mean_ms,l->gpu_ms,l->reason,l->baseline_ms,l->bypass,l->trial_gpu,l->near_windows,l->gpu_samples,
                l->gpu_over30,l->source_over24,l->relief_windows,l->hold_windows,l->holds,l->resumes,l->caps);
        if (hold) { atomic_store(&g_fg_hud_state, 2); return 0; }
        credit=g_fg_credit && eligible && fg.valid && vkb()->has_display_timing;
    }
    if (g_fg_quality && now>=fg_state.resume_at &&
        fg_quality_eligible(dm_fps_fixed(),refresh) &&
        fg_quality_hold(atomic_load(&g_even_ok),atomic_load(&g_even_n))) {
        ++reports.count.quality_holds;
        atomic_store(&g_even_ok,0); atomic_store(&g_even_n,0);
        fg_state.resume_at=now+3000000000ull;
        LOG("[fg] quality_hold=1: scanout gaps stayed uneven, originals alone for 3 s, then generation retries");
    }
    if (now<fg_state.resume_at) {
        if (g_fg_quality) { fg.valid=0; fg_state.clock=(fg_clock){0}; atomic_store(&g_fg_hud_state, 3); }
        return 0;
    }
    // Submit originals during clock acquisition. A driver without feedback
    // must not disable interpolation indefinitely.
    if (fg_epoch && vkb()->has_display_timing && !reports.latest &&
        now>=fg_epoch && now-fg_epoch<100000000ull) return 0;
    fg_state.half=fg_source_interval(&reports,&fg_state.clock,fr->n,now,fr->show_at,refresh,
                                     fg_state.grid.refresh,credit,dm_fps_fixed());
    if (!fg_state.half) { fg.valid=0; return 0; }
    if (fr->fmt!=fg.fmt || w!=fg.w || h!=fg.h) {
        // Avoid rebuilding the pipelines for one-off changes in the visible area.
        if (fg.w && (w!=fg_state.candidate_w || h!=fg_state.candidate_h)) {
            fg.valid=0;
            fg_state.candidate_w=w; fg_state.candidate_h=h;
            return 0;
        }
        fg_gpu_down();
        if (!fg_setup(fr->fmt,w,h)) {
            LOG("[RED] [fg] fallback=original size=%ux%u format=%d reason=unsupported_or_setup",w,h,(int)fr->fmt);
            fg_gpu_down(); fg_state.bad=1;
            fg_state.failed_w=w; fg_state.failed_h=h; fg_state.failed_fmt=fr->fmt;
            return 0;
        }
        LOG("[fg] mode=motion2x size=%ux%u format=%d history=ready mid_bytes=%d source=%ux%u offset=%d,%d flip=%d",
            w,h,(int)fr->fmt,fg.compact ? 4 : 8,fr->w,fr->h,fr->crop[0],fr->crop[1],fr->flip);
    }
    fg_state.candidate_w=fg_state.candidate_h=0;
    // The normal seed path still copies this image and draws the real
    // source. Do not interpolate across a missed display opportunity.
    if (fg.valid && fg_recovery_enabled() &&
        fg_late_seed(&reports,&fg_state.grid,now,fr->show_at,refresh,fg_state.half))
        fg.valid=0;
    if (!fg_record(fr->img,fr->w,fr->h,fr->crop,fr->flip)) return 0;
    fr->w=w; fr->h=h;
    return 1;
}
static void fg_submitted(int generated, uint64_t now) {
    atomic_fetch_add(&g_submissions,1);
    if (!fg_state.start || fg_state.bad) return;
    fg_state.present++;
    fg_state.generated+=generated;
    if (generated) { atomic_fetch_add(&g_fg_gen_total, generated); atomic_store(&g_fg_hud_state, 1); }
    if (generated && g_fg_adaptive) fg_state.load.pairs++;
    if (now-fg_state.start>=5000000000ull) {
        double dt=(double)(now-fg_state.start)*1e-9;
        if (fg.time_count) {
            LOG("[perf] fg_gpu samples=%u flow_ms=%.3f warp_ms=%.3f",fg.time_count,
                fg.flow_ms/fg.time_count,fg.warp_ms/fg.time_count);
            fg.flow_ms=fg.warp_ms=0;
            fg.time_count=0;
        }
        LOG("[fg] source_fps=%.2f present_fps=%.2f generated=%u skipped=%u unpaired=%u size=%ux%u",
            fg_state.source/dt, fg_state.present/dt, fg_state.generated,fg_state.skipped,
            fg_state.source-fg_state.generated,fg.w,fg.h);
        fg_state.start=now;
        fg_state.source=fg_state.present=fg_state.generated=fg_state.skipped=0;
    }
}
static void fg_schedule(vkb_frame fr, uint64_t now) {
    // Queue the true picture at the next half-step. With no presentation
    // timing extension the looper wakes for its deadline, still servicing
    // input and releasing the replay's texture immediately after the copy.
    uint64_t half=fg_state.half;
    fr.img=fg.history[fg.index].img;
    fg_state.slot=fg_plan(now, vkb()->has_display_timing ? fr.show_at : 0, half);
    int timed=fg_state.slot.acquire==now;
    uint64_t expired=!timed && fg_recovery_enabled() ?
        fg_late_acquire(&reports,&fg_state.slot,now,fr.show_at,fg_state.grid.refresh,half) : 0;
    if (g_fg_guard && fg_state.grid.refresh && !fg_state.grid.odd && timed)
        fg_state.slot.acquire=fg_guard_acquire(&reports,now,fr.show_at,fg_state.grid.refresh);
    // An explicit presentation lead uses shifted targets. Leave it to
    // the existing scheduler rather than mix two timing adjustments.
    fg_state.spacing_mid=g_fg_spacing && timed && fg_state.grid.refresh && !fg_state.grid.odd &&
                         !atomic_load(&g_vs_lead) ? fr.show_at : 0;
    fg_state.mid_done=0;
    reports.wake_at=0;
    fr.show_at=timed ? fg_state.slot.target : expired;
    fg_state.real=fr;
    fg_state.refused=0;
    fg_state.prompt=1;
    fg_state.source_seq=atomic_load(&g_frames);
}
// The replay texture has already been released by the prefix fence.
// Never touch g_fence again until the worker returns or teardown joins it.
// A slow driver gets one bounded wait, then the normal responsive fallback.
static fg_fence_result mid_wait(void *ctx) {
    (void)ctx;
    fg_fence_result r={.begin=mono_ns()};
    r.status=vkWaitForFences(g_dev,1,&g_fence,1,32000000ull);
    r.end=mono_ns();
    return r;
}
static void mid_wake(void *ctx) {
    ALooper_wake((ALooper *)ctx);
}
static void mid_dispatch(void) {
    if (!mid_wait_enabled || !g_app || !g_app->looper) return;
    // Avoid a round trip for GPU work already finished during present.
    VkResult s=vkWaitForFences(g_dev,1,&g_fence,1,0);
    if (s==VK_SUCCESS) {
        mid_stats.instant++;
        if (fg_state.spacing_mid) fg_state.mid_done=mono_ns();
        g_async_fence=0;
    } else if (s!=VK_TIMEOUT) {
        g_submit_broken=1;
        vk_bad("vkWaitForFences",s); vk_driver_lost(s);
    } else if (fg_wait_start(&mid_waiter,mid_wait,mid_wake,g_app->looper)) {
        fg_state.prompt=0;
    } else mid_stats.fallback++;
}
static int fg_timeout(void) {
    if (mid_waiter.active) return fg_wait_ready(&mid_waiter) ? 0 : 4;
    int pending=fg_state.real.img!=VK_NULL_HANDLE;
    return fg_poll_ms(&fg_state.prompt,pending,fg_state.slot.acquire,pending ? mono_ns() : 0);
}

// Android presentation timings, in CPU wall time. No extra GPU waits.
// Group statistics after unlocking the source, excluding generated outputs.
static struct present_stats {
    uint64_t start, last, gap, fence, acquire, record, queue, present, finish;
    unsigned count, slow, timeout, direct, retries, fence_busy, composed, split;
    unsigned late, menus, exclude;
    uint64_t frame_base, sample_at;
} ps;

static void present_sample(uint64_t start, uint64_t ready, uint64_t acquire_start, uint64_t acquired, uint64_t submit_start,
                           uint64_t queued, uint64_t presented, uint64_t end, int direct) {
    if (!ps.start) {
        ps.start = start;
        ps.exclude = 1; // first incomplete interval after start or resume
    }
    if (ps.last) {
        uint64_t gap = queued - ps.last;
        if (gap > ps.gap) ps.gap = gap;
        if (gap > 37500000ull) ps.late++;
        if (gap > 50000000ull) ps.slow++;
    }
    ps.last = queued;
    ps.count++; ps.direct += direct;
    ps.fence += ready - start; ps.acquire += acquired - acquire_start; ps.record += submit_start - acquired;
    ps.queue += queued - submit_start; ps.present += presented - queued; ps.finish += end - presented;
    if (end - ps.start < 5000000000ull) return;
    double to_ms = 1e-6 / ps.count;
    LOG("[perf] driver=%s samples=%u gap_max_ms=%.1f gaps_over50=%u acquire_timeouts=%u direct_copies=%u "
        "prev_fence_ms=%.2f acquire_ms=%.2f record_ms=%.2f submit_ms=%.2f present_ms=%.2f finish_ms=%.2f",
        vk_driver_name() ? "custom" : "system", ps.count, ps.gap*1e-6, ps.slow, ps.timeout, ps.direct,
        ps.fence*to_ms, ps.acquire*to_ms, ps.record*to_ms, ps.queue*to_ms, ps.present*to_ms, ps.finish*to_ms);
    LOG("[perf] composed_outputs=%u split_copies=%u",ps.composed,ps.split);
    LOG("[perf] swap_images=%u timing=%d display_gaps=%u display_fps=%.2f display_gap_max_ms=%.1f "
        "display_over50=%u fg_acquire_retries=%u async_fence_timeouts=%u "
        "scanout=%u even=%u even_n=%u even_pct=%.1f",
        g_nimg, (int)vkb()->has_display_timing, scan.gaps, scan.total ? scan.gaps*1e9/scan.total : 0.0,
        scan.longest*1e-6, scan.slow, ps.retries, ps.fence_busy,
        reports.count.scanout,reports.count.even,reports.count.even_n,
        reports.count.even_n ? 100.0*reports.count.even/reports.count.even_n : -1.0);
    unsigned jobs=mid_stats.complete+mid_stats.timed_out;
    if (jobs || mid_stats.instant || mid_stats.fallback) {
        double scale=jobs ? 1e-6/jobs : 0;
        LOG("[perf] fg_fence instant=%u completed=%u worker_timeout=%u fallback=%u "
            "wait_ms=%.3f wake_ms=%.3f wake_max_ms=%.3f",
            mid_stats.instant,mid_stats.complete,mid_stats.timed_out,mid_stats.fallback,
            mid_stats.waits*scale,mid_stats.delays*scale,mid_stats.peak_delay*1e-6);
        mid_stats=(struct mid_stats){0};
    }
    if (vkb()->has_display_timing) {
        const fg_counts *c=&reports.count;
        LOG("[perf] present_ids mid_sent=%u real_sent=%u solo_sent=%u mid_seen=%u real_seen=%u solo_seen=%u "
            "mid_late=%u real_late=%u solo_late=%u zero_time=%u same_time=%u older=%u unknown=%u "
            "expired=%u partial=%u mid_rebased=%u real_adjusted=%u",
            c->sent[FG_MID],c->sent[FG_REAL],c->sent[FG_SOLO],
            c->seen[FG_MID],c->seen[FG_REAL],c->seen[FG_SOLO],
            c->late[FG_MID],c->late[FG_REAL],c->late[FG_SOLO],
            c->zero,c->same,c->older,c->unknown,c->expired,c->partial,c->rebased,c->adjusted);
        LOG("[perf] fg_delivery guarded=%u deferred=%u mid_pending=%u mid_expired=%u real_expired=%u solo_expired=%u relocks=%u stale_reports=%u mid_returned=%u "
            "late_seed=%u submit_late=%u slot_kept=%u",
            (unsigned)(g_fg_guard && reports.guarded),c->deferred,c->mid_pending,c->missed[FG_MID],
            c->missed[FG_REAL],c->missed[FG_SOLO],c->relocks,c->stale,c->mid_returned,
            c->late_seed,c->submit_late,c->slot_kept);
        LOG("[perf] fg_spacing samples=%u late_ready=%u tight_pairs=%u spaced=%u capped=%u delay_ms=%.3f",
            c->samples,c->late_ready,c->tight_pairs,c->spaced,c->capped,
            c->spaced ? c->delay_ns*1e-6/c->spaced : 0.0);
        LOG("[perf] fg_margin samples=%u shaved=%u shifted=%u wake_ms=%.3f prep_ms=%.3f budget_ms=%.3f",
            c->margin_n,c->shaved,c->shifted,
            c->margin_n ? c->wake_ns*1e-6/c->margin_n : 0.0,
            c->margin_n ? c->prep_ns*1e-6/c->margin_n : 0.0,
            g_fg_margin ? fg_margin_ns(&reports)*1e-6 : 0.0);
        if (c->timed) {
            double ms=1e-6/c->timed;
            LOG("[perf] fg_timing samples=%u original_late=%u final_late=%u moved=%u "
                "lock_ms=%.3f submit_ms=%.3f present_ms=%.3f original_slack_ms=%.3f "
                "final_slack_ms=%.3f to_display_ms=%.3f",
                c->timed,c->original_late,c->final_late,c->moved,
                c->lock_ns*ms,c->submit_ns*ms,c->present_ns*ms,c->original_slack_ns*ms,
                c->final_slack_ns*ms,c->to_display_ns*ms);
        }
        LOG("[perf] fg_cadence gap_1=%u gap_2=%u gap_3=%u gap_4plus=%u "
            "scanout=%u even=%u even_n=%u even_pct=%.1f odd_grid=%d rebase=%d "
            "odd_snapped=%u odd_rebased=%u quality=%d quality_holds=%u "
            "adaptive=%d tight_late=%u trimmed=%u reserve_ms=%.3f "
            "preroll_trials=%u preroll_used=%u preroll_seen=%u preroll_even=%u preroll_backoff=%u "
            "alternating_trials=%u alternating_seen=%u alternating_even=%u",
            c->gaps[0],c->gaps[1],c->gaps[2],c->gaps[3],
            c->scanout,c->even,c->even_n,c->even_n ? 100.0*c->even/c->even_n : -1.0,
            g_fg_odd_grid,g_fg_rebase,c->odd_snapped,c->odd_rebased,g_fg_quality,c->quality_holds,g_fg_slack,
            c->tight_late,c->trimmed,reports.reserve_ns*1e-6,
            c->preroll_trials,c->preroll_used,c->preroll_seen,c->preroll_even,c->preroll_backoff,
            c->alternating_trials,c->alternating_seen,c->alternating_even);
        LOG("[perf] fg_phase enabled=%d gap_13=%u gap_22=%u gap_31=%u other=%u "
            "mid_earlier=%u real_earlier=%u bias=%d subslot=%u low_lead=%u "
            "blocked=%u adjusted_seen=%u adjusted_even=%u "
            "trial=%d ctrl_n=%u ctrl_even=%u trial_n=%u trial_even=%u rollbacks=%u held=%u "
            "matched=%d ready_short=%u ready_skip=%u credit=%d clock_credit=%u "
            "headroom=%d lead_hint=%u lead_seen=%u lead_even=%u credit_pair=%u "
            "sparse_try=%u sparse_stale=%u sparse_tight=%u sparse_hint=%u sparse_seen=%u sparse_even=%u",
            g_fg_phase,c->phase_13,c->phase_22,c->phase_31,c->phase_other,
            c->phase_mid,c->phase_real,reports.phase_bias,c->phase_trim,c->phase_low,
            c->phase_blocked,c->phase_seen,c->phase_even,g_fg_trial,
            c->ctrl_n,c->ctrl_even,c->trial_n,c->trial_even,c->rollbacks,c->held,
            g_fg_match,c->ready_short,c->ready_skip,g_fg_credit,c->clock_credit,
            g_fg_headroom,c->lead_hint,c->lead_seen,c->lead_even,c->credit_pair,
            c->sparse_try,c->sparse_stale,c->sparse_tight,c->sparse_hint,c->sparse_seen,c->sparse_even);
        LOG("[perf] pace_borrow enabled=%d cap_ms=%.2f trials=%u used=%u seen=%u good=%u backoff=%u renewals=%u active=%d",
            atomic_load(&g_pace_borrow_on),atomic_load(&g_pace_borrow_cap_ns)*1e-6,
            pb.trials,pb.used,pb.seen_total,pb.good_total,pb.backoffs,pb.renewals,!!pb.start);
        reports.count=(fg_counts){0};  // outstanding IDs can arrive in the next window
    }
    static lab_totals lab;
    struct display_samples lab_display=scan;
    scan=(struct display_samples){.since=scan.since, .last=scan.last};
    uint64_t frames=atomic_load_explicit(&g_frames,memory_order_relaxed);
    unsigned menus=atomic_load(&menu_changes);
    if (!ps.exclude && ps.sample_at && menus==ps.menus && !atomic_load(&g_side) && !atomic_load(&g_bg) &&
            frames>=ps.frame_base && queued>ps.sample_at) {
        // Keep source-frame timing after a live setting change. Omit the window containing the menu.
        LOG("[perf] game_window ms=%.3f frames=%llu intervals=%u over37=%u over50=%u peak_ms=%.3f",
            (queued-ps.sample_at)*1e-6,(unsigned long long)(frames-ps.frame_base),ps.count,ps.late,ps.slow,ps.gap*1e-6);
        void vk_upscaler_info(uint32_t v[4]);
        uint32_t dims[4];
        vk_upscaler_info(dims);
        if (lab_append(&lab,dims[0] && dims[1],queued-ps.sample_at,frames-ps.frame_base,
                       ps.slow,ps.gap,vkb()->has_display_timing && lab_display.gaps,
                       lab_display.slow,lab_display.longest)) {
            LOG("[perf] lab_summary mode=%c ms=%llu frames=%llu over50=%llu peak_ms=%.3f "
                "display_over50=%llu display_peak_ms=%.3f windows=%u profile=%s display_valid=%u "
                "input=%ux%u output=%ux%u sample_ms=%llu sample_frames=%llu sample_late=%llu sample_peak=%.3f",
                lab_mode(),(unsigned long long)(lab.ns/1000000),
                (unsigned long long)lab.frames,(unsigned long long)lab.over50,lab.peak*1e-6,
                (unsigned long long)lab.display_over50,lab.display_peak*1e-6,lab.windows,
                lab_profile(),lab.valid,dims[0],dims[1],dims[2],dims[3],
                (unsigned long long)(lab.sample_ns/1000000),(unsigned long long)lab.sample_frames,
                (unsigned long long)lab.sample_late,lab.sample_peak*1e-6);
        }
    } else lab.armed=0;
    ps = (struct present_stats){.start=end, .last=queued, .sample_at=queued, .frame_base=frames, .menus=menus};
}

static int frame_draw(void) {
    int st = atomic_load(&g_state);
    sc_follow_window();
    // Even the status screen reuses the submit fence. Losing a pending
    // original on pause must not let status_draw race the worker.
    if (mid_waiter.active) {
        fg_fence_result r;
        if (!fg_wait_take(&mid_waiter,&r)) return 1;
        uint64_t delay=mono_ns()-r.end;
        mid_stats.waits+=r.end-r.begin;
        mid_stats.delays+=delay;
        if (delay>mid_stats.peak_delay) mid_stats.peak_delay=delay;
        if (r.status==VK_SUCCESS) {
            g_async_fence=0;
            mid_stats.complete++;
            if (fg_state.spacing_mid) fg_state.mid_done=r.end;
        } else if (r.status==VK_TIMEOUT) {
            mid_stats.timed_out++;   // g_async_fence stays armed
        } else {
            g_submit_broken=1;
            vk_bad("vkWaitForFences",(VkResult)r.status); vk_driver_lost((VkResult)r.status);
            return 1;
        }
    }
    if (!g_sc || (st != ST_GAME && st != ST_DEMO)) { hitch=(struct front_window){0}; fg_reset(); return 0; }
    // History and status submissions use the same command buffer, but no
    // replay texture. Check their fence before taking the publisher's lock.
    // A busy GPU must not keep input, or the next source publication, waiting.
    uint64_t start=mono_ns(), ready=start;
    if (g_async_fence) {
        VkResult wait=vkWaitForFences(g_dev,1,&g_fence,1,1000000ull);
        ready=mono_ns();
        hitch.async_wait+=ready-start;
        if (wait==VK_TIMEOUT) { hitch.async_timeout++; ps.fence_busy++; return 1; }
        if (wait!=VK_SUCCESS) {
            g_submit_broken=1;
            vk_bad("vkWaitForFences",wait); vk_driver_lost(wait); return 1;
        }
        g_async_fence=0;
    }
    fg_collect_times();
    fg_apply_request();
    vkb_frame fr;
    int extra = fg_state.real.img != VK_NULL_HANDLE;
    if (extra) {
        if (fg_state.spacing_mid) {
            fg_state.slot.acquire=fg_space_real(&reports,fg_state.slot.acquire,
                fg_state.mid_done ? fg_state.mid_done : ready,ready,
                fg_state.spacing_mid,fg_state.slot.target,fg_state.grid.refresh,g_fg_margin);
            fg_state.spacing_mid=0;
        }
        if (ready<fg_state.slot.acquire) return 1;
        if (fg_overdue(fg_state.slot,ready,fg_state.half,fg_state.refused) && vkb_frame_lock(&fr)) {
            if (fr.n!=g_shown) {
                // A newer picture is ready. Let the compositor catch up
                // on real frames, then establish fresh interpolation history.
                fg_state.real.img=VK_NULL_HANDLE; fg_state.skipped++;
                fg_state.clock=(fg_clock){0}; fg.valid=0; extra=0;
                fg_state.resume_at=ready+250000000ull;
            } else vkb_frame_unlock();
        }
    } else if (!vkb_frame_lock(&fr)) return 0;
    if (extra) fr=fg_state.real;
    else if (fr.n == g_shown || sc_encoding(fr.fmt)) { vkb_frame_unlock(); return 1; }
    uint64_t acquire_start=mono_ns();
    // Do not stall the replay publisher for up to 100 ms while the
    // compositor owns every image. Release its lock between FG attempts.
    int bounded=!extra && (atomic_load(&g_fg_active)&1u);
    uint64_t budget=extra ? 0 : bounded ? 1000000ull : 100000000ull;
    uint32_t idx; VkResult r = vkAcquireNextImageKHR(g_dev, g_sc, budget, g_acq, VK_NULL_HANDLE, &idx);
    uint64_t acquired=mono_ns();
    hitch.acquire+=acquired-acquire_start;
    if (r==VK_TIMEOUT || r==VK_NOT_READY) hitch.retry++;
    if (extra && (r==VK_TIMEOUT || r==VK_NOT_READY)) { fg_state.refused=1; ps.retries++; }
    if (!extra && (r==VK_TIMEOUT || r==VK_NOT_READY) && ++ps.timeout==1)
        LOG("[perf] acquire_timeout_ms=%u",(unsigned)(budget/1000000));
    if (r == VK_ERROR_OUT_OF_DATE_KHR) g_sc_stale = 1;
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        if (!extra) vkb_frame_unlock();
        return 1;
    }
    vkResetFences(g_dev, 1, &g_fence); vkResetCommandBuffer(g_cb, 0);
    VkCommandBufferBeginInfo cbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vkBeginCommandBuffer(g_cb, &cbi);
    VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_img[idx], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    int valid_crop = fg_visible(fr.w,fr.h,fr.crop);
    if (!valid_crop) {
        // Present the complete real image if the guest sent out-of-range coordinates.
        fr.crop[0]=fr.crop[1]=0; fr.crop[2]=(int)fr.w; fr.crop[3]=(int)fr.h;
        fg.valid=0;
    }
    if (!extra) {
        vs_prepare(acquired);
        // A queued image can carry an absolute target for the previous mode.
        if (fg_epoch==acquired || !g_display_grid) fr.show_at=0;
    }
    // Drain pending notifications before treating the clock as stale.
    // Never invalidate a pair between its midpoint and original.
    if (!extra && g_fg_relock && (atomic_load(&g_fg_active)&1u) &&
        vkb()->has_display_timing && fg_feedback_stale(&reports,acquired)) {
        vs_read();
        if (fg_feedback_stale(&reports,acquired)) fg_relock_display(acquired);
    }
    if (fr.show_at && fr.show_at<=fg_epoch) fr.show_at=0;
    int generated = !extra && valid_crop && fg_begin(&fr);
    // the crop rectangle into the window, scaled to fit with its aspect kept
    int cw = fr.crop[2] > 0 ? fr.crop[2] : (int)fr.w, ch = fr.crop[3] > 0 ? fr.crop[3] : (int)fr.h;
    double sx = (double)g_ext2.width / cw, sy = (double)g_ext2.height / ch, sc = sx < sy ? sx : sy;
    int dw = (int)(cw * sc), dh = (int)(ch * sc), dx = ((int)g_ext2.width - dw) / 2, dy = ((int)g_ext2.height - dh) / 2;
    int drawn=0, direct=0;
    VkRect2D picture={{dx,dy},{(uint32_t)dw,(uint32_t)dh}};
    if ((generated || extra) && fg.compact && g_fmt==VK_FORMAT_R8G8B8A8_UNORM &&
        !fr.crop[0] && !fr.crop[1] && dw>0 && dh>0 && (uint32_t)cw==fg.w && (uint32_t)ch==fg.h) {
        VkImageView src=generated ? fg.mid.view : fg.history[fg.index].view;
        drawn=hud_draw(idx,src,fg.sampler,picture,fr.flip);
        ps.composed+=drawn;
    }
    if (!drawn) {
        if (dw!=(int)g_ext2.width || dh!=(int)g_ext2.height) {
            VkClearColorValue black = {{0, 0, 0, 1}}; VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(g_cb, g_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
            VkMemoryBarrier mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT};
            vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        }
        VkImageBlit bl = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .srcOffsets = {{fr.crop[0], fr.crop[1], 0}, {fr.crop[0] + cw, fr.crop[1] + ch, 1}},
                          .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstOffsets = {{dx, dy, 0}, {dx + dw, dy + dh, 1}}};
        if (fr.flip) { bl.srcOffsets[0].y = fr.crop[1] + ch; bl.srcOffsets[1].y = fr.crop[1]; }   // the window image is stored bottom-up (NVN's lower-left origin)
        // Use the original filtered blit on the system driver, including 1:1.
        if (!generated && !fr.flip && fr.fmt==g_fmt && cw==dw && ch==dh && vk_driver_name() &&
            fr.crop[0]>=0 && fr.crop[1]>=0 && (int64_t)fr.crop[0]+cw<=fr.w && (int64_t)fr.crop[1]+ch<=fr.h) {
            direct=1;
            VkImageCopy cp={.srcSubresource=bl.srcSubresource,.srcOffset=bl.srcOffsets[0],.dstSubresource=bl.dstSubresource,
                .dstOffset=bl.dstOffsets[0],.extent={(uint32_t)dw,(uint32_t)dh,1}};
            vkCmdCopyImage(g_cb,fr.img,VK_IMAGE_LAYOUT_GENERAL,g_img[idx],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&cp);
        } else {
            vkCmdBlitImage(g_cb, generated ? fg.mid.img : fr.img, VK_IMAGE_LAYOUT_GENERAL, g_img[idx],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
        }
        drawn=hud_draw(idx,VK_NULL_HANDLE,VK_NULL_HANDLE,picture,0);
    }
    if (!extra) hud_note_frame();   // Keep the graph in game frames, never synthetic FPS.
    if (!drawn) {   // (its render pass leaves the image ready to present)
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = 0; b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(g_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    }
    vkEndCommandBuffer(g_cb);
    VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &g_acq, .pWaitDstStageMask = &ws, .commandBufferCount = 1, .pCommandBuffers = &g_cb,
                       .signalSemaphoreCount = 1, .pSignalSemaphores = &g_done[idx]};
    vs_read();
    uint64_t original_target=extra ? fr.show_at : 0;
    int train_slack=extra && g_fg_slack && reports.wake_at && !fg_state.refused;
    uint64_t display_target=fr.show_at;
    int preroll=0;
    if (generated && g_display_grid && vkb()->has_display_timing) {
        int dm_fps_fixed(void);
        uint64_t requested=fr.show_at;
        uint64_t now=mono_ns();
        fr.show_at=fg_grid_mid(&fg_state.grid,requested,now,atomic_load(&g_vs_r),
                               fg_state.half,dm_fps_fixed());
        if (!fg_state.grid.refresh && g_fg_odd_grid) {
            fr.show_at=fg_odd_grid_mid(&fg_state.grid,requested,now,atomic_load(&g_vs_r),
                                       fg_state.half,dm_fps_fixed(),g_fg_rebase);
            if (fg_state.grid.odd) {
                ++reports.count.odd_snapped;
                reports.count.odd_rebased+=requested<now && fr.show_at!=requested;
            }
        }
        if (fg_state.grid.refresh) fg_state.half=fg_odd_real_slots(&fg_state.grid)*fg_state.grid.refresh;
        reports.count.rebased+=requested!=fr.show_at;
        // The phase/spacing controllers are four-slot machinery; an
        // odd pair snapped to the grid does not train or use them.
        reports.phase_on=g_fg_phase && fg_state.grid.refresh && !fg_state.grid.odd && vs_lead_fixed()==0;
        reports.trial_on=g_fg_trial;
        reports.match_on=g_fg_match;
        reports.headroom_on=g_fg_headroom && !atomic_load(&g_vs_lead);
        if (!reports.phase_on) {
            reports.phase_bias=0;
            reports.phase_history=0;
            fg_preroll_stop(&reports,0);
        }
        // fg_schedule uses fr.show_at to plan the original. Only this
        // midpoint's Vulkan presentation timestamp may advance one slot.
        preroll=reports.phase_on && fr.n && atomic_load(&fg_early_source[fr.n%8])==fr.n;
        if (preroll) {
            // Never combine a work advance with a display-time hint.
            reports.trial.pending=0;
            reports.lead_pending=0;
            reports.mid_start=now;
            display_target=fr.show_at;
        } else display_target=fg_phase_mid(&reports,g_vs_id,fr.show_at,now,fg_state.grid.refresh);
    } else if (extra && g_display_grid && vkb()->has_display_timing) {
        uint64_t requested=fr.show_at;
        uint64_t prepared=mono_ns();
        fr.show_at=!fg_state.refused && fg_recovery_enabled() ?
            fg_keep_real(&reports,&fg_state.grid,requested,prepared,fg_state.mid_done) :
            fg_grid_real(&fg_state.grid,requested,prepared);
        display_target=fr.show_at;
        // A refused swap image is a retry, not a late looper wake.
        if (reports.wake_at && !fg_state.refused)
            fg_margin_sample(&reports,ready,prepared,requested!=fr.show_at);
        reports.count.adjusted+=requested!=fr.show_at;
    } else {
        fg_state.grid=(fg_grid){0};
        reports.phase_on=reports.phase_bias=0;
        reports.phase_history=0;
        fg_preroll_stop(&reports,reports.early.until);
        atomic_store(&fg_early_until,0);
    }
    uint32_t vid = g_vs_id++; VkPresentTimeGOOGLE pt = {vid, vs_show_at(display_target, vid)};
    VkPresentTimesInfoGOOGLE pti = {.sType = VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE, .swapchainCount = 1, .pTimes = &pt};
    uint64_t submit_start = mono_ns();
    pthread_mutex_lock(&vkb()->qmu);
    uint64_t locked=mono_ns(), copy_wait=0;
    int split=generated && fg_split;
    VkResult submit=VK_SUCCESS;
    VkCommandBuffer both[2]={fg_prefix,g_cb};
    int copy_pending=0;
    if (split) {
        VkSubmitInfo prefix={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&fg_prefix};
        submit=vkResetFences(g_dev,1,&g_copy_fence);
        if (submit==VK_SUCCESS) submit=vkQueueSubmit(g_q,1,&prefix,g_copy_fence);
        copy_pending=submit==VK_SUCCESS;
        if (!copy_pending && submit!=VK_ERROR_DEVICE_LOST) {
            // Nothing queued yet. Retry both command buffers in one submit
            // and keep the source locked until the full fence signals.
            si.commandBufferCount=2; si.pCommandBuffers=both;
            split=0; fg_prefix=VK_NULL_HANDLE; submit=VK_SUCCESS;
        }
    }
    if (submit==VK_SUCCESS) submit=vkQueueSubmit(g_q,1,&si,g_fence);
    VkPresentInfoKHR pi = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .pNext = vkb()->has_display_timing ? &pti : NULL, .waitSemaphoreCount = 1, .pWaitSemaphores = &g_done[idx], .swapchainCount = 1,
                           .pSwapchains = &g_sc, .pImageIndices = &idx};
    uint64_t queued = mono_ns();
    r = submit == VK_SUCCESS ? vkQueuePresentKHR(g_q, &pi) : submit;
    pthread_mutex_unlock(&vkb()->qmu);
    uint64_t presented = mono_ns();
    if (submit != VK_SUCCESS) {
        // A successful prefix still owns the source if the second submit fails.
        if (copy_pending) vkWaitForFences(g_dev,1,&g_copy_fence,1,UINT64_MAX);
        // A failed submit leaves the reset fence unsignalled forever.
        g_submit_broken=1;
        vk_bad("vkQueueSubmit",submit);
        vk_driver_lost(submit);
    } else {
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            if (pi.pNext) {
                if (generated) {
                    fg_track_mid(&reports,vid,pt.desiredPresentTime,fr.show_at);
                    fg_credit_submit(&reports,vid,fr.n);
                    if (preroll) {
                        reports.slot[vid%FG_RECORDS].preroll=1;
                        ++reports.count.preroll_used;
                    }
                    atomic_store(&fg_early_until,fg_preroll_request(&reports,presented,fg_state.grid.refresh));
                }
                else {
                    fg_track_submit(&reports,vid,extra ? FG_REAL : FG_SOLO,pt.desiredPresentTime);
                    // Which mechanism shortened this original's pace
                    // sleep, for the borrow's scoring (pace_borrow.h).
                    if (fr.n && atomic_load(&pb_early_source[fr.n%8])==fr.n) {
                        reports.slot[vid%FG_RECORDS].borrowed=1;
                        ++pb.used;
                    } else if (fr.n && atomic_load(&fg_early_source[fr.n%8])==fr.n)
                        reports.slot[vid%FG_RECORDS].preroll=1;
                }
                pb_publish(presented);
                if (extra) {
                    // The display fit can change by a few ns between the two presents.
                    uint64_t period=fg_state.grid.refresh ? fg_state.grid.refresh : atomic_load(&g_vs_r);
                    fg_real_times(&reports,vid,original_target,submit_start,locked,queued,
                                  presented,period,train_slack);
                }
            }
            fg_submitted(generated,queued);
            if (generated) fg_schedule(fr,queued);
        } else {
            fg.valid=0;
            fg_preroll_stop(&reports,0);
            atomic_store(&fg_early_until,0);
            fg_state.grid=(fg_grid){0};
            if (r==VK_ERROR_OUT_OF_DATE_KHR || r==VK_ERROR_SURFACE_LOST_KHR) g_sc_stale=1;
            else vk_bad("vkQueuePresentKHR",r);
        }
        if (extra) g_async_fence=1;
        else {
            // The source texture belongs to replay until this copy completes.
            uint64_t copy_start=mono_ns();
            VkResult wait=vkWaitForFences(g_dev,1,split ? &g_copy_fence : &g_fence,1,UINT64_MAX);
            copy_wait=mono_ns()-copy_start;
            if (split) { ps.split++; g_async_fence=1; }
            else if (generated && fg_state.spacing_mid) fg_state.mid_done=copy_start+copy_wait;
            if (wait!=VK_SUCCESS) {
                g_submit_broken=1;
                vk_bad("vkWaitForFences",wait); vk_driver_lost(wait);
            }
        }
    }
    if (extra) {
        fg_state.real.img=VK_NULL_HANDLE;
        // A source wake may have been consumed by this original.
        fg_state.prompt=fg_state.source_seq!=atomic_load(&g_frames);
    }
    else { g_shown=fr.n; vkb_frame_unlock(); }
    if ((r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) && !atomic_load(&g_bg)) {
        // The bounded guard changes the acquisition time, not the
        // original's presentation target or the prefix fence ownership.
        if (generated && split && !g_submit_broken && g_async_fence &&
            fg_state.real.img && fg_state.real.show_at)
            mid_dispatch();
        uint64_t end=mono_ns();
        front_queued(&hitch,fr.n,generated,extra,acquired,submit_start,locked,queued,presented,copy_wait);
        if (!extra) present_sample(start, ready, acquire_start, acquired, submit_start, queued, presented, end, direct);
    } else hitch=(struct front_window){0};
    return 1;
}

// ---------- Input ----------
// The touch controls (Gamepad.java) and a physical controller (the native input queue) are merged as dm/ios's DmGamepad.m does: buttons ORed, a tilted physical stick wins
static int g_ctl_used;
static uint64_t g_pad_btn, g_hat; static int32_t g_axis[4];   // g_hat: the buttons a controller sends as axes, not as keys: the directions a hat holds and
// analog triggers past half. A key event's pad state includes them (droidplay-core#527): it used to send the keys alone, so on a controller whose D-pad is a hat
// (the AYN Thor's) the repeats Android sends for a held A or B told the game the D-pad was let go, and a held hat sends nothing to say otherwise
static pthread_mutex_t g_in_mu = PTHREAD_MUTEX_INITIALIZER; static uint64_t g_touch_btn, g_shake_btn, g_pad_now; static int32_t g_touch_ax[4];
// The Android queue owns g_axis and the held-key mask. Only its published
// snapshot is shared with the UI thread, which may take over a wired pad.
static int32_t g_pad_ax[4];
static int g_usb_pad;
static _Atomic int g_drop_android_pad;
static int tilted(int32_t x, int32_t y) { return (int64_t)x * x + (int64_t)y * y > (int64_t)4000 * 4000; }
// g_bg: the app in the background (on_cmd). g_swallow: the buttons held when the in-game menu closed stay from the game until they are let go
static uint64_t g_swallow;
// The in-game menu (GameMenu.java: Back, a controller's Mode or Menu key, or the ≡ button opens it from the right; the picture, the frame rate, the touch layout, the save,
// back to the launcher). The game is not held: it goes on drawing, so a picture choice shows at once. It takes no input while the menu is open: the menu's own window has
// the focus and a controller's keys and sticks, and what this side last had of them would otherwise stay held. Until 2026-12-13 a pause menu drawn over the held game
// (g_menu) and a side menu that let the sticks through to the game were two menus, their controller keys sent here from this queue
static void publish(void) {
    pthread_mutex_lock(&g_in_mu);
    int32_t lx = g_touch_ax[0], ly = g_touch_ax[1], rx = g_touch_ax[2], ry = g_touch_ax[3];
    if (tilted(g_pad_ax[0], g_pad_ax[1])) { lx = g_pad_ax[0]; ly = g_pad_ax[1]; }
    if (tilted(g_pad_ax[2], g_pad_ax[3])) { rx = g_pad_ax[2]; ry = g_pad_ax[3]; }
    uint64_t b = g_touch_btn | g_pad_now | g_shake_btn; g_swallow &= b;
    if (atomic_load(&g_side)) dm_input_set(0, 0, 0, 0, 0); else dm_input_set(b & ~g_swallow, lx, ly, rx, ry);
    pthread_mutex_unlock(&g_in_mu);
}
// What holds the game in the background (on_cmd): the audio suspended, and for a game Horizon suspends out of focus (every focus handling mode but 1: dm_focus_suspends)
// the clock and the vibration stopped too, as a suspended application is held. In the background the game went on ticking before (its vsync events and audio renderer at
// full rate: about 60-90 ms of CPU a second for Ocarina of Time on an Odin 3), where a Switch suspends it. The clock's freeze reason 1 (dm.h: "background") has one owner here
int dm_focus_suspends(void);   // hle_oe.c
static void hold_sync(void) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static int held;
    pthread_mutex_lock(&mu);
    int bg = atomic_load(&g_bg), hold = bg && dm_focus_suspends();
    if (hold && !held) { dm_audio_suspend(1); guest_clock_freeze_for(1, 1); dm_haptics_suspend(DM_HAPTICS_INACTIVE, 1); }
    else if (!hold && held) { dm_haptics_suspend(DM_HAPTICS_INACTIVE, 0); guest_clock_freeze_for(1, 0); }
    if (held != hold) LOG("[perf] background=%d clock_held=%d", bg, hold);
    held = hold;
    dm_audio_suspend(bg);
    pthread_mutex_unlock(&mu);
}
static void JNICALL n_side(JNIEnv *e, jclass c, jboolean on) {   // the in-game menu opened or closed (GameMenu.java show, closed): the game takes no input while it is open
    (void)e; (void)c;
    if (!on) { pthread_mutex_lock(&g_in_mu); g_swallow = g_touch_btn | g_pad_now; pthread_mutex_unlock(&g_in_mu); }   // what is still held as it closes stays from the game until let go
    atomic_fetch_add(&menu_changes, 1);
    atomic_store(&g_side, on ? 1 : 0); publish();
    LOG("in-game menu %s", on ? "open: the game goes on drawing and takes no input" : "closed");
}
// The menu's upscaler and anti-aliasing (gfx_vk_upsq.inc vk_upscaler, vk_antialias: DM_VK_UPSCALER's and DM_ANTIALIAS's values in order): set >= 0 chooses from the next frame
// on and writes both choices to the game folder's panel.txt, which the next start reads over launcher.txt and the launcher's settings screen takes in; -1 only reads.
// Returns the choice in effect
static const char *const k_upscalers[] = {"game", "bicubic", "sgsr", "fsr", "bilinear"}, *const k_antialias[] = {"game", "fxaa", "fxaa_light"};
int vk_sgsr_sharp_live(int value), vk_npu_live(int v), vk_gpu_floor_live(int v), vk_gpu_floor_pct(void), dm_android_fast_cores_live(int v), dm_render_rows_live(int rows), dm_render_rows_hi(void), dm_render_fallback_live(int v);
static int abxy_live(int v);   // the controller's face buttons by position (0) or by label (1): DM_PAD_ABXY, below
static int g_hud_mode = -1;   // the menu's performance overlay (n_live LV_HUD: 0 off, 1 the frame rate, 2 all of it, 3 horizontal), for panel.txt; -1 not chosen there
static const char *const k_hud[] = {"0", "fps", "1", "wide"};   // DM_HUD's values in that order
static int g_hud_see = -1;   // the menu's overlay transparency (n_live LV_HUD_SEE: its background, 0 solid to 100 none; Hud.java draws it), for panel.txt; -1 not chosen there
static void panel_write(void) {   // every choice the menu has here, as it stands (the launcher takes the keys it has rows for)

    int vk_upscaler(int set), vk_antialias(int set), dm_fps_fixed(void); int u = vk_upscaler(-1), a = vk_antialias(-1), v;
    char p[700]; snprintf(p, sizeof p, "%s/panel.txt", g_game); FILE *f = fopen(p, "w");
    if (!f) { LOG("[RED] in-game menu: %s not written: the next start goes back to the launcher's choices", p); return; }
    fprintf(f, "# written by the in-game menu (GameMenu.java); the launcher's settings screen takes it in and removes it\n");
    if (u >= 0 && u < (int)(sizeof k_upscalers / sizeof *k_upscalers)) fprintf(f, "DM_VK_UPSCALER=%s\n", k_upscalers[u]);
    if (a >= 0 && a < (int)(sizeof k_antialias / sizeof *k_antialias)) fprintf(f, "DM_ANTIALIAS=%s\n", k_antialias[a]);
    int sharp = vk_sgsr_sharp_live(-1);
    if (sharp > 0) fprintf(f, "DM_VK_UPSCALER_SGSR_SHARP=%d.%d\n", sharp/10, sharp%10);
    fprintf(f, "DM_FPS_CAP=%d\n", dm_fps_fixed());
    fprintf(f, "DM_VK_FG=%u\n", atomic_load(&g_fg_request)&1u);
    // The ceiling and the variable-resolution toggle are one choice, written as a pair (1.9.7): the rows in effect may be a step below the
    // ceiling and must not become the saved choice, and the toggle must not be lost beside it. No toggle where there are no levels (docked mode):
    // the rows alone, and the launcher quietly keeps its handheld toggle
    if ((v = dm_render_rows_live(-1)) > 0) fprintf(f, "DM_RENDER_ROWS=%d\n", v);
    if ((v = dm_render_fallback_live(-1)) >= 0) fprintf(f, "DM_RENDER_FALLBACK=%d\n", v);
    if ((v = vk_npu_live(-1)) >= 0) fprintf(f, "DM_VK_NPU=%s\n", v ? "npu" : "0");
    if ((v = vk_gpu_floor_live(-1)) >= 0) fprintf(f, "DM_VK_GPU_FLOOR=%d\n", v ? vk_gpu_floor_pct() : 0);
    if ((v = dm_android_fast_cores_live(-1)) >= 0) fprintf(f, "DM_FAST_CORES=%d\n", v);
    if (g_hud_mode >= 0) fprintf(f, "DM_HUD=%s\n", k_hud[g_hud_mode]);
    if (g_hud_see >= 0) fprintf(f, "DM_HUD_TRANSPARENCY=%.2f\n", g_hud_see / 100.0);
    fprintf(f, "DM_PAD_ABXY=%s\n", abxy_live(-1) ? "label" : "position");
    fclose(f);
}
// The menu's other live choices (GameMenu.java LV_*): what 0 the NPU, 1 the GPU clock floor, 2 the fast CPU cores (each 1 on, 0 off; 3 was Fewer plants, taken out on 2026-12-16), 4 the 3D views'
// rows (the ceiling, loader.c dm_render_rows_live; 0: the legacy Dynamic), 5 the most rows taken (read only), 6 the performance overlay (0 off, 1 the frame rate, 2 all of it, 3 horizontal: Gamepad.hudSet draws it, this keeps it for panel.txt),
// 7 the controller's face buttons (0 by position, 1 by label: DM_PAD_ABXY), 8 the overlay's transparency (0 a solid background to 100 none: Hud.java draws it, this keeps it),
// 11 the variable 3D resolution (DM_RENDER_FALLBACK: loader.c dm_render_fallback_live; -1 where there are no levels, as in docked mode).
// v < 0 only reads. -> the choice in effect, or -1 where there is none to make; a choice taken is written to panel.txt with the others
static jint JNICALL n_live(JNIEnv *e, jclass c, jint what, jint v) {
    (void)e; (void)c; int m;
    switch (what) {
    case 0: m = vk_npu_live(v); break;
    case 1: m = vk_gpu_floor_live(v); break;
    case 2: m = dm_android_fast_cores_live(v); break;
    case 4: m = dm_render_rows_live(v); break;
    case 11: m = dm_render_fallback_live(v); break;
    case 5: return dm_render_rows_hi();
    case 6: if (v >= 0 && v <= 3) g_hud_mode = v; m = g_hud_mode; break;
    case 7: m = abxy_live(v); break;
    case 9: m = vk_sgsr_sharp_live(v); break;
    case 10: {   // LV_NPU_PAIR: game (0) with NPU, or a replacement with NPU off. Persist both in one panel_write.
        int vk_upscaler(int set);
        if (v < 0 || v >= (int)(sizeof k_upscalers / sizeof *k_upscalers)) return -1;
        int old = vk_npu_live(-1);
        if (old < 0 || vk_npu_live(v == 0) != (v == 0)) return -1;
        m = vk_upscaler(v);
        if (m != v) { vk_npu_live(old); return -1; }
        break;
    }
    case 8: if (v >= 0 && v <= 100) g_hud_see = v; m = g_hud_see; break;
    default: return -1;
    }
    if (v >= 0 && m == v) panel_write();
    return m;
}
static jint JNICALL n_upscaler(JNIEnv *e, jclass c, jint set) { (void)e; (void)c; int vk_upscaler(int set); int m = vk_upscaler(set); if (set >= 0 && m == set) panel_write(); return m; }
static jint JNICALL n_antialias(JNIEnv *e, jclass c, jint set) { (void)e; (void)c; int vk_antialias(int set); int m = vk_antialias(set); if (set >= 0 && m == set) panel_write(); return m; }
// The menu's frame rate (hle_nvn.c dm_fps_fixed: 0 unlocked, else fps), taken from the next frame on and written to panel.txt as the others; -1 only reads. The
// screen's refresh as the host's pacing counts it (front_screen_refresh_ns, fitted to the vsyncs), in Hz, 0 before it is known: the menu shows the measured refresh independently of the rate choices
static jint JNICALL n_frame_rate(JNIEnv *e, jclass c, jint set) {   // -1: the game is not on the unlocked frame step, where no fixed rate is held
    (void)e; (void)c; int dm_fps_fixed(void), dm_fps_fixed_set(int), dm_fps_unlock_on(void); if (!dm_fps_unlock_on()) return -1;
    int m = set >= 0 ? dm_fps_fixed_set(set) : dm_fps_fixed(); if (set >= 0 && m == set) panel_write(); return m;
}
// Return the requested state immediately. Never touch Vulkan on the UI thread.
static jint JNICALL n_frame_generation(JNIEnv *e, jclass c, jint set) {
    (void)e; (void)c;
    unsigned request=fg_select(&g_fg_request,set);
    if (set==0 || set==1) panel_write();
    return (jint)(request&1u);
}
static jfloat JNICALL n_refresh_hz(JNIEnv *e, jclass c) { (void)e; (void)c; uint64_t r = front_screen_refresh_ns(); return r ? (jfloat)(1e9 / (double)r) : 0; }
static void JNICALL n_upscaler_info(JNIEnv *e, jclass c, jintArray out) {   // the scene's size and the upscaled one (0 before the game's first upscale)
    (void)c; void vk_upscaler_info(uint32_t v[4]); uint32_t v[4]; vk_upscaler_info(v);
    jint j[4] = {(jint)v[0], (jint)v[1], (jint)v[2], (jint)v[3]}; if ((*e)->GetArrayLength(e, out) >= 4) (*e)->SetIntArrayRegion(e, out, 0, 4, j);
}
static void pad_now(uint64_t b) {
    pthread_mutex_lock(&g_in_mu);
    if (!g_usb_pad && !atomic_load(&g_drop_android_pad)) {
        g_pad_now = b;
        memcpy(g_pad_ax, g_axis, sizeof g_pad_ax);
    }
    pthread_mutex_unlock(&g_in_mu);
    publish();
}
static void JNICALL n_usbpad(JNIEnv *e, jclass c, jboolean active, jlong b, jint lx, jint ly, jint rx, jint ry) {
    (void)e; (void)c;
    int prep = atomic_load(&g_state) == ST_PREP;
    pthread_mutex_lock(&g_in_mu);
    uint64_t prev = g_usb_pad ? g_pad_now : 0;
    if (!!active != g_usb_pad) atomic_store(&g_drop_android_pad, 1);
    g_usb_pad = !!active;
    g_pad_now = active ? (uint64_t)b : 0;
    if (active) {
        g_pad_ax[0] = lx; g_pad_ax[1] = ly; g_pad_ax[2] = rx; g_pad_ax[3] = ry;
    } else memset(g_pad_ax, 0, sizeof g_pad_ax);
    if (prep) g_swallow |= g_pad_now;
    pthread_mutex_unlock(&g_in_mu);
    if (active && prep && (prev & ~(uint64_t)b & (DM_BTN_A | DM_BTN_PLUS))) prep_now("a wired button");
    publish();
}
static void JNICALL n_touchpad(JNIEnv *e, jclass c, jlong b, jint lx, jint ly, jint rx, jint ry) {
    (void)e; (void)c; pthread_mutex_lock(&g_in_mu); g_touch_btn = (uint64_t)b; g_touch_ax[0] = lx; g_touch_ax[1] = ly; g_touch_ax[2] = rx; g_touch_ax[3] = ry; pthread_mutex_unlock(&g_in_mu); publish();
    if (atomic_load(&g_state) != ST_GAME) LOG("input (no game): buttons %#llx, left stick %d %d, right stick %d %d", (unsigned long long)b, lx, ly, rx, ry);   // the controls' check without a game
}
static void JNICALL n_gametouch(JNIEnv *e, jclass c, jintArray ids, jfloatArray xs, jfloatArray ys, jint n) {
    (void)c; dm_touch t[16]; if (n > 16) n = 16; if (n < 0) n = 0;
    jint id[16]; jfloat x[16], y[16];
    if (n) { (*e)->GetIntArrayRegion(e, ids, 0, n, id); (*e)->GetFloatArrayRegion(e, xs, 0, n, x); (*e)->GetFloatArrayRegion(e, ys, 0, n, y); }
    for (int i = 0; i < n; i++) t[i] = (dm_touch){(uint32_t)id[i], x[i], y[i]};
    if (atomic_load(&g_state) != ST_GAME) LOG("touch screen (no game): %d finger(s)%s", n, n ? "" : " up");
    dm_touch_set(t, n);
}
static void JNICALL n_shake(JNIEnv *e, jclass c, jboolean on) { (void)e; (void)c; pthread_mutex_lock(&g_in_mu); g_shake_btn = on ? DM_BTN_SHAKE : 0; pthread_mutex_unlock(&g_in_mu); publish(); }
int dm_opmode(void);   // hle_oe.c
static jint JNICALL n_opmode(JNIEnv *e, jclass c) { (void)e; (void)c; return dm_opmode(); }
static jint JNICALL n_layout(JNIEnv *e, jclass c) { (void)e; (void)c; return DM_GAME_PAD_LAYOUT; }
static jstring JNICALL n_env(JNIEnv *e, jclass c, jstring n) { (void)c; const char *u = (*e)->GetStringUTFChars(e, n, NULL); const char *v = u ? getenv(u) : NULL; (*e)->ReleaseStringUTFChars(e, n, u); return v ? (*e)->NewStringUTF(e, v) : NULL; }
static jlong JNICALL n_frames(JNIEnv *e, jclass c) { (void)e; (void)c; return (jlong)atomic_load(&g_frames); }   // the performance overlay's frame rate (Hud.java)
static void JNICALL n_log(JNIEnv *e, jclass c, jstring s) { (void)c; const char *u = (*e)->GetStringUTFChars(e, s, NULL); LOG("%s", u ? u : ""); (*e)->ReleaseStringUTFChars(e, s, u); }
// The Java side from the APK's classes.dex (java/, tools/build_apk.py), through the activity's class loader (a native thread's FindClass sees only the system's)
static void gamepad_start(void) {
    JNIEnv *e = g_env; jobject act = g_app->activity->clazz;
    jobject cl = (*e)->CallObjectMethod(e, act, (*e)->GetMethodID(e, (*e)->GetObjectClass(e, act), "getClassLoader", "()Ljava/lang/ClassLoader;"));
    jstring name = (*e)->NewStringUTF(e, "org.nxnative.android.Gamepad");
    jclass c = cl ? (*e)->CallObjectMethod(e, cl, (*e)->GetMethodID(e, (*e)->FindClass(e, "java/lang/ClassLoader"), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;"), name) : NULL;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionDescribe(e); (*e)->ExceptionClear(e); c = NULL; }
    if (!c) { LOG("[RED] no Java side in the app (classes.dex): no touch controls, no text input"); return; }
    static const JNINativeMethod nm[] = {{"nativeTouchPad", "(JIIII)V", (void *)n_touchpad}, {"nativeGameTouch", "([I[F[FI)V", (void *)n_gametouch},
        {"nativeUsbPad", "(ZJIIII)V", (void *)n_usbpad},
        {"nativeShake", "(Z)V", (void *)n_shake}, {"nativeOpMode", "()I", (void *)n_opmode}, {"nativeDefaultLayout", "()I", (void *)n_layout}, {"nativeLog", "(Ljava/lang/String;)V", (void *)n_log}, {"nativeEnv", "(Ljava/lang/String;)Ljava/lang/String;", (void *)n_env}, {"nativeFrames", "()J", (void *)n_frames},
        {"nativePresented", "()J", (void *)n_presented}, {"nativeSubmissions", "()J", (void *)n_submissions},
        {"nativeScanout", "()J", (void *)n_scanout}, {"nativeEvenPermille", "()I", (void *)n_even_permille},
        {"nativeFgStatus", "([J)I", (void *)n_fg_status},
        {"nativeFrameGeneration", "(I)I", (void *)n_frame_generation},
        {"nativePreparing", "()Z", (void *)n_preparing},
        {"nativeHudWidths", "()J", (void *)n_hud_widths},
        {"nativeHudSet", "(Ljava/nio/ByteBuffer;III)Z", (void *)n_hud_set}, {"nativeFrameTimes", "([F)I", (void *)n_frame_times},
        {"nativeGpuMs", "()F", (void *)n_gpu_ms}, {"nativeNpu", "([F)I", (void *)n_npu}, {"nativePrewarm", "()J", (void *)n_prewarm},
        {"nativeSide", "(Z)V", (void *)n_side}, {"nativeUpscaler", "(I)I", (void *)n_upscaler}, {"nativeUpscalerInfo", "([I)V", (void *)n_upscaler_info},
        {"nativeAntialias", "(I)I", (void *)n_antialias}, {"nativeFrameRate", "(I)I", (void *)n_frame_rate}, {"nativeRefreshHz", "()F", (void *)n_refresh_hz},
        {"nativeWindowRefresh", "(IJ)V", (void *)n_window_refresh},
        {"nativeLive", "(II)I", (void *)n_live}, {"nativePrepTap", "(FF)Z", (void *)n_prep_tap}};
    if ((*e)->RegisterNatives(e, c, nm, sizeof nm / sizeof *nm)) { (*e)->ExceptionClear(e); LOG("[RED] Gamepad natives not registered"); return; }
    g_gp = (*e)->NewGlobalRef(e, c);
    void dm_haptics_android_init(JavaVM *vm, jclass cls, JNIEnv *e); dm_haptics_android_init(g_app->activity->vm, g_gp, e);
    void dm_motion_android_start(JavaVM *vm, JNIEnv *e, jobject activity); dm_motion_android_start(g_app->activity->vm, e, act);   // the phone's gyro (motion_android.c)
    {   // AutoTDP's hands (AutoTdp.java: AYN's root helper, and the marker of what it holds), from the same class loader; autotdp.c decides whether it runs (DM_AUTOTDP)
        jstring an = (*e)->NewStringUTF(e, "org.nxnative.android.AutoTdp");
        jclass ac = (*e)->CallObjectMethod(e, cl, (*e)->GetMethodID(e, (*e)->FindClass(e, "java/lang/ClassLoader"), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;"), an);
        if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); ac = NULL; }
        void dm_autotdp_init(JavaVM *vm, JNIEnv *e, jclass cls, const char *files); dm_autotdp_init(g_app->activity->vm, e, ac ? (*e)->NewGlobalRef(e, ac) : NULL, g_int);
    }
    (*e)->CallStaticVoidMethod(e, g_gp, (*e)->GetStaticMethodID(e, g_gp, "start", "(Landroid/app/Activity;)V"), act);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionDescribe(e); (*e)->ExceptionClear(e); }
}
// The app's version and this game's host's on one line (app_version.h): whether the game runs the runtime the app came with, or a host an older update packed
static void log_app_version(void) {
    JNIEnv *e = g_env; jobject act = g_app->activity->clazz; char app[64] = "";
#define JOK(x) ((x) && !(*e)->ExceptionCheck(e))   // each step only after the one before it gave something and left no exception pending
    jclass ac = (*e)->GetObjectClass(e, act);
    jmethodID m = (*e)->GetMethodID(e, ac, "getPackageManager", "()Landroid/content/pm/PackageManager;");
    jobject pm = JOK(m) ? (*e)->CallObjectMethod(e, act, m) : NULL;
    m = JOK(pm) ? (*e)->GetMethodID(e, ac, "getPackageName", "()Ljava/lang/String;") : NULL;
    jobject pn = JOK(m) ? (*e)->CallObjectMethod(e, act, m) : NULL;
    m = JOK(pn) ? (*e)->GetMethodID(e, (*e)->GetObjectClass(e, pm), "getPackageInfo", "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;") : NULL;
    jobject pi = JOK(m) ? (*e)->CallObjectMethod(e, pm, m, pn, 0) : NULL;
    jfieldID f = JOK(pi) ? (*e)->GetFieldID(e, (*e)->GetObjectClass(e, pi), "versionName", "Ljava/lang/String;") : NULL;
    jstring vn = JOK(f) ? (jstring)(*e)->GetObjectField(e, pi, f) : NULL;
#undef JOK
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); vn = NULL; }
    if (vn) { const char *u = (*e)->GetStringUTFChars(e, vn, NULL); if (u) { snprintf(app, sizeof app, "%s", u); (*e)->ReleaseStringUTFChars(e, vn, u); } }
    const char *dm_build_commit(void); const char *host = dm_build_commit(); int same = host_matches_app(host, app);
    LOG("versions: the app %s, this game's host %s%s", *app ? app : "not recorded", host, same > 0 ? ": one build" : same < 0 ? "" :
        ": a host built from another commit than the app, so the app's runtime fixes reach this game once its host is built again");
}
static void gamepad_reset(void) {   // the app went away: nothing stays held
    if (g_gp) { JNIEnv *e = g_env; (*e)->CallStaticVoidMethod(e, g_gp, (*e)->GetStaticMethodID(e, g_gp, "reset_", "()V")); if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e); }
    g_pad_btn = g_hat = 0; memset(g_axis, 0, sizeof g_axis); pad_now(0);
}
// DM_PAD_ABXY: how a controller's A, B, X and Y keys become the Switch's. position (the default): by where the button sits, as Android names them after an Xbox pad
// (A bottom, B right, X left, Y top), so the Switch's A is the right-hand button. label: A to A and so on, for a controller whose firmware already gives those keys
// Nintendo's labels: a Retroid Pocket G2 in its "Retro" layout sends BUTTON_A from its right button, which position turned into the Switch's B (droidplay-core#247)
// The in-game menu and the launcher's change while the game runs (LiveSettings.java) set it as the game runs (abxy_live, n_live 7): from the next key press
static _Atomic int g_abxy = -1, g_abxy_said;   // 1 by label; each key's mapping said once in the log, again after a change
static int abxy_label(void) { int v = atomic_load(&g_abxy); if (v < 0) { const char *e = getenv("DM_PAD_ABXY"); v = e && !strcmp(e, "label"); atomic_store(&g_abxy, v); } return v; }
static int abxy_live(int v) {   // v 0 / 1 sets it, -1 reads; -> the mapping in effect
    int now = abxy_label();
    if ((v == 0 || v == 1) && v != now) { atomic_store(&g_abxy, v); atomic_store(&g_abxy_said, 0); LOG("controller: face buttons by %s from now on (was by %s)", v ? "label" : "position", now ? "label" : "position"); }
    return abxy_label();
}
static uint64_t face_button(int32_t code) {
    int i = code == AKEYCODE_BUTTON_A ? 0 : code == AKEYCODE_BUTTON_B ? 1 : code == AKEYCODE_BUTTON_X ? 2 : code == AKEYCODE_BUTTON_Y ? 3 : -1;
    if (i < 0) return 0;
    static const uint64_t pos[] = {DM_BTN_B, DM_BTN_A, DM_BTN_Y, DM_BTN_X}, lab[] = {DM_BTN_A, DM_BTN_B, DM_BTN_X, DM_BTN_Y};
    static const char *const name[] = {"BUTTON_A", "BUTTON_B", "BUTTON_X", "BUTTON_Y"}, *const spos[] = {"B", "A", "Y", "X"}, *const slab[] = {"A", "B", "X", "Y"};
    int label = abxy_label(), said = atomic_load(&g_abxy_said);   // each key's mapping said once, so a player's log shows which button became which
    if (!(said >> i & 1)) { atomic_fetch_or(&g_abxy_said, 1 << i); LOG("controller: Android's %s is the Switch's %s (by %s; DM_PAD_ABXY=%s maps by %s)", name[i], label ? slab[i] : spos[i],
                                                  label ? "label" : "position", label ? "position" : "label", label ? "position" : "label"); }
    return label ? lab[i] : pos[i];
}
static uint64_t key_button(int32_t code) {
    uint64_t f = face_button(code); if (f) return f;   // A, B, X and Y: by position or by label (DM_PAD_ABXY)
    switch (code) {
        case AKEYCODE_BUTTON_L1: return DM_BTN_L; case AKEYCODE_BUTTON_R1: return DM_BTN_R; case AKEYCODE_BUTTON_L2: return DM_BTN_ZL; case AKEYCODE_BUTTON_R2: return DM_BTN_ZR;
        case AKEYCODE_BUTTON_THUMBL: return DM_BTN_LS; case AKEYCODE_BUTTON_THUMBR: return DM_BTN_RS; case AKEYCODE_BUTTON_START: return DM_BTN_PLUS; case AKEYCODE_BUTTON_SELECT: return DM_BTN_MINUS;
        case AKEYCODE_DPAD_LEFT: return DM_BTN_LEFT; case AKEYCODE_DPAD_UP: return DM_BTN_UP; case AKEYCODE_DPAD_RIGHT: return DM_BTN_RIGHT; case AKEYCODE_DPAD_DOWN: return DM_BTN_DOWN;
        default: return 0;
    }
}
static int32_t ax(float v) { if (v > -0.12f && v < 0.12f) v = 0; return (int32_t)(v * DM_STICK_MAX); }
// The in-game menu's keys: Back opens it (MK_SIDE), a controller's Mode or Menu key opens and closes it (MK_TOGGLE). Once it is open its own window has the focus and
// takes a controller's keys itself (GameMenu.java); the codes are Gamepad.java's
enum { MK_TOGGLE = 0, MK_SIDE = 7 };
static void menu_key(int k) {
    static jmethodID m; JNIEnv *e = g_env; if (!g_gp) return;
    if (!m) m = (*e)->GetStaticMethodID(e, g_gp, "menuKey", "(I)V");
    if (m) (*e)->CallStaticVoidMethod(e, g_gp, m, (jint)k);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}
static int32_t on_input(struct android_app *app, AInputEvent *ev) {
    if (atomic_exchange(&g_drop_android_pad, 0)) {
        g_pad_btn = g_hat = 0;
        memset(g_axis, 0, sizeof g_axis);
    }
    if (atomic_load(&g_state) == ST_PREP) return prep_input(app, ev);
    if (atomic_load(&g_state) != ST_GAME) return 0;
    int src = AInputEvent_getSource(ev);
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        int32_t code = AKeyEvent_getKeyCode(ev); uint64_t b = key_button(code);
        // a controller's Mode key (its logo or home button, where Android passes it on) and a Menu key open the in-game menu
        if (code == AKEYCODE_BUTTON_MODE || code == AKEYCODE_MENU) {
            if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_DOWN && !AKeyEvent_getRepeatCount(ev)) menu_key(MK_TOGGLE);
            return 1;
        }
        // Back, from a controller (the AYN Odin 3's own Back key: its gamepad's key 0x9e) or the phone (gesture or key), opens the in-game menu. It used to be B from a
        // controller and, from the phone, closed the activity and the game with it, unsaved; the menu's last row leaves now. A controller that sends Back for its B button
        // (some do) opens the menu with it
        if (!b && code == AKEYCODE_BACK) {
            if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_DOWN && !AKeyEvent_getRepeatCount(ev)) menu_key(MK_SIDE);
            return 1;
        }
        if (!b) return 0;
        if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_DOWN) g_pad_btn |= b; else if (AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_UP) g_pad_btn &= ~b;
        g_ctl_used = 1; pad_now(g_pad_btn | g_hat); return 1;
    }
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;
    if (src & AINPUT_SOURCE_JOYSTICK) {
        g_axis[0] = ax(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_X, 0)); g_axis[1] = -ax(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Y, 0));
        // the right stick on Z / RZ (Android's key layouts for known controllers), else on RX / RY (a controller Android has no layout for)
        float zx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Z, 0), zy = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RZ, 0);
        if (!ax(zx) && !ax(zy)) { zx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RX, 0); zy = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RY, 0); }
        g_axis[2] = ax(zx); g_axis[3] = -ax(zy);
        float hx = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_X, 0), hy = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_HAT_Y, 0);
        uint64_t b = g_pad_btn;   // a D-pad that sends keys stays held while a stick moves (its directions are in g_pad_btn); a hat's are added below
        if (hx < -0.5f) b |= DM_BTN_LEFT; if (hx > 0.5f) b |= DM_BTN_RIGHT; if (hy < -0.5f) b |= DM_BTN_UP; if (hy > 0.5f) b |= DM_BTN_DOWN;
        // analog triggers on LTRIGGER / RTRIGGER, or BRAKE / GAS (Xbox controllers over Bluetooth, among others)
        float lt = fmaxf(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_LTRIGGER, 0), AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_BRAKE, 0));
        float rt = fmaxf(AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RTRIGGER, 0), AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_GAS, 0));
        if (lt > 0.5f) b |= DM_BTN_ZL; else if (!(g_pad_btn & DM_BTN_ZL)) b &= ~(uint64_t)DM_BTN_ZL;
        if (rt > 0.5f) b |= DM_BTN_ZR; else if (!(g_pad_btn & DM_BTN_ZR)) b &= ~(uint64_t)DM_BTN_ZR;
        g_hat = b & ~g_pad_btn;   // the hat's directions and the analog triggers, which the next key event's state keeps
        g_ctl_used = 1; pad_now(b); return 1;
    }
    if (src & AINPUT_SOURCE_TOUCHSCREEN) {   // the touch points as fractions of the window (the 16:9 picture once it is drawn)
        if (atomic_load(&g_side)) return 1;
        int act = AMotionEvent_getAction(ev) & AMOTION_EVENT_ACTION_MASK, up = AMotionEvent_getAction(ev) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        size_t n = AMotionEvent_getPointerCount(ev); dm_touch t[16]; int k = 0;
        float w = (float)ANativeWindow_getWidth(g_app->window), h = (float)ANativeWindow_getHeight(g_app->window);
        if (act != AMOTION_EVENT_ACTION_UP && act != AMOTION_EVENT_ACTION_CANCEL)
            for (size_t i = 0; i < n && k < 16; i++) {
                if (act == AMOTION_EVENT_ACTION_POINTER_UP && (int)i == up) continue;
                float x = AMotionEvent_getX(ev, i) / w, y = AMotionEvent_getY(ev, i) / h;
                t[k++] = (dm_touch){(uint32_t)AMotionEvent_getPointerId(ev, i) & 15, x < 0 ? 0 : x > 0.999f ? 0.999f : x, y < 0 ? 0 : y > 0.999f ? 0.999f : y};
            }
        dm_touch_set(t, k); return 1;
    }
    return 0;
}

// ---------- Lifecycle ----------
void dm_autotdp_foreground(int in); void dm_autotdp_end(void);   // autotdp.c
static int g_started;
// A start on a DM_VK_DRIVER driver counts as good (vk_driver.c vk_driver_ok) after 120 presented frames or 30 s of the game, or once the self test's picture check has drawn
// on it, so a crash or hang before then makes the next start skip the driver once. A driver's first start compiles the game's pipelines with the status screen up, for over a
// minute in Brilliant Diamond: that is not a failure, and so a hang in the driver after 30 s counts as good too (the records can't tell the two apart)
static void driver_proven(void) {
    static int done; static uint64_t t0; int st = atomic_load(&g_state);
    if (done) return;
    if (st == ST_PASS && g_demo_frames) { done = 1; vk_driver_ok(); return; }   // (ST_PASS comes once before the picture check too, when the self test passes)
    if (st != ST_GAME && st != ST_PREP) return;   // (a driver compiling the start-up list for 30 s before the game works too)
    if (!t0) t0 = mono_ns();
    if (atomic_load(&g_frames) >= 120 || mono_ns() - t0 >= 30000000000ull) { done = 1; vk_driver_ok(); }
}
extern void dm_guest_workers_pause(int) __attribute__((weak));
extern void dm_guest_producer_tick(void) __attribute__((weak));
static void on_cmd(struct android_app *app, int32_t cmd) {
    int state = atomic_load(&g_state), game = state == ST_GAME;
    // The looper can sleep indefinitely without a surface. Release any
    // temporary affinity even when focus loss does not suspend the game.
    if ((cmd == APP_CMD_TERM_WINDOW || cmd == APP_CMD_PAUSE) && dm_guest_workers_pause)
        dm_guest_workers_pause(-1);
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            status_next = 0;
            ps = (struct present_stats){0};
            // a window that comes back (Home and back to the game) has a new swapchain with nothing in it: the newest frame is shown again, which a game held in the
            // background would not do itself (the picture stayed black until it went on)
            if (app->window) { if (g_started) { vk_window_up(app->window); g_shown = 0; } else vk_window_first(app->window); }
            if (!g_started) { g_started = 1; start_host(); gamepad_start(); }
            break;
        case APP_CMD_TERM_WINDOW: vk_window_down(); break;
        case APP_CMD_GAINED_FOCUS: if (game) dm_focus_set(1); break;
        // The in-game menu's window taking the focus (GameMenu.java) is not the game losing it: the menu is the host's, and the game goes on under it as it did under the
        // side menu, which took no focus. Ocarina of Time asks for focus notifications (oe::SetFocusHandlingMode 2), so it would be told it lost the focus at every opening
        case APP_CMD_LOST_FOCUS: gamepad_reset(); if (game && !atomic_load(&g_side)) dm_focus_set(2); break;
        // AutoTDP (autotdp.c) gives the device its own clocks back before anything else: the activity's onPause waits for this, at most 1.5 s
        case APP_CMD_PAUSE:
            hitch=(struct front_window){0};
            dm_autotdp_foreground(0);
            atomic_store(&g_bg, 1);
            if (game) dm_focus_set(3);
            // Also hold the clock if the prep worker starts the game while we are away.
            if (game || state == ST_PREP) hold_sync();
            fg_reset();
            { void vk_gpu_turbo_off(void); vk_gpu_turbo_off(); }
            vkb_pipeline_cache_save();
            if (game) { void dm_slow_flush(void); dm_slow_flush(); }
            break;
        case APP_CMD_RESUME:
            hitch=(struct front_window){0};
            mid_stats=(struct mid_stats){0};
            status_next=0; ps=(struct present_stats){0}; scan=(struct display_samples){.since=mono_ns()};
            reports=(fg_tracker){0};
            fg_reset();
            if (game && g_fg_relock && (atomic_load(&g_fg_active)&1u))
                fg_relock_display(scan.since);
            g_ft_last=0; atomic_store(&g_ft_n,0); atomic_store(&g_bg, 0);
            dm_autotdp_foreground(1);
            if (game || state == ST_PREP) hold_sync();
            if (game) dm_focus_set(1);
            break;
        case APP_CMD_STOP: dm_autotdp_foreground(0); break;
        default: break;
    }
}

void android_main(struct android_app *app) {
    g_app = app;
    snprintf(g_ext, sizeof g_ext, "%s", app->activity->externalDataPath ? app->activity->externalDataPath : app->activity->internalDataPath);
    snprintf(g_int, sizeof g_int, "%s", app->activity->internalDataPath);
    snprintf(g_game, sizeof g_game, "%s/games/%s", g_ext, DM_GAME_ID);
    mkdirs(g_ext); mkdirs(g_int);
    char lp[620]; snprintf(lp, sizeof lp, "%s/log.txt", g_ext); int kept = keep_prev(lp);   // the previous start's log (prev_file.h), before log_reader truncates it
    log_start();
    LOG("Ocarina Android: %s (%s), files %s, internal %s", DM_GAME_NAME, DM_GAME_ID, g_game, g_int);   // a log's first line
    // panel.txt: what the in-game menu last chose (n_upscaler), which the launcher's settings screen takes into its own and removes (Launcher.java mergePanel)
    env_file(g_ext, "env.txt", 1); env_file(g_game, "panel.txt", 0); env_file(g_game, "launcher.txt", 0); env_profile(); env_file(g_game, "defaults.txt", 0);
    LOG("[perf] scene_lab mode=%c profile=%s",lab_mode(),lab_profile());
    LOG("[perf] scene_options mode=%c prewarm=%d render_sync=%d textures=%d",
        lab_mode(),lab_prewarm_v2(),lab_render_v2(),lab_textures_v2());
    const char *initial_fg=getenv("DM_VK_FG");
    unsigned enabled=initial_fg && !strcmp(initial_fg,"1");
    atomic_store(&g_fg_request,enabled);
    atomic_store(&g_fg_active,enabled);
    const char *wait_fg=getenv("DM_VK_FG_WAIT");
    mid_wait_enabled=!(wait_fg && *wait_fg=='0');
    const char *adaptive_fg=getenv("DM_VK_FG_ADAPTIVE");
    g_fg_adaptive=adaptive_fg && !strcmp(adaptive_fg,"1");
    const char *guard_fg=getenv("DM_VK_FG_GUARD"), *relock_fg=getenv("DM_VK_FG_RELOCK");
    g_fg_guard=!getenv("DM_VK_SAFE") && (!guard_fg || strcmp(guard_fg,"0"));
    g_fg_relock=!getenv("DM_VK_SAFE") && (!relock_fg || strcmp(relock_fg,"0"));
    const char *spacing_fg=getenv("DM_VK_FG_SPACING");
    g_fg_spacing=g_fg_guard && (!spacing_fg || strcmp(spacing_fg,"0"));
    const char *margin_fg=getenv("DM_VK_FG_MARGIN");
    g_fg_margin=g_fg_spacing && (!margin_fg || strcmp(margin_fg,"0"));
    const char *slack_fg=getenv("DM_VK_FG_SLACK");
    g_fg_slack=g_fg_margin && (!slack_fg || strcmp(slack_fg,"0"));
    const char *phase_fg=getenv("DM_VK_FG_PHASE");
    g_fg_phase=g_fg_slack && (!phase_fg || strcmp(phase_fg,"0"));
    const char *trial_fg=getenv("DM_VK_FG_TRIAL");
    g_fg_trial=g_fg_adaptive && g_fg_phase && (!trial_fg || strcmp(trial_fg,"0"));
    const char *match_fg=getenv("DM_VK_FG_MATCH");
    g_fg_match=g_fg_trial && (!match_fg || strcmp(match_fg,"0"));
    const char *fast_fg=getenv("DM_VK_FG_RECOVER");
    g_fg_recover=!getenv("DM_VK_SAFE") && (!fast_fg || strcmp(fast_fg,"0"));
    const char *relax_fg=getenv("DM_VK_FG_HOLD_RELAX");
    g_fg_hold_relax=!getenv("DM_VK_SAFE") && (!relax_fg || strcmp(relax_fg,"0"));
    if (!g_fg_hold_relax) LOG("[fg] DM_VK_FG_HOLD_RELAX=0: an adaptive hold resumes on the stricter recovery test, uncapped, as before 1.9.8");
    const char *credit_fg=getenv("DM_VK_FG_CREDIT");
    g_fg_credit=g_fg_match && g_fg_recover && (!credit_fg || strcmp(credit_fg,"0"));
    const char *headroom_fg=getenv("DM_VK_FG_HEADROOM");
    g_fg_headroom=g_fg_match && (!headroom_fg || strcmp(headroom_fg,"0"));
    const char *borrow=getenv("DM_VK_PACE_BORROW");
    int pace_borrow=!getenv("DM_VK_SAFE") && (!borrow || strcmp(borrow,"0"));
    const char *borrow_lease=getenv("DM_VK_PACE_BORROW_LEASE");
    g_pb_lease_span=borrow_lease && !strcmp(borrow_lease,"3") ? 3 : borrow_lease && !strcmp(borrow_lease,"4") ? 4 : 0;
    if (g_pb_lease_span) LOG("[front] DM_VK_PACE_BORROW_LEASE=%d: a pace-borrow lease needs two lates in %d originals, as before 1.9.11",g_pb_lease_span,g_pb_lease_span);
    else if (borrow_lease && strcmp(borrow_lease,"1")) LOG("[RED] DM_VK_PACE_BORROW_LEASE=%s: must be 1, 3 or 4; one late original earns a lease",borrow_lease);
    const char *borrow_backoff=getenv("DM_VK_PACE_BORROW_BACKOFF");
    g_pb_legacy_backoff=borrow_backoff && !strcmp(borrow_backoff,"1");
    if (g_pb_legacy_backoff) LOG("[front] DM_VK_PACE_BORROW_BACKOFF=1: a pace-borrow trial that expires backs off and guarded stops it, as before 1.9.12");
    const char *borrow_ms=getenv("DM_VK_PACE_BORROW_MS");
    double borrow_cap_ms=borrow_ms ? atof(borrow_ms) : 3.0;
    if (!(borrow_cap_ms>0)) pace_borrow=0;
    if (borrow_cap_ms>3.0) borrow_cap_ms=3.0;   // the cap only lowers
    atomic_store(&g_pace_borrow_cap_ns,(uint64_t)(borrow_cap_ms*1e6));
    atomic_store(&g_pace_borrow_on,pace_borrow);
    if (!pace_borrow) LOG("[front] DM_VK_PACE_BORROW=0: the replay's pace sleep is never shortened for a late original");
    else if (borrow_ms) LOG("[front] DM_VK_PACE_BORROW_MS=%.2f: the pace borrow caps at %.2f ms",borrow_cap_ms,borrow_cap_ms);
    const char *odd_fg=getenv("DM_VK_FG_ODD_GRID"), *rebase_fg=getenv("DM_VK_FG_REBASE");
    g_fg_odd_grid=!getenv("DM_VK_SAFE") && odd_fg && !strcmp(odd_fg,"1");
    g_fg_rebase=g_fg_odd_grid && rebase_fg && !strcmp(rebase_fg,"1");
    const char *quality_fg=getenv("DM_VK_FG_QUALITY");
    g_fg_quality=!getenv("DM_VK_SAFE") && quality_fg && !strcmp(quality_fg,"1");
    if (g_fg_quality) LOG("[fg] DM_VK_FG_QUALITY=1: generation pauses while scanout gaps stay uneven (not measured on a device yet)");
    if (g_fg_odd_grid) LOG("[fg] DM_VK_FG_ODD_GRID=1: an odd-slot pair's midpoint is snapped to the display grid, its original two refreshes after it%s (not measured on a device yet)",
                           g_fg_rebase ? ", late pairs rebased forward (DM_VK_FG_REBASE=1)" : "");
    LOG("[fg] enabled=%u mode=motion2x adaptive=%d",enabled,g_fg_adaptive);
    {   // and its dumps, before the host opens them: the frame table, and each audio output's PCM (<file>, <file>.<N>)
        kept += keep_prev(getenv("DM_NVN_TSV")); const char *ad = getenv("DM_AUDIO_DUMP");
        if (ad && *ad) { kept += keep_prev(ad); for (int i = 1; i < 8; i++) { char p[1024]; snprintf(p, sizeof p, "%s.%d", ad, i); kept += keep_prev(p); } }
        if (kept) LOG("the previous start's log and dumps: %d file%s kept beside the new ones, with .prev before the extension (log.prev.txt)", kept, kept == 1 ? "" : "s");
    }
    vk_driver_dirs(g_ext, g_int);   // DM_VK_DRIVER: a driver beside env.txt, run from a copy in the internal files
    vk_driver_game(g_game, DM_GAME_ID);   // and its start records: games/<title ID>/vk_driver_result.txt
    vk_start_game(g_game);   // and vk_start.txt, whatever driver runs
    (*app->activity->vm)->AttachCurrentThread(app->activity->vm, &g_env, NULL);
    log_app_version();
    app->onAppCmd = on_cmd; app->onInputEvent = on_input;
    // The screen stays on while the game's window is up, as the launcher's does: Android counts only its own input events as activity, so a cutscene, a game
    // played with a controller the system does not see, or a run driven by DM_KEYS (input the host feeds the game itself) let it turn off at the screen timeout
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON, 0);
    for (;;) {
        int events; struct android_poll_source *src;
        int game = atomic_load(&g_state) == ST_GAME || atomic_load(&g_state) == ST_DEMO;
        while (ALooper_pollOnce(g_sc ? (game && !g_submit_broken ? fg_timeout() : 100) : -1, NULL, &events, (void **)&src) >= 0) {
            if (src) src->process(app, src);
            if (app->destroyRequested) { dm_autotdp_end(); vk_window_down(); (*app->activity->vm)->DetachCurrentThread(app->activity->vm); _exit(0); }
            if (g_sc) break;
        }
        int rendering = game && g_sc && !g_submit_broken;
        if (rendering && !atomic_load(&g_bg) && dm_guest_producer_tick)
            dm_guest_producer_tick();
        if (!g_submit_broken && !frame_draw()) status_draw();
        if (rendering && (!g_sc || g_submit_broken) && dm_guest_workers_pause)
            dm_guest_workers_pause(-1);
        driver_proven(); vk_start_tick();
    }
}
