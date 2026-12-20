/* pilot_dcal.so: Pilot module (A6700).
 * On boot: read SD module-dir dcal.bin (fallback: embedded profile), install the
 * v05 CP engine (67 hooks + blob), write DCL2 to CP. A watchdog thread watches
 * CP site 0xBA3140; if CP restarts (e.g. after sleep/wake) and the hooks are gone,
 * it reinstalls the engine and DCL2.
 * Built freestanding AArch64 (-nostdlib); dlsym only used for pthread_create.
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long usize;
typedef int s32;

#include "v05_module_tables.h"
#include "v05_embed_dcl.h"

struct PilotCpMemApiLocal {
    u32 struct_size, reserved;
    int (*read)(u64, void *, usize);
    int (*write)(u64, const void *, usize);
    int (*patch)(u64, const void *, const void *, usize);
    void *write_async; void *patch_async; void *probe_uipc;
};
struct PilotModuleLogApiLocal {
    void *context;
    int (*print)(const struct PilotModuleLogApiLocal *, const char *);
};
struct PilotFileApiLocal {
    u32 struct_size; void *context;
    int (*read)(const struct PilotFileApiLocal *, const char *, char *, usize);
    int (*write)(const struct PilotFileApiLocal *, const char *, const char *);
    int (*append)(const struct PilotFileApiLocal *, const char *, const char *);
    int (*read_bytes)(const struct PilotFileApiLocal *, const char *, void *, usize, usize *);
    int (*write_bytes)(const struct PilotFileApiLocal *, const char *, const void *, usize);
    int (*append_bytes)(const struct PilotFileApiLocal *, const char *, const void *, usize);
};
struct PilotApiLocal {
    u32 abi_version, struct_size, feature_flags, reserved;
    void *time_utc; void *memory_read; void *memory_patch; void *get_module_dir;
    const struct PilotFileApiLocal *file; const void *log;
    const struct PilotModuleLogApiLocal *mlog;
    const struct PilotCpMemApiLocal *cp_mem;
    const char *version_string;
};

/* Mirror of modules/menu_ui/pilot_ui_registry.h PilotUiOption (same layout). */
typedef struct PilotUiOptionLocal PilotUiOptionLocal;
struct PilotUiOptionLocal {
    const char *label;
    int kind;                 /* 0 = BOOL, 1 = ENUM, 2 = ACTION, 3 = SUBMENU */
    int value;
    union { const char *const *choices; PilotUiOptionLocal *sub_options; };
    usize choice_count;
    const char *action_text;
    void (*on_change)(PilotUiOptionLocal *opt, void *user);
    void *user;
};

extern void *dlsym(void *, const char *);

static const struct PilotApiLocal *g_api;
static u8 g_dcl[712];
static u32 g_use_sd;
static u32 g_gamma_idx;

static u32 rd32le(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void wr32le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u32 dcal_crc32(const u8 *p, u32 n)
{
    u32 c = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; ++i) {
        c ^= (u32)p[i];
        for (u32 k = 0; k < 8u; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void logmsg(const struct PilotApiLocal *api, const char *s);
static const char g_opt_label[] = "屏幕校色 (LCD)";
static PilotUiOptionLocal g_opt;

#include "visual_tables.h"

static int kick_install(const struct PilotCpMemApiLocal *cp);
static void kick_arm(const struct PilotCpMemApiLocal *cp);

/* ---- V10: 目视校准 (visual calibration), 8 params -30..+30, ZVE10-Plugin style ---- */
#define VIS_N 8
#define VIS_SUB_N 11
static int g_vis[VIS_N];
static int g_win_base[VIS_N];
static const char *g_win_choices[VIS_N][16];
static PilotUiOptionLocal g_vis_sub[VIS_SUB_N];
static PilotUiOptionLocal g_vis_menu[2];   /* [0] = BOOL master, [1] = SUBMENU 目视校准 */

static void wr16le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static int vis_round(double x) { return (int)(x + (x >= 0.0 ? 0.5 : -0.5)); }
static int vis_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void vis_build_profile(void)
{
    int T = g_vis[0], Ti = g_vis[1], S = g_vis[2], C = g_vis[3];
    int G = g_vis[4], R = g_vis[5], Gc = g_vis[6], B = g_vis[7];
    double wr = (1.0 + R * 0.004) * (1.0 + T * 0.003) * (1.0 + Ti * 0.0015);
    double wg = (1.0 + Gc * 0.004) * (1.0 - Ti * 0.003);
    double wb = (1.0 + B * 0.004) * (1.0 - T * 0.003) * (1.0 + Ti * 0.0015);
    double w[3] = {wr, wg, wb};
    wr32le(g_dcl + 32, 0x1Bu);   /* ENABLE|MTX2|GAMMA_SCALE|GAIN */
    for (int i = 0; i < 3; ++i) wr16le(g_dcl + 36 + 2 * i, 256u);  /* gain identity (folded into mtx) */
    {
        const short *m = kVisSatMtx[S + 30];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                int v = vis_clamp(vis_round((double)m[r * 3 + c] * w[r]), -1024, 1023);
                wr16le(g_dcl + 42 + 2 * (r * 3 + c), (u32)(u16)v);
            }
        }
    }
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < 49; ++i) {
            u32 v = ((u32)kVisGamma[G + 30][i] * (u32)kVisContrast[C + 30][i] + 512u) >> 10u;
            if (v < 64u) v = 64u;
            if (v > 2047u) v = 2047u;
            wr16le(g_dcl + 60 + 2 * (c * 49 + i), v);
        }
    }
    wr32le(g_dcl + 12, dcal_crc32(g_dcl + 16, 696u));
}

static void vis_cfg_save(void)
{
    if (!g_api || !g_api->file || !g_api->file->write) return;
    char buf[160]; int n = 0;
    buf[n++] = 'p'; buf[n++] = '=';
    for (int i = 0; i < VIS_N; ++i) {
        int v = g_vis[i];
        if (i) buf[n++] = ',';
        if (v < 0) { buf[n++] = '-'; v = -v; }
        if (v >= 10) buf[n++] = (char)('0' + v / 10);
        buf[n++] = (char)('0' + v % 10);
    }
    buf[n++] = '\n'; buf[n] = 0;
    g_api->file->write(g_api->file, "visual.cfg", buf);
}

static void vis_cfg_load(void)
{
    for (int i = 0; i < VIS_N; ++i) g_vis[i] = 0;
    if (!g_api || !g_api->file || !g_api->file->read) return;
    char buf[160];
    if (g_api->file->read(g_api->file, "visual.cfg", buf, sizeof(buf)) != 0) return;
    int i = 0;
    while (i < 150 && buf[i] && !(buf[i] == 'p' && buf[i + 1] == '=')) ++i;
    if (i >= 150) return;
    i += 2;
    for (int k = 0; k < VIS_N; ++k) {
        int neg = 0, val = 0;
        while (buf[i] == ' ' || buf[i] == ',') ++i;
        if (buf[i] == '-') { neg = 1; ++i; }
        while (buf[i] >= '0' && buf[i] <= '9') { val = val * 10 + (buf[i] - '0'); ++i; }
        g_vis[k] = vis_clamp(neg ? -val : val, -30, 30);
    }
}

static void vis_apply(int enable)
{
    if (!g_api || !g_api->cp_mem) return;
    if (enable) {
        wr32le(g_dcl + 16, 1u);
        g_vis_menu[0].value = 1;
        g_vis_sub[10].value = 0;   /* compare-original off after a normal apply */
        vis_build_profile();
    }
    if (g_api->file && g_api->file->write_bytes)
        (void)g_api->file->write_bytes(g_api->file, "dcal.bin", g_dcl, 712u);
    vis_cfg_save();
    int rc = g_api->cp_mem->write(0x01ACD400ull, g_dcl, 712u);
    if (rc == 0) {
        u32 one = 1u;
        (void)g_api->cp_mem->write(0x0229A890ull, &one, 4u);
        kick_arm(g_api->cp_mem);
        logmsg(g_api, "pilot_dcal: visual profile applied");
    } else {
        logmsg(g_api, "pilot_dcal: visual CP write failed");
    }
}

static void vis_rebuild_window(int idx)
{
    int cur = g_vis[idx];
    int base = cur - 8;
    if (base < -30) base = -30;
    if (base > 15) base = 15;
    g_win_base[idx] = base;
    for (int i = 0; i < 16; ++i) g_win_choices[idx][i] = kVisValChoices[base + 30 + i];
    g_vis_sub[idx].choices = g_win_choices[idx];
    g_vis_sub[idx].choice_count = 16u;
    g_vis_sub[idx].value = cur - base;
}

static void vis_rebuild_all_windows(void)
{
    for (int i = 0; i < VIS_N; ++i) vis_rebuild_window(i);
}

static void vis_sync_sub_values(void)
{
    vis_rebuild_all_windows();
    g_vis_sub[8].value = 0;   /* preset -> custom unless re-selected */
}

static void on_vis_param(PilotUiOptionLocal *opt, void *user)
{
    int idx = (int)(long)user;
    if (idx < 0 || idx >= VIS_N) return;
    g_vis[idx] = vis_clamp(g_win_base[idx] + (int)opt->value, -30, 30);
    vis_sync_sub_values();
    vis_apply(1);
}

static void on_vis_preset(PilotUiOptionLocal *opt, void *user)
{
    (void)user;
    int p = vis_clamp(opt->value, 0, 5);
    for (int i = 0; i < VIS_N; ++i) g_vis[i] = kVisPresets[p][i];
    vis_rebuild_all_windows();
    vis_apply(1);
    logmsg(g_api, "pilot_dcal: visual preset selected");
}

static void on_vis_reset(PilotUiOptionLocal *opt, void *user)
{
    (void)opt; (void)user;
    for (int i = 0; i < VIS_N; ++i) g_vis[i] = 0;
    vis_sync_sub_values();
    vis_apply(1);
    logmsg(g_api, "pilot_dcal: visual params reset");
}

static void on_vis_compare(PilotUiOptionLocal *opt, void *user)
{
    (void)user;
    if (!g_api || !g_api->cp_mem) return;
    u8 tmp[712];
    for (int i = 0; i < 712; ++i) tmp[i] = g_dcl[i];
    if (opt->value) {   /* show original: write master=0 copy, keep g_dcl untouched */
        wr32le(tmp + 16, 0u);
        wr32le(tmp + 12, dcal_crc32(tmp + 16, 696u));
    }
    int rc = g_api->cp_mem->write(0x01ACD400ull, tmp, 712u);
    if (rc == 0) {
        u32 one = 1u;
        (void)g_api->cp_mem->write(0x0229A890ull, &one, 4u);
        kick_arm(g_api->cp_mem);
        logmsg(g_api, opt->value ? "pilot_dcal: compare original ON" : "pilot_dcal: compare original OFF");
    }
}

static void vis_init_options(void)
{
    static const char *const names[VIS_N] = {"色温", "色调", "饱和", "对比", "伽马", "红", "绿", "蓝"};
    for (int i = 0; i < VIS_N; ++i) {
        PilotUiOptionLocal *o = &g_vis_sub[i];
        o->label = names[i]; o->kind = 1; o->value = 0;
        o->choices = g_win_choices[i]; o->choice_count = 16u;
        o->action_text = (const char *)0;
        o->on_change = on_vis_param; o->user = (void *)(long)i;
    }
    g_vis_sub[8].label = "预设"; g_vis_sub[8].kind = 1; g_vis_sub[8].value = 0;
    g_vis_sub[8].choices = kVisPresetNames; g_vis_sub[8].choice_count = 6u;
    g_vis_sub[8].action_text = (const char *)0; g_vis_sub[8].on_change = on_vis_preset; g_vis_sub[8].user = (void *)0;
    g_vis_sub[9].label = "重置全部"; g_vis_sub[9].kind = 2; g_vis_sub[9].value = 0;
    g_vis_sub[9].choices = (const char *const *)0; g_vis_sub[9].choice_count = 0u;
    g_vis_sub[9].action_text = "重置"; g_vis_sub[9].on_change = on_vis_reset; g_vis_sub[9].user = (void *)0;
    g_vis_sub[10].label = "对比原色 (临时)"; g_vis_sub[10].kind = 0; g_vis_sub[10].value = 0;
    g_vis_sub[10].choices = (const char *const *)0; g_vis_sub[10].choice_count = 0u;
    g_vis_sub[10].action_text = (const char *)0; g_vis_sub[10].on_change = on_vis_compare; g_vis_sub[10].user = (void *)0;
    g_vis_menu[1].label = "目视校准"; g_vis_menu[1].kind = 3; g_vis_menu[1].value = 0;
    g_vis_menu[1].sub_options = g_vis_sub; g_vis_menu[1].choice_count = VIS_SUB_N;
    g_vis_menu[1].action_text = (const char *)0; g_vis_menu[1].on_change = (void (*)(PilotUiOptionLocal *, void *))0;
    g_vis_menu[1].user = (void *)0;
}

static void on_calibration_toggle(PilotUiOptionLocal *opt, void *user)
{
    (void)user;
    if (!opt || !g_api || !g_api->cp_mem) return;
    u32 en = opt->value ? 1u : 0u;
    wr32le(g_dcl + 16, en);
    u32 crc = dcal_crc32(g_dcl + 16, 696u);
    wr32le(g_dcl + 12, crc);
    if (g_api->file && g_api->file->write_bytes) {
        int frc = g_api->file->write_bytes(g_api->file, "dcal.bin", g_dcl, 712u);
        logmsg(g_api, frc == 0 ? "pilot_dcal: menu toggle persisted to SD"
                               : "pilot_dcal: menu toggle SD persist failed");
    }
    int rc = g_api->cp_mem->write(0x01ACD400ull, g_dcl, 712u);
    if (rc == 0) {
        u32 one = 1u;
        (void)g_api->cp_mem->write(0x0229A890ull, &one, 4u);
        kick_arm(g_api->cp_mem);
        logmsg(g_api, en ? "pilot_dcal: menu toggle ENABLE (effective on next display apply)"
                         : "pilot_dcal: menu toggle DISABLE (effective on next display apply)");
    } else {
        logmsg(g_api, "pilot_dcal: menu toggle CP write failed");
    }
}

static void logmsg(const struct PilotApiLocal *api, const char *s)
{
    if (api && api->mlog && api->mlog->print) api->mlog->print(api->mlog, s);
}
static int eq4(const u8 *a, const u8 *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

/* ---- V11: CP Thumb trampoline V7: CP-store dirty=1 then direct 0xBC64FE(0) ---- */
#define KICK_TRAMP_VA 0x00597300ull
#define KICK_DATA_VA  0x005973c0ull
#define KICK_SITE_VA  0x004a7e7aull
static const u8 kKickOrig[4] = {0x2d,0xf1,0x8a,0xee};
static const u8 kKickNew[4]  = {0xef,0xf0,0x41,0xba};
static const u8 kKickTramp[208] = {
  0x2d,0xe9,0x3f,0x50,0x13,0xee,0x10,0x4f,0x4f,0xf0,0xff,0x35,0x03,0xee,0x10,0x5f,
  0xbf,0xf3,0x6f,0x8f,0xdf,0xf8,0x80,0xc0,0xdc,0xf8,0x04,0x00,0x01,0x30,0xcc,0xf8,
  0x04,0x00,0xdc,0xf8,0x00,0x00,0x40,0xb3,0x00,0x20,0xcc,0xf8,0x00,0x00,0xdc,0xf8,
  0x08,0x00,0x01,0x30,0xcc,0xf8,0x08,0x00,0x60,0x46,0x07,0xee,0x3a,0x0f,0x03,0xee,
  0x10,0x4f,0xbf,0xf3,0x6f,0x8f,0xdf,0xf8,0x54,0x00,0x01,0x21,0x01,0x60,0x00,0x20,
  0x2f,0xf2,0xd5,0xf0,0x13,0xee,0x10,0x4f,0x4f,0xf0,0xff,0x35,0x03,0xee,0x10,0x5f,
  0xbf,0xf3,0x6f,0x8f,0xdf,0xf8,0x30,0xc0,0xcc,0xf8,0x0c,0x00,0x07,0xee,0x3a,0xcf,
  0x03,0xee,0x10,0x4f,0xbf,0xf3,0x6f,0x8f,0x06,0xe0,0x60,0x46,0x07,0xee,0x3a,0x0f,
  0x03,0xee,0x10,0x4f,0xbf,0xf3,0x6f,0x8f,0xbd,0xe8,0x3f,0x50,0xdf,0xf8,0x10,0xc0,
  0xe0,0x47,0xdf,0xf8,0x10,0xe0,0x70,0x47,0xc0,0x73,0x59,0x00,0x90,0xa8,0x29,0x02,
  0x90,0x5b,0x5d,0x00,0x7f,0x7e,0x4a,0x00,0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,
  0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,0x00,0xbf,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};

static int kick_install(const struct PilotCpMemApiLocal *cp)
{
    u8 cur[4];
    if (cp->read(KICK_SITE_VA, cur, 4u) != 0) return 0;
    if (eq4(cur, kKickNew)) return 1;
    if (!eq4(cur, kKickOrig)) return -1;
    if (cp->write(KICK_TRAMP_VA, kKickTramp, 208u) != 0) return 0;
    { u8 rb[208]; if (cp->read(KICK_TRAMP_VA, rb, 208u) != 0) return 0;
      for (u32 i = 0; i < 208u; ++i) if (rb[i] != kKickTramp[i]) return 0; }
    if (cp->patch(KICK_SITE_VA, kKickOrig, kKickNew, 4u) != 0) return 0;
    { u8 a[4]; if (cp->read(KICK_SITE_VA, a, 4u) != 0 || !eq4(a, kKickNew)) return 0; }
    return 1;
}

static void kick_arm(const struct PilotCpMemApiLocal *cp)
{
    u32 one = 1u;
    if (!cp || !cp->write) return;
    /* code-range write -> UIPC v4 message -> handler return -> trampoline -> 0xBCC5D8(0x48,0x100).
     * rc may be -5 because the trampoline mutates the line after the write; ignore it. */
    (void)cp->write(KICK_DATA_VA, &one, 4u);
}
static void sleep_ms(u32 ms)
{
    struct { long s; long ns; } ts;
    ts.s = (long)(ms / 1000u);
    ts.ns = (long)((ms % 1000u) * 1000000u);
    register long x0 __asm__("x0") = 101;   /* __NR_nanosleep */
    register long x1 __asm__("x1") = (long)&ts;
    register long x8 __asm__("x8") = 101;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x8) : "memory", "cc");
}

/* Install engine if hooks absent/original; writes blob, config, patches sites.
 * Returns 1 on verified success, 0 otherwise. */
static int install_engine(const struct PilotApiLocal *api)
{
    const struct PilotCpMemApiLocal *cp = api->cp_mem;
    if (!cp || !cp->read || !cp->write || !cp->patch) return 0;
    u8 probe[4];
    int rc = -1;
    for (u32 i = 0; i < 120u; ++i) {
        rc = cp->read(0x00BA3140ull, probe, 4u);
        if (rc == 0) break;
        sleep_ms(50u);
    }
    if (rc != 0) { logmsg(api, "pilot_dcal: cp_mem not ready"); return 0; }

    u32 need = 0, already = 0, bad = 0;
    for (u32 i = 0; i < HOOK_COUNT; ++i) {
        u8 cur[4];
        if (cp->read((u64)kHooks[i].site, cur, 4u) != 0) { bad++; continue; }
        if (eq4(cur, kHooks[i].orig)) need++;
        else if (eq4(cur, kHooks[i].branch)) already++;
        else bad++;
    }
    if (bad != 0u) { logmsg(api, "pilot_dcal: site conflict; nothing changed"); return 0; }
    if (need != 0u) {
        rc = cp->write((u64)TRACE_BLOB_VA, kTraceBlob, TRACE_BLOB_SIZE);
        if (rc != 0) { logmsg(api, "pilot_dcal: blob write failed"); return 0; }
    }
    u32 zeros[4] = {0u, 0u, 0u, 0u};
    (void)cp->write((u64)TRACE_VA + 4592ull, &zeros[0], 4u);
    (void)cp->write(0x01ACD3C0ull, zeros, 16u);
    rc = cp->write(0x01ACD400ull, g_dcl, 712u);
    if (rc != 0) { logmsg(api, "pilot_dcal: DCL write failed"); return 0; }

    u32 failed = 0;
    for (u32 i = 0; i < HOOK_COUNT; ++i) {
        u8 cur[4];
        if (cp->read((u64)kHooks[i].site, cur, 4u) != 0) { failed++; continue; }
        if (eq4(cur, kHooks[i].branch)) continue;
        if (!eq4(cur, kHooks[i].orig)) { failed++; continue; }
        if (cp->patch((u64)kHooks[i].site, kHooks[i].orig, kHooks[i].branch, 4u) != 0) failed++;
    }
    u32 ok = 0;
    for (u32 i = 0; i < HOOK_COUNT; ++i) {
        u8 cur[4];
        if (cp->read((u64)kHooks[i].site, cur, 4u) == 0 && eq4(cur, kHooks[i].branch)) ok++;
    }
    if (failed != 0u || ok != HOOK_COUNT) { logmsg(api, "pilot_dcal: hook verify/incomplete"); return 0; }
    int krc = kick_install(cp);
    logmsg(api, krc == 1 ? "pilot_dcal: kick trampoline installed"
                         : (krc < 0 ? "pilot_dcal: kick site conflict" : "pilot_dcal: kick trampoline failed"));
    /* Ask the display worker to apply output 0 (LCD): its dirty flag lives at
     * 0x0229A7D0 + 0xE8*0 + 0xC0; 0xBC64FE consumes it and calls 0x54CAC8(0). */
    u32 one = 1u;
    int wrc = cp->write(0x0229A890ull, &one, 4u);
    logmsg(api, wrc == 0 ? "pilot_dcal: dirty flag posted" : "pilot_dcal: dirty flag write failed");
    if (krc == 1) { kick_arm(cp); logmsg(api, "pilot_dcal: boot/wake auto-apply kicked"); }
    logmsg(api, g_use_sd ? "pilot_dcal: v05 installed and DCL2 written (SD dcal.bin)"
                          : "pilot_dcal: v05 installed and DCL2 written (embedded)");
    return 1;
}

static void *dcal_watchdog(void *arg)
{
    (void)arg;
    for (;;) {
        sleep_ms(400u);
        if (!g_api || !g_api->cp_mem) continue;
        const struct PilotCpMemApiLocal *cp = g_api->cp_mem;
        u8 cur[4];
        if (cp->read((u64)kHooks[g_gamma_idx].site, cur, 4u) != 0) continue;
        if (eq4(cur, kHooks[g_gamma_idx].orig)) {
            logmsg(g_api, "pilot_dcal: CP hooks missing; reinstalling");
            int ok = install_engine(g_api);
            logmsg(g_api, ok ? "pilot_dcal: reinstall OK" : "pilot_dcal: reinstall FAILED");
        }
    }
    return (void *)0;
}

typedef int (*pthread_create_fn)(unsigned long *, const void *, void *(*)(void *), void *);

__attribute__((visibility("default")))
int pilot_module_init(const struct PilotApiLocal *api)
{
    if (!api) return 0;
    g_api = api;
    const struct PilotCpMemApiLocal *cp = api->cp_mem;
    if (!cp || !cp->read || !cp->write || !cp->patch) {
        logmsg(api, "pilot_dcal: no cp_mem");
        return 0;
    }
    for (u32 i = 0; i < HOOK_COUNT; ++i) if (kHooks[i].site == 0x00BA3140u) g_gamma_idx = i;

    /* Prefer dcal.bin from this module's SD directory; fall back to embedded. */
    g_use_sd = 0u;
    if (api->file && api->file->read_bytes) {
        usize gotlen = 0u;
        int frc = api->file->read_bytes(api->file, "dcal.bin", g_dcl, 712u, &gotlen);
        if (frc == 0 && gotlen == 712u &&
            g_dcl[0] == 'D' && g_dcl[1] == 'C' && g_dcl[2] == 'L' && g_dcl[3] == '2' &&
            g_dcl[8] == 0xc8u && g_dcl[9] == 0x02u && g_dcl[10] == 0u && g_dcl[11] == 0u) g_use_sd = 1u;
    }
    if (!g_use_sd) { for (u32 i = 0; i < 712u; ++i) g_dcl[i] = kEmbedDcl[i]; }
    logmsg(api, g_use_sd ? "pilot_dcal: DCL source=SD dcal.bin" : "pilot_dcal: DCL source=embedded");

    int ok = install_engine(api);
    if (!ok) return 0;

    pthread_create_fn pc = (pthread_create_fn)dlsym((void *)0, "pthread_create");
    if (pc) {
        unsigned long tid = 0;
        int prc = pc(&tid, (const void *)0, dcal_watchdog, (void *)0);
        logmsg(api, prc == 0 ? "pilot_dcal: watchdog started" : "pilot_dcal: watchdog start failed");
    } else {
        logmsg(api, "pilot_dcal: no pthread_create; watchdog off");
    }

    /* Register Pilot Menu UI: BOOL master + SUBMENU 目视校准 (needs pilot_menu_ui.so loaded earlier). */
    vis_cfg_load();
    vis_init_options();
    vis_rebuild_all_windows();
    g_opt.label = g_opt_label; g_opt.kind = 0; g_opt.value = (int)rd32le(g_dcl + 16);
    g_opt.choices = (const char *const *)0; g_opt.choice_count = 0u; g_opt.action_text = (const char *)0;
    g_opt.on_change = on_calibration_toggle; g_opt.user = (void *)0;
    g_vis_menu[0] = g_opt;
    typedef int (*reg_options_fn)(const char *, PilotUiOptionLocal *, usize);
    reg_options_fn reg = (reg_options_fn)dlsym((void *)0, "pilot_ui_register_options_v1");
    if (reg) {
        int rr = reg("pilot_dcal.so", g_vis_menu, 2u);
        logmsg(api, rr == 0 ? "pilot_dcal: menu options registered (2)" : "pilot_dcal: menu option register failed");
    } else {
        logmsg(api, "pilot_dcal: Pilot menu UI not loaded");
    }
    return 0;
}
