// ivcam.cpp - "GTA IV camera" for Vice City Android (AML plugin, ARM32)
//
// The game's own camera keeps running (free look, camera button, stunt-jump cams, cutscenes ...).
// We only slide the point the CAR camera follows a little to the LEFT, so the car is seen from
// a corner like in GTA IV. It is switched on/off by the CLEO script (touch zone) through a tiny
// mailbox in game memory, and only works while the player is in a CAR (not bike / boat / heli / plane).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <stdint.h>
#include <math.h>
#include <errno.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#ifdef __ANDROID__
#include <android/log.h>
#else
#define ANDROID_LOG_INFO 4
static inline int __android_log_print(int, const char*, const char*, ...) { return 0; }
#endif
#include "aml_min.h"
#include "ivcore.h"

#define EXPORT extern "C" __attribute__((visibility("default")))
#define MOD_GUID "net.user.vcivcam"
#define MOD_NAME "VC IV Camera"
#define MAILBOX_ON 18774                     // 'IV'  - the csa writes this (int16) when the view is switched on

static IAML* aml = nullptr;

// ------------------------------------------------------------ config
static struct { int enabled = 1; float shiftLeft = 0.9f; float ramp = 0.03f; int forceOn = 0; int debug = 0; } g_cfg;

// ------------------------------------------------------------ log / paths
static FILE* g_logf = nullptr; static int g_logLines = 0;
static void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void Log(const char* fmt, ...) {
    char buf[300]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "VCIVCam", "%s", buf);
    if (g_logf && g_logLines < 300) { fprintf(g_logf, "%s\n", buf); fflush(g_logf); g_logLines++; }
}
static bool IsReadable(const void* p, size_t n) {
    uintptr_t a = (uintptr_t)p; if (a < 0x10000) return false;
    uintptr_t s = a & ~(uintptr_t)4095, e = (a + n + 4095) & ~(uintptr_t)4095;
    if (e - s > 4096 * 4) return false;
    unsigned char v[8]; return mincore((void*)s, e - s, v) == 0;
}
static bool DirExists(const char* p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static void MkdirP(const char* path) {
    char t[600]; snprintf(t, sizeof t, "%s", path);
    for (char* p = t + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(t, 0777); *p = '/'; }
    mkdir(t, 0777);
}
static char g_ini[640], g_filesDir[512];

static void InitPaths() {
    const char* dp = aml->GetAndroidDataPath(); const char* cp = aml->GetConfigPath();
    char pkg[128] = ""; FILE* f = fopen("/proc/self/cmdline", "rb");
    if (f) { size_t n = fread(pkg, 1, sizeof pkg - 1, f); pkg[n] = 0; fclose(f); }
    char cand[4][512]; int n = 0;
    if (dp && *dp) { snprintf(cand[n++], 512, "%s", dp); snprintf(cand[n++], 512, "%s/files", dp); }
    if (pkg[0]) snprintf(cand[n++], 512, "/storage/emulated/0/Android/data/%s/files", pkg);
    g_filesDir[0] = 0;
    for (int i = 0; i < n; i++) { size_t L = strlen(cand[i]); if (L > 6 && !strcmp(cand[i] + L - 6, "/files") && DirExists(cand[i])) { snprintf(g_filesDir, sizeof g_filesDir, "%s", cand[i]); break; } }
    if (!g_filesDir[0] && pkg[0]) snprintf(g_filesDir, sizeof g_filesDir, "/storage/emulated/0/Android/data/%s/files", pkg);
    char dir[512]; if (cp && *cp) snprintf(dir, sizeof dir, "%s", cp); else snprintf(dir, sizeof dir, "%s", g_filesDir);
    size_t L = strlen(dir); while (L > 1 && dir[L - 1] == '/') dir[--L] = 0;
    MkdirP(dir);
    snprintf(g_ini, sizeof g_ini, "%s/%s.ini", dir, MOD_GUID);
    char lp[640]; snprintf(lp, sizeof lp, "%s/VCIVCam.log", g_filesDir); g_logf = fopen(lp, "w");
    Log("%s starting (pkg %s)", MOD_NAME, pkg); Log("ini = %s", g_ini);
}

static void WriteIni() {
    FILE* f = fopen(g_ini, "w"); if (!f) { Log("cannot write ini"); return; }
    fprintf(f, "[IVCam]\n; 1 = plugin on\nEnabled = %d\n", g_cfg.enabled);
    fprintf(f, "; how far (meters) the camera slides to the LEFT of the car\nShiftLeft = %.2f\n", g_cfg.shiftLeft);
    fprintf(f, "; slide speed per frame (smaller = slower, smoother)\nRamp = %.3f\n", g_cfg.ramp);
    fprintf(f, "; 1 = always on (no CLEO script needed)\nForceOn = %d\n", g_cfg.forceOn);
    fprintf(f, "; 1 = extra log lines\nDebug = %d\n", g_cfg.debug);
    fclose(f);
}
static void LoadIni() {
    FILE* f = fopen(g_ini, "rb"); if (!f) { WriteIni(); return; }
    static char buf[4096]; size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f);
    int seen = 0;
    for (char* line = strtok(buf, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
        while (*line == ' ') line++;
        if (*line == ';' || *line == '[' || !*line) continue;
        char* eq = strchr(line, '='); if (!eq) continue; *eq = 0; char* v = eq + 1;
        for (char* e = line + strlen(line); e > line && e[-1] == ' '; ) *--e = 0;
        while (*v == ' ') v++;
        if (!strcasecmp(line, "Enabled")) { g_cfg.enabled = atoi(v); seen++; }
        else if (!strcasecmp(line, "ShiftLeft")) { g_cfg.shiftLeft = (float)atof(v); seen++; }
        else if (!strcasecmp(line, "Ramp")) { g_cfg.ramp = (float)atof(v); seen++; }
        else if (!strcasecmp(line, "ForceOn")) { g_cfg.forceOn = atoi(v); seen++; }
        else if (!strcasecmp(line, "Debug")) { g_cfg.debug = atoi(v); seen++; }
    }
    if (g_cfg.shiftLeft < 0.0f) g_cfg.shiftLeft = 0.0f; if (g_cfg.shiftLeft > 3.0f) g_cfg.shiftLeft = 3.0f;
    if (g_cfg.ramp < 0.002f) g_cfg.ramp = 0.002f; if (g_cfg.ramp > 0.5f) g_cfg.ramp = 0.5f;
    if (seen < 5) WriteIni();
}

// ------------------------------------------------------------ game access
typedef void* (*FindPlayerVehicle_t)();
typedef void (*CamProc_t)(void* self, const float* target, float a, float b, float c);
static FindPlayerVehicle_t g_FindVeh;
static volatile int16_t* g_mailbox;               // written by the csa
static volatile uint8_t* g_cutsceneRunning;
static uintptr_t g_autoVtbl;                      // CAutomobile vtable pointer value
static CamProc_t g_StringOrig, g_BehindOrig;
static float g_cur = 0.0f;                        // current slide (0 .. ShiftLeft)
static int g_front = -1, g_lost = 0, g_calls[2] = {0, 0}, g_state = -1, g_dbg = 0;

static bool InCar() {
    if (!g_FindVeh) return false;
    void* veh = g_FindVeh();
    if (!veh || !IsReadable(veh, 4)) return false;
    return g_autoVtbl && *(uintptr_t*)veh == g_autoVtbl;        // CAutomobile only: no bike, boat, heli, plane, train
}
static bool WantedOn() {
    if (!g_cfg.enabled) return false;
    if (g_cutsceneRunning && *g_cutsceneRunning) return false;   // cutscenes stay untouched
    return g_cfg.forceOn || (g_mailbox && *g_mailbox == MAILBOX_ON);
}

static void Process(CamProc_t orig, void* self, const float* tgt, float a, float b, float c, int which) {
    g_calls[which]++;
    const float* use = tgt;
    float shifted[3];
    if (g_cfg.enabled && tgt && IsReadable(tgt, 12)) {
        const bool car = InCar();
        const bool on = car && WantedOn();
        if (!car) g_cur = 0.0f;                                   // other vehicle / on foot: nothing
        else g_cur = iv::Approach(g_cur, on ? g_cfg.shiftLeft : 0.0f, g_cfg.ramp);
        const int st = (g_cur > 0.001f) ? 1 : 0;
        if (st != g_state) { g_state = st; Log("IV camera %s (hook %d)", st ? "ACTIVE" : "off", which); }
        if (g_cur > 0.001f) {
            int off = iv::FindFront((const uint8_t*)self, tgt, g_front);
            if (off >= 0) {
                if (off != g_front) { g_front = off; Log("camera Front vector found at CCam+0x%x", off); }
                g_lost = 0;
                const float* fr = (const float*)((const uint8_t*)self + off);
                float lx, ly;
                if (iv::LeftOf(fr, &lx, &ly)) {
                    shifted[0] = tgt[0] + lx * g_cur; shifted[1] = tgt[1] + ly * g_cur; shifted[2] = tgt[2];
                    use = shifted;
                }
            } else if (++g_lost == 60) Log("WARNING: camera layout not recognised (no Front vector)");
        }
    }
    orig(self, use, a, b, c);
    if (g_cfg.debug && ++g_dbg % 600 == 0) Log("calls: string=%d behind=%d slide=%.2f mailbox=%d", g_calls[0], g_calls[1], g_cur, g_mailbox ? (int)*g_mailbox : -1);
}
static void String_hook(void* s, const float* t, float a, float b, float c) { Process(g_StringOrig, s, t, a, b, c, 0); }
static void Behind_hook(void* s, const float* t, float a, float b, float c) { Process(g_BehindOrig, s, t, a, b, c, 1); }

// ------------------------------------------------------------ AML entry points
static ModInfo g_modinfo;
EXPORT ModInfo* __GetModInfo() {
    memset(&g_modinfo, 0, sizeof g_modinfo);
    snprintf(g_modinfo.szGUID, sizeof g_modinfo.szGUID, "%s", MOD_GUID);
    snprintf(g_modinfo.szName, sizeof g_modinfo.szName, "%s", MOD_NAME);
    snprintf(g_modinfo.szVersion, sizeof g_modinfo.szVersion, "1.0");
    snprintf(g_modinfo.szAuthor, sizeof g_modinfo.szAuthor, "VC port");
    g_modinfo.version.major = 1; return &g_modinfo;
}
typedef void* (*GetInterfaceFn)(const char*);
static void* GetAMLInterface(const char* n) {
    void* m = dlopen("libAML.so", RTLD_LAZY); if (!m) return nullptr;
    GetInterfaceFn f = (GetInterfaceFn)dlsym(m, "GetInterface"); return f ? f(n) : nullptr;
}
static void* g_h = nullptr; static void* g_hdl = nullptr;
static void* Sym(const char* n) {
    void* r = nullptr;
    if (g_h) r = aml->GetSym(g_h, n);
    if (!r && g_hdl) r = dlsym(g_hdl, n);
    Log("  %-60s -> %p", n, r); return r;
}

EXPORT void OnModLoad() {
    aml = (IAML*)GetAMLInterface("AMLInterface"); if (!aml) return;
    InitPaths(); LoadIni();
    Log("config: enabled=%d shiftLeft=%.2f ramp=%.3f forceOn=%d", g_cfg.enabled, g_cfg.shiftLeft, g_cfg.ramp, g_cfg.forceOn);
    if (!g_cfg.enabled) return;
    g_h = aml->GetLibHandle("libGTAVC.so"); g_hdl = dlopen("libGTAVC.so", RTLD_NOW | RTLD_NOLOAD);
    if (!g_h && !g_hdl) { Log("ERROR: libGTAVC.so not found"); return; }
    void* aStr  = Sym("_ZN4CCam23Process_Cam_On_A_StringERK7CVectorfff");
    void* aBeh  = Sym("_ZN4CCam17Process_BehindCarERK7CVectorfff");
    g_FindVeh   = (FindPlayerVehicle_t)Sym("_Z17FindPlayerVehiclev");
    void* vt    = Sym("_ZTV11CAutomobile");
    g_cutsceneRunning = (volatile uint8_t*)Sym("_ZN12CCutsceneMgr10ms_runningE");
    g_mailbox   = (volatile int16_t*)Sym("_ZN10CSceneEdit10m_nVehicle2E");   // dead editor variable used as a mailbox
    if (vt) g_autoVtbl = (uintptr_t)vt + 8;                                  // object's vptr = vtable + 8
    if (!g_FindVeh || !g_autoVtbl || (!aStr && !aBeh)) { Log("ERROR: missing game symbols, plugin disabled"); return; }
    if (aStr) aml->Hook(aStr, (void*)String_hook, (void**)&g_StringOrig);
    if (aBeh) aml->Hook(aBeh, (void*)Behind_hook, (void**)&g_BehindOrig);
    Log("%s v1.0 loaded, hooks installed", MOD_NAME);
}
