// RichPresence.asi — read-only plugin for GTA VI under Vodka.
//
// Performance notes: this code runs on a game script fiber, so it is
// kept as light as possible. The expensive flow query only runs when
// the mission state changes (detected by reading one runner byte each
// second) or as a slow refresh. The state file is only rewritten when
// something meaningful changed, plus a slow heartbeat. No heap
// allocation happens in the polling loop.
//
// It reads the position, character and game language through the
// ViceHook natives, then the mission state through ViceHook's flowRun
// export (read-only commands only: "active", "ctl").
// No writes to the game, no menu and no cheating features.
//
// ViceHook: MIT licence. Native identifiers: GTA VI NativeDB,
// CC BY 4.0 licence.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include "storylist.h"

typedef void (*ScriptMainFn)();
typedef void (*scriptRegister_t)(HMODULE, ScriptMainFn);
typedef void (*scriptUnregister_t)(HMODULE);
typedef void (*scriptWait_t)(DWORD);
typedef void (*nativeInit_t)(uint64_t);
typedef void (*nativePush64_t)(uint64_t);
typedef uint64_t* (*nativeCall_t)();
typedef int (*nativeExists_t)(uint64_t);
typedef int (*flowRun_t)(const char*, char*, int);

static scriptWait_t pWait = nullptr;
static nativeInit_t pInit = nullptr;
static nativePush64_t pPush = nullptr;
static nativeCall_t pCall = nullptr;
static nativeExists_t pExists = nullptr;
static flowRun_t pFlowRun = nullptr;

static const uint64_t N_PLAYER_PED_ID = 0x6471F11FF69D8A77ull;
static const uint64_t N_GET_ENTITY_COORDS = 0x6C660BB25792A0F9ull;
static const uint64_t N_GET_ENTITY_MODEL = 0x6DEF2C9A2589560Cull;
static const uint64_t N_GET_CURRENT_LANGUAGE = 0x397CA033246E825Aull;
static const uint64_t MODEL_LUCIA = 0x6B13B6B43F959856ull;
static const uint64_t MODEL_JASON = 0xFBF1DAE41545B75Dull;

struct Entity { uint64_t a = 0, b = 0; bool valid() const { return a || b; } };

static Entity callEntity(uint64_t id) {
    pInit(id);
    uint64_t* r = pCall();
    Entity e; if (r) memcpy(&e, r, sizeof(e));
    return e;
}
static bool callCoords(Entity e, float& x, float& y, float& z) {
    pInit(N_GET_ENTITY_COORDS);
    pPush(e.a); pPush(e.b); pPush(0);
    uint64_t* r = pCall();
    if (!r) return false;
    float v[4]; memcpy(v, r, sizeof(v));
    x = v[0]; y = v[1]; z = v[2];
    return true;
}
static uint64_t callModel(Entity e) {
    pInit(N_GET_ENTITY_MODEL);
    pPush(e.a); pPush(e.b);
    uint64_t* r = pCall();
    return r ? r[0] : 0;
}

// Game language: Rockstar's historical GET_CURRENT_LANGUAGE
// enumeration, converted to the code used by the companion.
static const char* languageCode(int value) {
    switch (value) {
        case 0: return "en";
        case 1: return "fr";
        case 2: return "de";
        case 3: return "it";
        case 4: return "es-ES";
        case 5: return "pt-BR";
        case 6: return "pl";
        case 7: return "ru";
        case 8: return "ko";
        case 9: return "zh-TW";
        case 10: return "ja";
        case 11: return "es-MX";
        case 12: return "zh-CN";
        default: return "";
    }
}
static int g_language = -1;
static bool g_languageNativeChecked = false;
static bool g_languageNativeExists = false;
static void pollLanguage() {
    if (!g_languageNativeChecked) {
        g_languageNativeChecked = true;
        g_languageNativeExists = pExists && pExists(N_GET_CURRENT_LANGUAGE);
    }
    if (!g_languageNativeExists) return;
    pInit(N_GET_CURRENT_LANGUAGE);
    uint64_t* r = pCall();
    if (r) g_language = (int)(int64_t)r[0];
}

// ---------- Mission state ----------
struct MissionState {
    bool flowOk = false;       // flowRun answered without an error
    bool inMission = false;    // runner paused (ticking byte at 0)
    bool tickingKnown = false;
    int ticking = -1;
    uint32_t node = 0;
    const char* title = "";    // English title from the ViceHook table
    int chapter = 0;
    int matched = 0;           // number of known active missions
    char signature[192] = "";  // to log changes only
};
static MissionState g_mission;
static char g_pendingLog[192] = "";
static uint64_t g_runner = 0;  // cached flow runner address

// Read the runner's ticking byte (1 = free roam, 0 = mission in
// progress). This single guarded byte read replaces the full flow
// query for change detection. Returns -1 when unknown.
static uintptr_t g_regionBase = 0, g_regionEnd = 0;
static int readTicking() {
    if (!g_runner) return -1;
    uintptr_t addr = (uintptr_t)(g_runner + 0x20);
    if (addr < g_regionBase || addr >= g_regionEnd) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery((const void*)addr, &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                             PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                             PAGE_EXECUTE_WRITECOPY))) {
            g_regionBase = g_regionEnd = 0;
            return -1;
        }
        g_regionBase = (uintptr_t)mbi.BaseAddress;
        g_regionEnd = g_regionBase + mbi.RegionSize;
        if (addr + 1 > g_regionEnd) return -1;
    }
    return *(const volatile unsigned char*)addr;
}

static wchar_t g_logFile[MAX_PATH] = L"";
static void logMissionChange(const char* sig) {
    static int lines = 0;
    if (++lines > 200) return; // never grow without bound
    if (!g_logFile[0]) {
        wchar_t dir[MAX_PATH] = L"";
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH - 32);
        if (!n || n >= MAX_PATH - 32) wcscpy(dir, L".");
        wcscat(dir, L"\\GTA6RichPresence");
        CreateDirectoryW(dir, nullptr);
        time_t t = time(nullptr); struct tm tmv; localtime_s(&tmv, &t);
        swprintf(g_logFile, MAX_PATH, L"%s\\missions-%04d%02d%02d-%02d%02d%02d.log",
                 dir, tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                 tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    }
    FILE* f = _wfopen(g_logFile, L"ab");
    if (!f) return;
    time_t t = time(nullptr); struct tm tmv; localtime_s(&tmv, &t);
    fprintf(f, "[%02d:%02d:%02d] CHANGE %s\n",
            tmv.tm_hour, tmv.tm_min, tmv.tm_sec, sig);
    fclose(f);
}

static int cmpU32(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y ? 1 : 0;
}
static bool containsNode(const uint32_t* nodes, int n, uint32_t v) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (nodes[mid] == v) return true;
        if (nodes[mid] < v) lo = mid + 1; else hi = mid - 1;
    }
    return false;
}

// Full read-only flow query. Expensive (the game formats up to 5000
// active nodes), so it only runs on a mission-state transition or as
// a slow refresh — never on a fixed short timer.
static void pollFlow() {
    if (!pFlowRun) return;
    static char out[65536];
    static uint32_t nodes[8192];
    MissionState m;
    int okActive = pFlowRun("active 5000", out, sizeof(out));
    m.flowOk = okActive != 0;

    // Active node ids: 8-digit hex tokens, matched against the table.
    int n = 0;
    const char* p = out;
    while (*p && n < 8192) {
        while (*p && !isxdigit((unsigned char)*p)) p++;
        const char* s = p;
        while (isxdigit((unsigned char)*p)) p++;
        if (p - s == 8) {
            uint32_t v = 0;
            for (const char* q = s; q < p; q++) {
                v <<= 4;
                v += (*q >= '0' && *q <= '9') ? (uint32_t)(*q - '0')
                   : (*q >= 'a' && *q <= 'f') ? (uint32_t)(*q - 'a' + 10)
                                              : (uint32_t)(*q - 'A' + 10);
            }
            nodes[n++] = v;
        }
    }
    qsort(nodes, (size_t)n, sizeof(uint32_t), cmpU32);
    int uniq = 0;
    for (int i = 0; i < n; i++)
        if (!uniq || nodes[i] != nodes[uniq - 1]) nodes[uniq++] = nodes[i];
    n = uniq;

    const StoryMission* best = nullptr;
    for (const StoryMission& sm : kStory) {
        if (!containsNode(nodes, n, sm.node)) continue;
        m.matched++;
        // Priority: story mission first, then the furthest chapter.
        if (!best || (strcmp(sm.kind, "Story") == 0 && strcmp(best->kind, "Story") != 0) ||
            (strcmp(sm.kind, best->kind) == 0 && sm.chapter > best->chapter))
            best = &sm;
    }
    if (best) { m.node = best->node; m.title = best->title; m.chapter = best->chapter; }

    // Runner address from "flow active"; cached for the cheap
    // per-second ticking-byte check.
    const char* rp = strstr(out, "\nrunner 0x");
    if (rp) {
        uint64_t runner = strtoull(rp + 10, nullptr, 16);
        if (runner) g_runner = runner;
    }
    int ticking = readTicking();
    if (ticking >= 0) { m.tickingKnown = true; m.ticking = ticking; }
    m.inMission = m.tickingKnown ? (m.ticking == 0) : (best != nullptr);

    snprintf(m.signature, sizeof(m.signature),
             "ok=%d inMission=%d ticking=%d node=%08X title=%s chapter=%d matched=%d",
             (int)m.flowOk, (int)m.inMission, m.ticking,
             m.node, m.title, m.chapter, m.matched);
    if (m.inMission != g_mission.inMission || m.node != g_mission.node ||
        m.flowOk != g_mission.flowOk)
        strncpy(g_pendingLog, m.signature, sizeof(g_pendingLog) - 1);
    g_mission = m;
}

// ---------- State file ----------
static wchar_t g_stateTmp[MAX_PATH] = L"";
static wchar_t g_stateDst[MAX_PATH] = L"";
static void initStatePaths() {
    wchar_t dir[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH - 32);
    if (!n || n >= MAX_PATH - 32) wcscpy(dir, L".");
    wcscat(dir, L"\\GTA6RichPresence");
    CreateDirectoryW(dir, nullptr);
    swprintf(g_stateTmp, MAX_PATH, L"%s\\state.json.tmp", dir);
    swprintf(g_stateDst, MAX_PATH, L"%s\\state.json", dir);
}

static void writeState(const char* character, uint64_t model, float x, float y, float z, bool inGame) {
    if (!g_stateDst[0]) initStatePaths();
    // Mission titles come from a fixed table; escape into a stack
    // buffer instead of allocating a string.
    char title[160];
    size_t o = 0;
    for (const char* s = g_mission.title; *s && o + 2 < sizeof(title); s++) {
        if (*s == '"' || *s == '\\') title[o++] = '\\';
        if ((unsigned char)*s >= 0x20) title[o++] = *s;
    }
    title[o] = 0;
    FILE* f = _wfopen(g_stateTmp, L"wb");
    if (!f) return;
    fprintf(f,
        "{\"ts\":%lld,\"in_game\":%s,\"character\":\"%s\",\"model_key\":\"0x%016llx\","
        "\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,"
        "\"in_mission\":%s,\"mission\":\"%s\",\"chapter\":%d,\"mission_node\":\"0x%08X\","
        "\"flow_ok\":%s,\"missions_matched\":%d,"
        "\"language\":%d,\"language_code\":\"%s\"}\n",
        (long long)time(nullptr), inGame ? "true" : "false", character,
        (unsigned long long)model, x, y, z,
        g_mission.inMission ? "true" : "false",
        title, g_mission.chapter, g_mission.node,
        g_mission.flowOk ? "true" : "false", g_mission.matched,
        g_language, languageCode(g_language));
    fclose(f);
    MoveFileExW(g_stateTmp, g_stateDst, MOVEFILE_REPLACE_EXISTING);
}

struct Snapshot {
    char character[16]; uint64_t model; float x, y, z; bool inGame;
    MissionState mission; int language; char logSig[192];
};
static Snapshot g_snap;
static CRITICAL_SECTION g_snapLock;
static HANDLE g_snapEvent = nullptr;
static bool g_workerStarted = false;
static DWORD WINAPI ioWorker(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        WaitForSingleObject(g_snapEvent, INFINITE);
        Snapshot snap;
        EnterCriticalSection(&g_snapLock);
        snap = g_snap;
        g_snap.logSig[0] = 0;
        LeaveCriticalSection(&g_snapLock);
        MissionState savedMission = g_mission;
        int savedLanguage = g_language;
        g_mission = snap.mission;
        g_language = snap.language;
        writeState(snap.character, snap.model, snap.x, snap.y, snap.z, snap.inGame);
        if (snap.logSig[0]) logMissionChange(snap.logSig);
        g_mission = savedMission;
        g_language = savedLanguage;
    }
}
static void queueState(const char* ch, uint64_t model, float x, float y, float z, bool inGame) {
    if (!g_workerStarted) {
        InitializeCriticalSection(&g_snapLock);
        g_snapEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE t = g_snapEvent ? CreateThread(nullptr, 0, ioWorker, nullptr, 0, nullptr) : nullptr;
        if (t) CloseHandle(t);
        g_workerStarted = t != nullptr;
        if (!g_workerStarted) { writeState(ch, model, x, y, z, inGame); return; }
    }
    EnterCriticalSection(&g_snapLock);
    memset(&g_snap, 0, sizeof(g_snap));
    strncpy(g_snap.character, ch, sizeof(g_snap.character) - 1);
    g_snap.model = model; g_snap.x = x; g_snap.y = y; g_snap.z = z;
    g_snap.inGame = inGame; g_snap.mission = g_mission; g_snap.language = g_language;
    strncpy(g_snap.logSig, g_pendingLog, sizeof(g_snap.logSig) - 1);
    g_pendingLog[0] = 0;
    LeaveCriticalSection(&g_snapLock);
    SetEvent(g_snapEvent);
}

static void scriptMain() {
    int tick = 0;
    int lastFullFlow = -1000;
    bool playerNativeKnown = false;
    uint64_t cachedModel = 0;
    Entity lastEntity;
    int lastModelPoll = -1000;
    // Last written state, to skip redundant file writes.
    float lastX = 1e9f, lastY = 1e9f;
    uint64_t lastModel = ~0ull;
    bool lastInGame = false, lastInMission = false;
    uint32_t lastNode = 0xFFFFFFFFu;
    int lastLanguage = -999, lastWrite = -1000;
    pollLanguage();
    pollFlow();
    lastFullFlow = 0;
    for (;;) {
        pWait(2000);
        tick += 2;
        // Language almost never changes: refresh every 30 s.
        if (tick % 300 == 22) pollLanguage();
        // Mission change detection: one byte read per second. The
        // full flow query runs only on a transition, or as a slow
        // refresh (30 s in free roam, 15 s in a mission, 5 s while
        // the runner is still unknown).
        int ticking = readTicking();
        static int unknownRefresh = 10;
        int refreshAfter = !g_mission.tickingKnown ? unknownRefresh
                         : g_mission.inMission ? 45 : 180;
        bool flowDue = (ticking >= 0 && g_mission.tickingKnown && ticking != g_mission.ticking) ||
                       tick - lastFullFlow >= refreshAfter;
        bool flowRan = false;
        if (flowDue && tick - lastFullFlow >= 10) {
            pollFlow();
            flowRan = true;
            lastFullFlow = tick;
            if (g_mission.tickingKnown) unknownRefresh = 10;
            else if (unknownRefresh < 60) unknownRefresh *= 2;
        }
        const char* ch = "unknown";
        uint64_t model = 0;
        float x = 0, y = 0, z = 0;
        bool inGame = false;
        if (!playerNativeKnown && tick % 30 == 0 && pExists && pExists(N_PLAYER_PED_ID))
            playerNativeKnown = true;
        if (playerNativeKnown) {
            Entity me = callEntity(N_PLAYER_PED_ID);
            if (me.valid() && callCoords(me, x, y, z)) {
                inGame = true;
                if (!cachedModel || me.a != lastEntity.a || me.b != lastEntity.b || tick - lastModelPoll >= 30) {
                    cachedModel = callModel(me);
                    lastModelPoll = tick;
                }
                lastEntity = me;
                model = cachedModel;
                if (model == MODEL_LUCIA) ch = "lucia";
                else if (model == MODEL_JASON) ch = "jason";
            }
        }
        // Write only on a meaningful change (moved 40 m, character,
        // mission, language, in/out of game) or every 10 s as a
        // heartbeat so the companion knows the game is alive.
        float dx = x - lastX, dy = y - lastY;
        bool changed = inGame != lastInGame || model != lastModel ||
                       g_mission.inMission != lastInMission ||
                       g_mission.node != lastNode ||
                       g_language != lastLanguage ||
                       (inGame && !g_mission.inMission && dx * dx + dy * dy >= 10000.0f);
        if (!flowRan && (changed || tick - lastWrite >= 20)) {
            queueState(ch, model, x, y, z, inGame);
            lastX = x; lastY = y; lastModel = model;
            lastInGame = inGame; lastInMission = g_mission.inMission;
            lastNode = g_mission.node; lastLanguage = g_language;
            lastWrite = tick;
        }
    }
}

static HMODULE g_self = nullptr;
static scriptUnregister_t pUnregister = nullptr;

BOOL WINAPI DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        if (!vh) vh = LoadLibraryW(L"ViceHook.dll");
        if (!vh) return TRUE;
        auto reg = (scriptRegister_t)GetProcAddress(vh, "scriptRegister");
        pUnregister = (scriptUnregister_t)GetProcAddress(vh, "scriptUnregister");
        pWait = (scriptWait_t)GetProcAddress(vh, "scriptWait");
        pInit = (nativeInit_t)GetProcAddress(vh, "nativeInit");
        pPush = (nativePush64_t)GetProcAddress(vh, "nativePush64");
        pCall = (nativeCall_t)GetProcAddress(vh, "nativeCall");
        pExists = (nativeExists_t)GetProcAddress(vh, "nativeExists");
        pFlowRun = (flowRun_t)GetProcAddress(vh, "flowRun"); // ViceHook >= 0.6.0
        if (reg && pWait && pInit && pPush && pCall) reg(h, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (pUnregister) pUnregister(g_self);
    }
    return TRUE;
}
