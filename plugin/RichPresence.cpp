// RichPresence.asi — read-only plugin for GTA VI under Vodka.
//
// It reads the position, character and game language through the ViceHook
// natives, then the mission state through ViceHook's flowRun export
// (read-only commands only: "active", "ctl", "guid").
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
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>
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
static void pollLanguage() {
    if (!pExists || !pExists(N_GET_CURRENT_LANGUAGE)) return;
    pInit(N_GET_CURRENT_LANGUAGE);
    uint64_t* r = pCall();
    if (r) g_language = (int)(int64_t)r[0];
}

// ---------- Mission state ----------
struct MissionState {
    bool flowOk = false;       // flowRun answered without an error
    bool inMission = false;    // runner paused (ticking byte at 0)
    bool isRunningKnown = false;
    bool isRunning = true;
    bool tickingKnown = false;
    int ticking = -1;
    uint32_t node = 0;
    const char* title = "";    // English title from the ViceHook table
    int chapter = 0;
    int matched = 0;           // number of known active missions
    std::string signature;     // to log changes only
};
static MissionState g_mission;

static std::wstring documentsDir() {
    wchar_t* path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &path)) && path) {
        std::wstring d = path;
        CoTaskMemFree(path);
        return d;
    }
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    return (n && n < MAX_PATH) ? std::wstring(buf) + L"\\Documents" : L".";
}

static void logMissions(const std::string& text) {
    std::wstring dir = documentsDir() + L"\\ViceCityRich";
    CreateDirectoryW(dir.c_str(), nullptr);
    static std::wstring file;
    if (file.empty()) {
        time_t t = time(nullptr); struct tm tmv; localtime_s(&tmv, &t);
        wchar_t name[64];
        swprintf(name, 64, L"\\missions-%04d%02d%02d-%02d%02d%02d.log",
                 tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                 tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        file = dir + name;
    }
    FILE* f = _wfopen(file.c_str(), L"ab");
    if (!f) return;
    time_t t = time(nullptr); struct tm tmv; localtime_s(&tmv, &t);
    fprintf(f, "\n[%02d:%02d:%02d] %s\n", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, text.c_str());
    fclose(f);
}

static std::string jsonEscape(const char* s) {
    std::string o;
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') { o += '\\'; o += *s; }
        else if ((unsigned char)*s < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", *s); o += b; }
        else o += *s;
    }
    return o;
}

// Read-only flow polling. Called from the script fiber, every 5 s.
static void pollFlow() {
    if (!pFlowRun) return;
    static char out[65536];
    MissionState m;
    int okActive = pFlowRun("active 5000", out, sizeof(out));
    std::string activeOut = out;
    m.flowOk = okActive != 0;

    // Active nodes: 8-digit hex in the output (same parsing as ViceMenu).
    std::vector<uint32_t> nodes;
    for (size_t at = activeOut.find("0x"); at != std::string::npos; at = activeOut.find("0x", at + 2)) {
        // Header lines contain long 0x... addresses: keep only tokens
        // of exactly 8 hex digits followed by a space or end of line
        // (the node id format).
        if (at + 10 <= activeOut.size()) {
            char c = at + 10 < activeOut.size() ? activeOut[at + 10] : '\n';
            if (c == ' ' || c == '\n' || c == '\r') {
                uint32_t v = (uint32_t)strtoul(activeOut.substr(at + 2, 8).c_str(), nullptr, 16);
                // The table ids are the only reliable source: match
                // against them directly; addresses will not match.
                nodes.push_back(v);
            }
        }
    }
    // Real "flow active" format: ids as %08X without a 0x prefix, one
    // per space-separated token. So also parse every 8-digit hex token
    // and match it against the table.
    {
        const char* p = activeOut.c_str();
        while (*p) {
            while (*p && !isxdigit((unsigned char)*p)) p++;
            const char* s = p;
            while (isxdigit((unsigned char)*p)) p++;
            if (p - s == 8) nodes.push_back((uint32_t)strtoul(std::string(s, p).c_str(), nullptr, 16));
        }
    }
    std::sort(nodes.begin(), nodes.end());
    nodes.erase(std::unique(nodes.begin(), nodes.end()), nodes.end());

    const StoryMission* best = nullptr;
    for (const StoryMission& sm : kStory) {
        if (std::binary_search(nodes.begin(), nodes.end(), sm.node)) {
            m.matched++;
            // Priority: story mission first, then the furthest chapter.
            if (!best || (strcmp(sm.kind, "Story") == 0 && strcmp(best->kind, "Story") != 0) ||
                (strcmp(sm.kind, best->kind) == 0 && sm.chapter > best->chapter))
                best = &sm;
        }
    }
    if (best) { m.node = best->node; m.title = best->title; m.chapter = best->chapter; }

    int okCtl = pFlowRun("ctl", out, sizeof(out));
    std::string ctlOut = out;
    size_t ir = ctlOut.find("IsRunning ");
    if (okCtl && ir != std::string::npos) {
        m.isRunningKnown = true;
        m.isRunning = ctlOut.compare(ir + 10, 4, "true") == 0;
    }
    // Real signal, confirmed by the ViceHook code: the runner's +0x20
    // byte is 1 while it is ticking and 0 while a mission is in
    // progress. IsRunning stays true in both cases (verified in the
    // 12 December 2026 logs), so it is of no use here.
    // The runner address comes from "flow active"; read-only access
    // guarded by VirtualQuery.
    {
        size_t rp = activeOut.find("\nrunner 0x");
        if (rp != std::string::npos) {
            uint64_t runner = strtoull(activeOut.c_str() + rp + 10, nullptr, 16);
            if (runner) {
                MEMORY_BASIC_INFORMATION mbi{};
                const void* addr = (const void*)(uintptr_t)(runner + 0x20);
                if (VirtualQuery(addr, &mbi, sizeof(mbi)) == sizeof(mbi) &&
                    mbi.State == MEM_COMMIT &&
                    !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
                    m.tickingKnown = true;
                    m.ticking = *(const volatile unsigned char*)addr;
                }
            }
        }
    }
    m.inMission = m.tickingKnown ? (m.ticking == 0) : (best != nullptr);

    char sig[256];
    snprintf(sig, sizeof(sig), "ok=%d inMission=%d ticking=%d IsRunning=%s node=%08X title=%s chapter=%d matched=%d",
             (int)m.flowOk, (int)m.inMission, m.ticking,
             m.isRunningKnown ? (m.isRunning ? "true" : "false") : "?",
             m.node, m.title, m.chapter, m.matched);
    m.signature = sig;
    if (m.signature != g_mission.signature) {
        std::string log = std::string("CHANGE ") + sig + "\n--- flow active 5000 ---\n" + activeOut +
                          "\n--- flow ctl ---\n" + ctlOut;
        for (const StoryMission& sm : kStory) {
            if (!std::binary_search(nodes.begin(), nodes.end(), sm.node)) continue;
            char line[32]; snprintf(line, sizeof(line), "guid 0x%08X", sm.node);
            pFlowRun(line, out, sizeof(out));
            log += "\n--- flow " + std::string(line) + " (" + sm.title + ") ---\n" + out;
        }
        logMissions(log);
    }
    g_mission = m;
}

static std::wstring stateDir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring d = (n && n < MAX_PATH) ? buf : L".";
    d += L"\\GTA6RichPresence";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

static void writeState(const char* character, uint64_t model, float x, float y, float z, bool inGame) {
    std::wstring dir = stateDir();
    std::wstring tmp = dir + L"\\state.json.tmp";
    std::wstring dst = dir + L"\\state.json";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return;
    long long ts = (long long)time(nullptr);
    fprintf(f,
        "{\"ts\":%lld,\"in_game\":%s,\"character\":\"%s\",\"model_key\":\"0x%016llx\","
        "\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,"
        "\"in_mission\":%s,\"mission\":\"%s\",\"chapter\":%d,\"mission_node\":\"0x%08X\","
        "\"flow_ok\":%s,\"missions_matched\":%d," 
        "\"language\":%d,\"language_code\":\"%s\"}\n",
        ts, inGame ? "true" : "false", character,
        (unsigned long long)model, x, y, z,
        g_mission.inMission ? "true" : "false",
        jsonEscape(g_mission.title).c_str(), g_mission.chapter, g_mission.node,
        g_mission.flowOk ? "true" : "false", g_mission.matched,
        g_language, languageCode(g_language));
    fclose(f);
    MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING);
}

static void scriptMain() {
    int tick = 0;
    for (;;) {
        pWait(1000);
        if (++tick % 5 == 0) { pollFlow(); pollLanguage(); }
        if (!pExists || !pExists(N_PLAYER_PED_ID)) {
            writeState("unknown", 0, 0, 0, 0, false);
            continue;
        }
        Entity me = callEntity(N_PLAYER_PED_ID);
        if (!me.valid()) { writeState("unknown", 0, 0, 0, 0, false); continue; }
        float x = 0, y = 0, z = 0;
        if (!callCoords(me, x, y, z)) { writeState("unknown", 0, 0, 0, 0, false); continue; }
        uint64_t model = callModel(me);
        const char* ch = "unknown";
        if (model == MODEL_LUCIA) ch = "lucia";
        else if (model == MODEL_JASON) ch = "jason";
        writeState(ch, model, x, y, z, true);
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
