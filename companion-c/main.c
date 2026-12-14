// GTA6RichPresence
// Discord Rich Presence companion for GTA VI under Vodka.
//
// The executable embeds the RichPresence.asi plugin, ViceHook.dll and the
// places database. It installs the plugin into Vodka's mods folder, reads
// the state written locally by the plugin, then publishes the presence via
// Discord's local IPC. No Discord token is used. Network access happens
// only when the user clicks "Check for updates" in the tray menu (or
// runs --update): one HTTPS request to the GitHub releases API, plus
// the release archive download after confirmation. No telemetry and no
// automatic update check, ever.
//
// Options:
//   --background         run silently in the notification area (default)
//   --console            show the diagnostic console
//   --install            reinstall the plugin and ViceHook
//   --update             check GitHub for a newer release and install it
//   --detect-game        print the detected game folder and exit
//   --game-path <path>   use this game folder instead of detection
//   --uninstall          uninstall the plugin and ViceHook
//   --test-discord       check the Rich Presence connection in four steps
//   --place <x> <y> [code]  show the place, in the requested language
//   --language-examples     show an example in all thirteen languages
#ifdef NOCRT
#include "minilib.h"
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <limits.h>
#endif
#endif

#include "embedded.h"
#include "i18n.h"
#include "embedded_vicehook.h"
#include "update_util.h"

// Current release. The manual update check compares it with the
// latest GitHub release tag of Nvctiis/ViceCityRich.
#define VCR_VERSION "1.5"
#define VCR_VERSION_LABEL "V1.5"

// Shared ViceCityRich Discord application. Users may override it in
// their per-user config.ini with their own application and asset names.
static const char *DEFAULT_CLIENT_ID = "1581278378303033465";
// Default details template: when config.ini holds this exact value, the
// localized roaming phrase from i18n.h is used instead.
static int g_discord_pipe = -1;
static char g_config_game_path[1200] = "";
static const char *DEFAULT_DETAILS_TEMPLATE = "Wandering around {place_phrase}";

// Utilities
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}
static char *read_file(const char *path, long *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    buf[n] = 0;
    fclose(f);
    if (out_len) *out_len = n;
    return buf;
}
static void sleep_secs(int s) {
#ifdef _WIN32
    Sleep((DWORD)s * 1000);
#else
    sleep((unsigned)s);
#endif
}
static long long now_sec(void) { return (long long)time(NULL); }
static void replace_all(const char *src, const char *from, const char *to, char *out, size_t cap) {
    size_t o = 0, fl = strlen(from), tl = strlen(to);
    const char *p = src;
    while (*p && o + 1 < cap) {
        if (!strncmp(p, from, fl)) {
            if (o + tl >= cap) break;
            memcpy(out + o, to, tl); o += tl; p += fl;
        } else out[o++] = *p++;
    }
    out[o] = 0;
}

// Current language. By default it follows the game language; a manual
// choice in the menu or in config.ini takes priority.
static int g_lang_idx = 1;
static int g_lang_manual = 0;
static const Lang *L(void) { return &LANGS[g_lang_idx]; }
static int lang_by_code(const char *code) {
    if (!code || !*code) return -1;
    for (int i = 0; i < LANG_COUNT; i++)
        if (!strcmp(code, LANGS[i].code)) return i;
    // Short codes accepted in config.ini.
    if (!strcmp(code, "es")) return lang_by_code("es-ES");
    if (!strcmp(code, "pt")) return lang_by_code("pt-BR");
    if (!strcmp(code, "zh")) return lang_by_code("zh-CN");
    return -1;
}
static void set_language(int idx, int manual, const char *source) {
    if (idx < 0 || idx >= LANG_COUNT) return;
    int changed = idx != g_lang_idx;
    g_lang_idx = idx;
    g_lang_manual = manual;
    if (changed)
        printf("[Language] %s (%s), source: %s.\n", L()->name, L()->code, source);
}

static void exe_dir(char *out, size_t cap) {
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, out, (DWORD)cap);
    if (n == 0 || n >= cap) { snprintf(out, cap, "."); return; }
    char *slash = strrchr(out, '\\');
    if (slash) *slash = 0; else snprintf(out, cap, ".");
#else
    snprintf(out, cap, ".");
#endif
}
static void state_dir(char *out, size_t cap) {
    const char *la = getenv("LOCALAPPDATA");
    if (la && *la) snprintf(out, cap, "%s\\GTA6RichPresence", la);
    else exe_dir(out, cap);
}
static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return 1; }
    return 0;
}

// Configuration
typedef struct {
    char client_id[128];
    char large_image[128];
    char large_text[256];
    char small_jason[128];
    char small_lucia[128];
    char small_both[128];
    char small_unknown[128];
    int small_text;
    char details_template[512];
    char language[32];
    char game_path[1200];
    int discord_pipe; // -1 automatic, otherwise 0-9
    int start_with_windows; // -1 unset, 0 off, 1 on
    int prioritize_over_medal; // -1 unset, 0 off, 1 on
} Config;

static void trim(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '\r' || s[n-1] == '\n')) s[--n] = 0;
}
static void set_str(char *dst, size_t cap, const char *v) { snprintf(dst, cap, "%s", v); }

static void apply_config_text(Config *c, char *txt) {
    char *save = NULL;
    for (char *line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        trim(line);
        if (!*line || line[0] == ';' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim(k); trim(v);
        if (!strcmp(k, "client_id")) set_str(c->client_id, sizeof(c->client_id), v);
        else if (!strcmp(k, "large_image")) set_str(c->large_image, sizeof(c->large_image), v);
        else if (!strcmp(k, "large_text")) set_str(c->large_text, sizeof(c->large_text), v);
        else if (!strcmp(k, "small_jason")) set_str(c->small_jason, sizeof(c->small_jason), v);
        else if (!strcmp(k, "small_lucia")) set_str(c->small_lucia, sizeof(c->small_lucia), v);
        else if (!strcmp(k, "small_both")) set_str(c->small_both, sizeof(c->small_both), v);
        else if (!strcmp(k, "small_unknown")) set_str(c->small_unknown, sizeof(c->small_unknown), v);
        else if (!strcmp(k, "small_text")) c->small_text = strcmp(v, "off") && strcmp(v, "0");
        else if (!strcmp(k, "details_template")) set_str(c->details_template, sizeof(c->details_template), v);
        else if (!strcmp(k, "language")) set_str(c->language, sizeof(c->language), v);
        else if (!strcmp(k, "game_path") || !strcmp(k, "vodka_path"))
            set_str(c->game_path, sizeof(c->game_path), v);
        else if (!strcmp(k, "discord_pipe")) {
            if (!strcmp(v, "auto") || !*v) c->discord_pipe = -1;
            else if (v[0] >= '0' && v[0] <= '9' && !v[1]) c->discord_pipe = v[0] - '0';
        }
        else if (!strcmp(k, "start_with_windows") ||
                 !strcmp(k, "prioritize_over_medal")) {
            int *target = !strcmp(k, "start_with_windows")
                ? &c->start_with_windows : &c->prioritize_over_medal;
            if (!strcmp(v, "on") || !strcmp(v, "1") ||
                !strcmp(v, "true") || !strcmp(v, "yes"))
                *target = 1;
            else if (!strcmp(v, "off") || !strcmp(v, "0") ||
                     !strcmp(v, "false") || !strcmp(v, "no"))
                *target = 0;
        }
    }
}
static void ensure_user_config(void) {
    char dir[1024], path[1200];
    state_dir(dir, sizeof(dir));
#ifdef _WIN32
    CreateDirectoryA(dir, NULL);
#endif
    snprintf(path, sizeof(path), "%s\\config.ini", dir);
    if (file_exists(path)) return;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fputs("; ViceCityRich per-user configuration.\n"
          "; Leave client_id empty for the shared ViceCityRich Discord application.\n"
          "; Set your own client_id and asset names to use your own application.\n"
          "client_id=\n"
          "large_image=gta6_cover\n"
          "large_text=Grand Theft Auto VI\n"
          "small_jason=jason_vc\n"
          "small_lucia=lucia_vc\n"
          "small_both=both_vc\n"
          "small_unknown=\n"
          "small_text=on\n"
          "; auto follows the game, then Windows. Or: en fr it de es-ES es-MX\n"
          "; pt-BR ja ko pl ru zh-CN zh-TW\n"
          "language=auto\n"
          "; Optional explicit game folder. Empty means automatic detection.\n"
          "game_path=\n"
          "; Discord desktop variants share discord-ipc pipes. auto tries 0-9;\n"
          "; set 0-9 only when several Discord clients run at once.\n"
          "discord_pipe=auto\n"
          "; Start silently in the notification area at Windows sign-in, so\n"
          "; the presence is ready when the game starts. Toggle it from the\n"
          "; tray menu, or set this to off.\n"
          "start_with_windows=on\n"
          "; While Medal is running, refresh the Discord activity every\n"
          "; 20 seconds so ViceCityRich stays the latest activity. This\n"
          "; does nothing when Medal is closed. Toggle it from the tray\n"
          "; menu, or set this to off.\n"
          "prioritize_over_medal=on\n"
          "details_template=Wandering around {place_phrase}\n", f);
    fclose(f);
}
static Config load_config(void) {
    Config c;
    memset(&c, 0, sizeof(c));
    c.client_id[0] = 0; // empty = shared application, never forced
    set_str(c.large_image, sizeof(c.large_image), "gta6_cover");
    set_str(c.large_text, sizeof(c.large_text), "Grand Theft Auto VI");
    set_str(c.small_jason, sizeof(c.small_jason), "jason_vc");
    set_str(c.small_lucia, sizeof(c.small_lucia), "lucia_vc");
    set_str(c.small_both, sizeof(c.small_both), "both_vc");
    c.small_text = 1;
    c.discord_pipe = -1;
    c.start_with_windows = -1;
    c.prioritize_over_medal = -1;
    set_str(c.details_template, sizeof(c.details_template),
            DEFAULT_DETAILS_TEMPLATE);
    set_str(c.language, sizeof(c.language), "auto");

    // Portable config next to the executable first, then the per-user
    // config in LocalAppData overrides it. This keeps every Windows
    // account independent even when the executable folder is shared.
    char dir[1024], path[1200];
    exe_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\config.ini", dir);
    char *txt = read_file(path, NULL);
    if (txt) { apply_config_text(&c, txt); free(txt); }
    ensure_user_config();
    state_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\config.ini", dir);
    txt = read_file(path, NULL);
    if (txt) { apply_config_text(&c, txt); free(txt); }

    if (!strcmp(c.large_image, "gta6"))
        set_str(c.large_image, sizeof(c.large_image), "gta6_cover");
    if (!strcmp(c.small_jason, "jason"))
        set_str(c.small_jason, sizeof(c.small_jason), "jason_vc");
    if (!strcmp(c.small_lucia, "lucia"))
        set_str(c.small_lucia, sizeof(c.small_lucia), "lucia_vc");
    if (!c.large_text[0])
        set_str(c.large_text, sizeof(c.large_text), "Grand Theft Auto VI");
    if (!strcmp(c.small_both, "both"))
        set_str(c.small_both, sizeof(c.small_both), "both_vc");
    return c;
}


// Per-user Windows sign-in startup.
// The companion is the watcher: Windows starts it silently at sign-in,
// it waits in the notification area at below-normal priority, and the
// existing state-file polling publishes the presence as soon as the
// game plugin starts writing. No code is injected into the game to
// launch anything, and no extra watcher process is needed.
static int update_user_config_value(const char *key, const char *value) {
    char dir[1024], path[1200], tmp_path[1300];
    state_dir(dir, sizeof(dir));
#ifdef _WIN32
    CreateDirectoryA(dir, NULL);
#endif
    snprintf(path, sizeof(path), "%s\\config.ini", dir);
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    char *txt = read_file(path, NULL);
    FILE *out = fopen(tmp_path, "wb");
    if (!out) { free(txt); return 0; }
    int written = 0;
    if (txt) {
        char *save = NULL;
        for (char *line = strtok_r(txt, "\n", &save); line;
             line = strtok_r(NULL, "\n", &save)) {
            size_t n = strlen(line);
            if (n && line[n - 1] == '\r') line[n - 1] = 0;
            char probe[1400];
            snprintf(probe, sizeof(probe), "%s", line);
            trim(probe);
            char *eq = strchr(probe, '=');
            int is_key = 0;
            if (eq) {
                *eq = 0;
                trim(probe);
                is_key = !strcmp(probe, key);
            }
            if (is_key) {
                if (!written) {
                    char entry[512];
                    snprintf(entry, sizeof(entry), "%s=%s\n", key, value);
                    fputs(entry, out);
                    written = 1;
                }
                // Drop duplicate entries for the same key.
            } else {
                fputs(line, out);
                fputs("\n", out);
            }
        }
        free(txt);
    }
    if (!written) {
        char entry[512];
        snprintf(entry, sizeof(entry), "%s=%s\n", key, value);
        fputs(entry, out);
    }
    if (fclose(out) != 0) {
#ifdef _WIN32
        DeleteFileA(tmp_path);
#endif
        return 0;
    }
#ifdef _WIN32
    if (!MoveFileExA(tmp_path, path, 0x1 | 0x8)) { // replace, write-through
        DeleteFileA(tmp_path);
        return 0;
    }
#else
    if (rename(tmp_path, path) != 0) return 0;
#endif
    return 1;
}

#ifdef _WIN32
#define AUTOSTART_VALUE_NAME L"GTA6RichPresence"
#define AUTOSTART_RUN_KEY \
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
typedef LONG (__stdcall *RegOpenKeyExWFn)(void *, const unsigned short *,
                                          DWORD, DWORD, void **);
typedef LONG (__stdcall *RegQueryValueExWFn)(void *, const unsigned short *,
                                             DWORD *, DWORD *,
                                             unsigned char *, DWORD *);
typedef LONG (__stdcall *RegSetValueExWFn)(void *, const unsigned short *,
                                           DWORD, DWORD,
                                           const unsigned char *, DWORD);
typedef LONG (__stdcall *RegDeleteValueWFn)(void *, const unsigned short *);
typedef LONG (__stdcall *RegCloseKeyFn)(void *);
typedef struct {
    RegOpenKeyExWFn open;
    RegQueryValueExWFn query;
    RegSetValueExWFn set;
    RegDeleteValueWFn del;
    RegCloseKeyFn close;
} RegistryApi;
static int registry_api(RegistryApi *api) {
    // Loaded dynamically so the executable gains no new import.
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    if (!advapi) return 0;
    api->open = (RegOpenKeyExWFn)GetProcAddress(advapi, "RegOpenKeyExW");
    api->query = (RegQueryValueExWFn)GetProcAddress(advapi, "RegQueryValueExW");
    api->set = (RegSetValueExWFn)GetProcAddress(advapi, "RegSetValueExW");
    api->del = (RegDeleteValueWFn)GetProcAddress(advapi, "RegDeleteValueW");
    api->close = (RegCloseKeyFn)GetProcAddress(advapi, "RegCloseKey");
    return api->open && api->query && api->set && api->del && api->close;
}
static int autostart_command(unsigned short *out, int cap) {
    unsigned short exe[1400];
    DWORD n = GetModuleFileNameW(NULL, exe, 1400);
    if (!n || n >= 1400) return 0;
    // Quoted path plus an explicit silent-background flag.
    const unsigned short *suffix = L"\" --background";
    int need = 1 + (int)n + 15;
    if (need >= cap) return 0;
    int o = 0;
    out[o++] = '"';
    for (DWORD i = 0; i < n; i++) out[o++] = exe[i];
    for (int i = 0; suffix[i]; i++) out[o++] = suffix[i];
    out[o] = 0;
    return 1;
}
static int autostart_is_enabled(void) {
    RegistryApi api;
    if (!registry_api(&api)) return 0;
    void *key = NULL;
    // HKEY_CURRENT_USER, KEY_QUERY_VALUE.
    if (api.open((void *)(unsigned long long)0x80000001ULL,
                 AUTOSTART_RUN_KEY, 0, 0x0001, &key) != 0)
        return 0;
    unsigned short value[1600], expected[1600];
    DWORD type = 0, bytes = sizeof(value);
    LONG rc = api.query(key, AUTOSTART_VALUE_NAME, NULL, &type,
                        (unsigned char *)value, &bytes);
    api.close(key);
    if (rc != 0 || (type != 1 && type != 2) || bytes < 2) return 0;
    value[(bytes / 2) < 1599 ? (bytes / 2) : 1599] = 0;
    if (!autostart_command(expected, 1600)) return 0;
    // Exact match only: a stale path from a moved executable is not
    // reported as enabled, and is repaired on the next normal launch
    // when the saved preference is on.
    for (int i = 0; ; i++) {
        unsigned short a = value[i], b = expected[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned short)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (unsigned short)(b + 32);
        if (a != b) return 0;
        if (!a) return 1;
    }
}
static int autostart_set_registry(int enabled) {
    RegistryApi api;
    if (!registry_api(&api)) return 0;
    void *key = NULL;
    // HKEY_CURRENT_USER, KEY_SET_VALUE. Per-user only, no admin rights.
    if (api.open((void *)(unsigned long long)0x80000001ULL,
                 AUTOSTART_RUN_KEY, 0, 0x0002, &key) != 0)
        return 0;
    LONG rc;
    if (enabled) {
        unsigned short command[1600];
        if (!autostart_command(command, 1600)) { api.close(key); return 0; }
        int len = 0;
        while (command[len]) len++;
        rc = api.set(key, AUTOSTART_VALUE_NAME, 0, 1, // REG_SZ
                     (const unsigned char *)command,
                     (DWORD)(len + 1) * 2);
    } else {
        rc = api.del(key, AUTOSTART_VALUE_NAME);
        if (rc == 2) rc = 0; // already absent
    }
    api.close(key);
    return rc == 0;
}
static int g_start_with_windows = -1;
static void apply_startup_preference(int preference) {
    // First run of V1.4, including existing V1.3 users whose config has
    // no key yet: enable once and persist it. A saved off is respected
    // forever after; it is never re-enabled by later launches/updates.
    if (preference < 0) {
        preference = 1;
        update_user_config_value("start_with_windows", "on");
        printf("[Startup] Start with Windows enabled (first V1.4 launch). "
               "Toggle it from the tray menu to disable.\n");
    }
    g_start_with_windows = preference;
    if (autostart_set_registry(preference)) {
        printf("[Startup] Start with Windows: %s.\n",
               preference ? "on (silent tray watcher at sign-in)" : "off");
    } else {
        printf("[Startup] WARNING: could not %s the per-user Windows "
               "sign-in entry.\n", preference ? "create" : "remove");
    }
}
static int toggle_start_with_windows(void) {
    int enable = !autostart_is_enabled();
    if (!update_user_config_value("start_with_windows",
                                  enable ? "on" : "off"))
        printf("[Startup] WARNING: could not save the startup preference.\n");
    g_start_with_windows = enable;
    int ok = autostart_set_registry(enable);
    printf("[Startup] Start with Windows %s by tray menu%s.\n",
           enable ? "enabled" : "disabled", ok ? "" : " (registry update failed)");
    return enable;
}

// Medal priority mode.
// Discord RPC has no documented priority field for competing local
// activities. In practice the most recently updated activity is the
// one shown, so while Medal.exe is running the companion refreshes
// the unchanged activity at the existing 20-second minimum interval.
// Detection lives only in this below-normal-priority companion
// process, never in the game plugin, and runs at most every
// 30 seconds. Nothing changes when Medal is closed.
static int g_prioritize_over_medal = 1;
static int g_medal_preference_applied = 0;
static int g_medal_running = -1; // -1 unknown, 0 absent, 1 running
static long long g_medal_last_check = 0;
static void apply_medal_priority_preference(int preference) {
    if (g_medal_preference_applied) return;
    g_medal_preference_applied = 1;
    if (preference < 0) {
        // Default on: the mode is inert unless Medal is detected.
        // Persist it once so a later off choice is unambiguous and
        // is respected by restarts and updates.
        preference = 1;
        update_user_config_value("prioritize_over_medal", "on");
        printf("[Medal] Prioritize over Medal enabled by default. "
               "Toggle it from the tray menu to disable.\n");
    }
    g_prioritize_over_medal = preference;
    printf("[Medal] Priority mode %s.\n", preference ? "on" : "off");
}
static int toggle_medal_priority(void) {
    int enable = !g_prioritize_over_medal;
    if (!update_user_config_value("prioritize_over_medal",
                                  enable ? "on" : "off"))
        printf("[Medal] WARNING: could not save the priority preference.\n");
    g_prioritize_over_medal = enable;
    if (enable) {
        // Recheck on the next in-game loop instead of waiting for
        // the regular 30-second detection interval.
        g_medal_running = -1;
        g_medal_last_check = 0;
    }
    printf("[Medal] Priority mode %s by tray menu.\n",
           enable ? "on" : "off");
    return enable;
}
static int ascii_equal_ignore_case(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
    }
    return *a == *b;
}
static int medal_process_running(void) {
    HANDLE snap = CreateToolhelp32Snapshot(0x2, 0); // TH32CS_SNAPPROCESS
    if (snap == INVALID_HANDLE_VALUE) return -1;
    PROCESSENTRY32A pe;
    memset(&pe, 0, sizeof(pe));
    pe.dwSize = sizeof(pe);
    typedef BOOL (__stdcall *Process32Fn)(HANDLE, PROCESSENTRY32A *);
    HANDLE kernel32 = GetModuleHandleA("kernel32.dll");
    Process32Fn process_first = kernel32
        ? (Process32Fn)GetProcAddress(kernel32, "Process32First") : NULL;
    Process32Fn process_next = kernel32
        ? (Process32Fn)GetProcAddress(kernel32, "Process32Next") : NULL;
    if (!process_first || !process_next) { CloseHandle(snap); return -1; }
    int found = 0;
    if (process_first(snap, &pe)) {
        do {
            if (ascii_equal_ignore_case(pe.szExeFile, "Medal.exe")) {
                found = 1;
                break;
            }
        } while (process_next(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}
static int update_medal_detection(long long now) {
    if (!g_prioritize_over_medal) return 0;
    if (g_medal_last_check && now - g_medal_last_check < 30)
        return g_medal_running == 1;
    g_medal_last_check = now;
    int running = medal_process_running();
    if (running < 0) return g_medal_running == 1; // keep last known state
    if (running != g_medal_running) {
        g_medal_running = running;
        printf("[Medal] Medal %s.\n", running
               ? "detected: refreshing the activity every 20 seconds "
                 "while in game"
               : "no longer detected: normal refresh resumed");
    }
    return running;
}
#endif

static int valid_label(const char *s);
static int road_label(const char *s);
// Places
typedef struct { float x, y; char *name, *district, *area; int named; } Place;
static Place *g_places = NULL;
static int g_nplaces = 0;

static void parse_places(char *txt) {
    int cap = 8192;
    g_places = (Place *)malloc(sizeof(Place) * cap);
    g_nplaces = 0;
    char *save = NULL;
    for (char *line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        size_t ln = strlen(line);
        if (ln && line[ln-1] == '\r') line[ln-1] = 0;
        if (!*line || line[0] == '#') continue;
        // TSV split, keeping empty fields.
        char *f[5]; int nf = 0;
        char *start = line;
        for (char *p = line; ; p++) {
            if (*p == '\t' || *p == 0) {
                int last = (*p == 0);
                *p = 0;
                if (nf < 5) f[nf++] = start;
                if (last) break;
                start = p + 1;
            }
        }
        if (nf < 5) continue;
        char *end;
        float x = strtof(f[0], &end); if (end == f[0]) continue;
        float y = strtof(f[1], &end); if (end == f[1]) continue;
        char *name = f[2];
        while (*name == '"') name++;
        size_t nn = strlen(name);
        while (nn && name[nn-1] == '"') name[--nn] = 0;
        if (g_nplaces >= cap) { cap *= 2; g_places = (Place *)realloc(g_places, sizeof(Place) * cap); }
        g_places[g_nplaces].x = x;
        g_places[g_nplaces].y = y;
        g_places[g_nplaces].name = xstrdup(name);
        g_places[g_nplaces].district = xstrdup(f[3]);
        g_places[g_nplaces].area = xstrdup(f[4]);
        g_places[g_nplaces].named = valid_label(g_places[g_nplaces].name);
        g_nplaces++;
    }
}
static void load_places(void) {
    char dir[1024], path[1200];
    exe_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s\\locations.tsv", dir);
    char *txt = read_file(path, NULL);
    if (!txt) {
        state_dir(dir, sizeof(dir));
        snprintf(path, sizeof(path), "%s\\locations.tsv", dir);
        txt = read_file(path, NULL);
    }
    if (!txt) txt = xstrdup(LOCATIONS_TXT);
    parse_places(txt);
    free(txt);
}
// The gtadb database distinguishes the landmark, the district and the
// area. The displayed phrase prefers "city, precise place", then the
// district if no named landmark is nearby.
typedef struct {
    char city[128];
    char district[128];
    char landmark[256];
    char place[256];
    char place_phrase[320];
} Resolved;

// Some landmarks in the database have no usable name.
static int valid_label(const char *s) {
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return 0;
    if (!strcmp(s, "?") || !strcmp(s, "??") || !strcmp(s, "Unknown") ||
        !strcmp(s, "unknown") || !strcmp(s, "Inconnu"))
        return 0;
    return 1;
}
static int ends_with(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && !strcmp(s + a - b, suffix);
}
static int contains(const char *s, const char *sub) { return strstr(s, sub) != NULL; }
// Road names are not shown as districts.
static int road_label(const char *s) {
    static const char *roads[] = {
        " Ave", " St", " Blvd", " Rd", " Ln", " Dr", " Hwy", " Cswy",
        " Cir", " Ct", " Way", "Route ", "I-", "US-", "SR-", NULL
    };
    for (int i = 0; roads[i]; i++)
        if (contains(s, roads[i])) return 1;
    return 0;
}
static int is_vice_city_area(const char *area) {
    static const char *areas[] = {
        "Vice Beach", "Vice City", "Vice Sity", "Vice CIty", "Vice BEach",
        "Ocean Beach Vice Beach", "Vice-Dale County", "Starfish Island",
        "Stafish Island", "Port Vice City", "Vice City International Airport",
        "Southside", "Rockridge", "Salton", "Balsero", "Little Cuba",
        "Peacock Bay", "Bayside", NULL
    };
    for (int i = 0; areas[i]; i++)
        if (!strcmp(area, areas[i])) return 1;
    return 0;
}
// Parent city and matching French locative form.
static void city_of(const char *area, char *city, size_t vcap,
                    char *loc, size_t lcap) {
    if (is_vice_city_area(area)) {
        snprintf(city, vcap, "Vice City");
        snprintf(loc, lcap, "%s", FR_LOC_VICE_CITY);
        return;
    }
    if (ends_with(area, " County")) {
        char base[128];
        snprintf(base, sizeof(base), "%s", area);
        base[strlen(base) - 7] = 0;
        snprintf(city, vcap, "Leonida");
        snprintf(loc, lcap, FR_LOC_COUNTY, base);
        return;
    }
    if (contains(area, "Leonard County") || contains(area, "Mariana County")) {
        const char *base = contains(area, "Leonard") ? "Leonard" : "Mariana";
        snprintf(city, vcap, "Leonida");
        snprintf(loc, lcap, FR_LOC_COUNTY, base);
        return;
    }
    if (!*area || !strcmp(area, "Leonida")) {
        snprintf(city, vcap, "Leonida");
        snprintf(loc, lcap, "%s", FR_LOC_LEONIDA);
        return;
    }
    if (!strcmp(area, "Mount Kalaga National Park")) {
        snprintf(city, vcap, "Mount Kalaga");
        snprintf(loc, lcap, "%s", FR_LOC_MOUNT_KALAGA);
        return;
    }
    snprintf(city, vcap, "%s", area);
    if (ends_with(area, " Islands") || ends_with(area, " Keys"))
        snprintf(loc, lcap, FR_LOC_ISLANDS, area);
    else if (ends_with(area, " Island") || ends_with(area, " Key") ||
             ends_with(area, " Cay"))
        snprintf(loc, lcap, FR_LOC_ISLAND, area);
    else
        snprintf(loc, lcap, FR_LOC_AT, area);
}
// Displayable district, or an empty string if no reliable district.
static void district_of(const char *district, const char *area,
                        const char *city, char *out, size_t cap) {
    out[0] = 0;
    if (valid_label(district) && !road_label(district) &&
        strcmp(district, city) && strcmp(district, "Vice City")) {
        snprintf(out, cap, "%s", district);
        return;
    }
    if (!strcmp(area, "Port Vice City") || !strcmp(area, "Starfish Island") ||
        !strcmp(area, "Vice Beach") || !strcmp(area, "Southside") ||
        !strcmp(area, "Rockridge") || !strcmp(area, "Salton") ||
        !strcmp(area, "Balsero") || !strcmp(area, "Little Cuba") ||
        !strcmp(area, "Peacock Bay") || !strcmp(area, "Bayside"))
        snprintf(out, cap, "%s", area);
    else if (!strcmp(area, "Ocean Beach Vice Beach"))
        snprintf(out, cap, "Ocean Beach");
}
static void finish_resolved(Resolved *r, const char *city_locative) {
    if (!r->district[0]) snprintf(r->district, sizeof(r->district), "%s", r->city);
    snprintf(r->place, sizeof(r->place), "%s", r->landmark[0] ? r->landmark : r->district);
    if (r->landmark[0] && strcmp(r->landmark, r->city)) {
        snprintf(r->place_phrase, sizeof(r->place_phrase), "%s, %s", city_locative, r->landmark);
    } else if (!strcmp(r->district, r->city)) {
        snprintf(r->place_phrase, sizeof(r->place_phrase), "%s", city_locative);
    } else if (contains(r->district, r->city)) {
        // Avoid repeating the city in the district name.
        snprintf(r->place_phrase, sizeof(r->place_phrase), FR_LOC_AT, r->district);
    } else {
        snprintf(r->place_phrase, sizeof(r->place_phrase), "%s, %s", city_locative, r->district);
    }
}
static void resolve_from(Resolved *r, const char *landmark,
                         const char *district, const char *area) {
    char city_locative[192];
    memset(r, 0, sizeof(*r));
    if (valid_label(landmark)) snprintf(r->landmark, sizeof(r->landmark), "%s", landmark);
    city_of(area, r->city, sizeof(r->city), city_locative, sizeof(city_locative));
    district_of(district, area, r->city, r->district, sizeof(r->district));
    finish_resolved(r, city_locative);
}
typedef struct { char *district, *area; double cx, cy; } DistrictCenter;
static DistrictCenter *g_districts = NULL;
static int g_ndistricts = 0;
// Built once at startup: the old code rebuilt this aggregation with
// allocations and string comparisons on every resolve() call.
static void build_district_centers(void) {
    typedef struct { char *district, *area; double sx, sy; int n; } Agg;
    Agg *agg = NULL; int nagg = 0, acap = 0;
    for (int i = 0; i < g_nplaces; i++) {
        Place *pl = &g_places[i];
        if (!valid_label(pl->district) || road_label(pl->district)) continue;
        int j;
        for (j = 0; j < nagg; j++)
            if (!strcmp(agg[j].district, pl->district) && !strcmp(agg[j].area, pl->area)) break;
        if (j == nagg) {
            if (nagg >= acap) { acap = acap ? acap * 2 : 256; agg = (Agg *)realloc(agg, sizeof(Agg) * acap); }
            agg[nagg].district = pl->district; agg[nagg].area = pl->area;
            agg[nagg].sx = agg[nagg].sy = 0; agg[nagg].n = 0; nagg++;
        }
        agg[j].sx += pl->x; agg[j].sy += pl->y; agg[j].n++;
    }
    g_districts = (DistrictCenter *)malloc(sizeof(DistrictCenter) * (nagg ? nagg : 1));
    g_ndistricts = nagg;
    for (int j = 0; j < nagg; j++) {
        g_districts[j].district = agg[j].district;
        g_districts[j].area = agg[j].area;
        g_districts[j].cx = agg[j].sx / agg[j].n;
        g_districts[j].cy = agg[j].sy / agg[j].n;
    }
    free(agg);
}
// Resolve coordinates to a displayable place.
static void resolve(float x, float y, Resolved *r) {
    int best = -1; float bd = 0;
    int best_named = -1; float bnd = 0;
    for (int i = 0; i < g_nplaces; i++) {
        float dx = g_places[i].x - x, dy = g_places[i].y - y;
        float d = dx * dx + dy * dy;
        if (best < 0 || d < bd) { best = i; bd = d; }
        if (g_places[i].named && (best_named < 0 || d < bnd)) {
            best_named = i; bnd = d;
        }
    }
    // Very close named landmark.
    if (best_named >= 0 && sqrtf(bnd) <= 120.0f) {
        Place *p = &g_places[best_named];
        if (!*p->area && !valid_label(p->district) && best >= 0 &&
            best != best_named && sqrtf(bd) <= 450.0f) {
            // Landmark without an area: reuse the area of the nearest neighboring place.
            Place *q = &g_places[best];
            resolve_from(r, p->name, q->district, q->area);
        } else {
            resolve_from(r, p->name, p->district, p->area);
        }
        return;
    }
    // Nearby unnamed landmark: use its district.
    if (best >= 0 && sqrtf(bd) <= 450.0f) {
        Place *p = &g_places[best];
        char q[128], city[128], loc[192];
        city_of(p->area, city, sizeof(city), loc, sizeof(loc));
        district_of(p->district, p->area, city, q, sizeof(q));
        if (q[0] || sqrtf(bd) <= 120.0f) {
            resolve_from(r, NULL, p->district, p->area);
            return;
        }
        if (best_named >= 0 && sqrtf(bnd) <= 450.0f) {
            Place *n = &g_places[best_named];
            resolve_from(r, NULL, n->district, n->area);
            return;
        }
    }
    // Otherwise, use the center of the nearest district. District
    // centers are precomputed once (see build_district_centers).
    int bi = -1; double bdd = 0;
    for (int j = 0; j < g_ndistricts; j++) {
        double dx = g_districts[j].cx - x, dy = g_districts[j].cy - y;
        double d = dx * dx + dy * dy;
        if (bi < 0 || d < bdd) { bi = j; bdd = d; }
    }
    if (bi >= 0) {
        resolve_from(r, NULL, g_districts[bi].district, g_districts[bi].area);
    } else {
        memset(r, 0, sizeof(*r));
        snprintf(r->city, sizeof(r->city), "Leonida");
        snprintf(r->district, sizeof(r->district), "Leonida");
        snprintf(r->place, sizeof(r->place), "Leonida");
        snprintf(r->place_phrase, sizeof(r->place_phrase), "%s", FR_LOC_SOMEWHERE);
    }
}

// Place phrase in the current language. French keeps its locative
// forms; other languages use "city, place". This is what the
// {place_phrase} config placeholder expands to.
static void format_place_phrase(const Lang *lang, const Resolved *r,
                                char *out, size_t cap) {
    if (!strcmp(lang->code, "fr"))
        snprintf(out, cap, "%s", r->place_phrase);
    else if (strcmp(r->place, r->city))
        snprintf(out, cap, "%s, %s", r->city, r->place);
    else
        snprintf(out, cap, "%s", r->city);
}
static void format_roaming(const Lang *lang, const Resolved *r, char *out, size_t cap) {
    char place[512];
    format_place_phrase(lang, r, place, sizeof(place));
    replace_all(lang->roaming, "{place}", place, out, cap);
}
static void format_mission(const Lang *lang, const char *mission, int chapter,
                           char *out, size_t cap) {
    (void)chapter;
    if (!mission || !*mission) { snprintf(out, cap, "%s", lang->mission_only); return; }
    replace_all(lang->mission, "{mission}", mission, out, cap);
}

// Small image hover text: always in English, whatever the game
// language.
static void format_playing_as(const char *character, char *out, size_t cap) {
    snprintf(out, cap, "Playing as %s", character);
}

// State written by the plugin
typedef struct {
    long long ts; int in_game; char character[64]; float x, y;
    int in_mission; char mission[160]; int chapter; char language_code[16];
} State;
static void json_text(const char *txt, const char *key, char *out, size_t cap) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(txt, pat);
    out[0] = 0;
    if (!p) return;
    p += strlen(pat);
    while (*p == ':' || *p == ' ' || *p == '"') p++;
    size_t o = 0;
    while (*p && *p != '"' && o + 1 < cap) {
        if (*p == '\\' && p[1]) p++;
        out[o++] = *p++;
    }
    out[o] = 0;
}
static int json_num(const char *txt, const char *key, double *out) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(txt, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ':' || *p == ' ') p++;
    char *end;
    double v = strtod(p, &end);
    if (end == p) return 0;
    *out = v;
    return 1;
}
enum { STATE_ABSENT = 0, STATE_OK = 1, STATE_UNREADABLE = 2 };
static void state_path(char *out, size_t cap) {
    char dir[1024];
    state_dir(dir, sizeof(dir));
    snprintf(out, cap, "%s\\state.json", dir);
}
static int read_state_from(const char *path, State *st) {
    // Static buffer: this runs every two seconds, no allocation.
    static char txt[4096];
    FILE *f = fopen(path, "rb");
    if (!f) return STATE_ABSENT;
    size_t got = fread(txt, 1, sizeof(txt) - 1, f);
    fclose(f);
    txt[got] = 0;
    if (!got) return STATE_UNREADABLE;
    double ts, x, y;
    int ok = json_num(txt, "ts", &ts) && json_num(txt, "x", &x) && json_num(txt, "y", &y);
    if (ok) {
        st->ts = (long long)ts; st->x = (float)x; st->y = (float)y;
        st->in_game = strstr(txt, "\"in_game\":true") != NULL;
        st->in_mission = strstr(txt, "\"in_mission\":true") != NULL;
        double chapter = 0;
        json_num(txt, "chapter", &chapter);
        st->chapter = (int)chapter;
        json_text(txt, "character", st->character, sizeof(st->character));
        if (!st->character[0]) snprintf(st->character, sizeof(st->character), "unknown");
        json_text(txt, "mission", st->mission, sizeof(st->mission));
        json_text(txt, "language_code", st->language_code, sizeof(st->language_code));
    }
    return ok ? STATE_OK : STATE_UNREADABLE;
}
static int read_state(State *st) {
    char path[1200];
    state_path(path, sizeof(path));
    return read_state_from(path, st);
}

// Building Discord messages
static void esc(const char *s, char *out, size_t cap) {
    size_t o = 0;
    for (const char *p = s; *p && o + 2 < cap; p++) {
        if (*p == '\\' || *p == '"') out[o++] = '\\';
        out[o++] = *p;
    }
    out[o] = 0;
}
// Discord activity: place text, session start in Unix seconds, and
// images with their hover text.
static void build_activity(const char *details, const char *state,
                           long long start_sec,
                           const char *assets_json, char *out, size_t cap) {
    char ed[1200], es[600], state_json[700] = "";
    esc(details, ed, sizeof(ed));
    if (state && *state) {
        esc(state, es, sizeof(es));
        snprintf(state_json, sizeof(state_json), ",\"state\":\"%s\"", es);
    }
    snprintf(out, cap,
             "{\"type\":0,\"details\":\"%s\"%s,\"timestamps\":{\"start\":%lld}%s,\"instance\":false}",
             ed, state_json, start_sec, assets_json);
}
static void build_set_activity_payload(unsigned long pid, const char *activity_json,
                                       long long now, unsigned long nonce_n,
                                       char *out, size_t cap) {
    snprintf(out, cap,
             "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%lu,\"activity\":%s},"
             "\"nonce\":\"gta6rp-%lld-%lu\"}",
             pid, activity_json, now, nonce_n);
}

// Activities used by the connection test.
static void build_test_activity(int step, long long start_sec, char *out, size_t cap) {
    if (step == 1)
        snprintf(out, cap, "{\"type\":0,\"details\":\"Test GTA VI\"}");
    else if (step == 2)
        snprintf(out, cap,
                 "{\"type\":0,\"details\":\"Test GTA VI\","
                 "\"timestamps\":{\"start\":%lld}}", start_sec);
    else if (step == 3)
        snprintf(out, cap,
                 "{\"type\":0,\"details\":\"Test GTA VI\","
                 "\"timestamps\":{\"start\":%lld},"
                 "\"assets\":{\"large_image\":\"gta6_cover\",\"small_image\":\"jason_vc\"}}",
                 start_sec);
    else {
        char roaming[512], mission_line[512], hover[256], hover_esc[512], assets[1024];
        Resolved test_place;
        memset(&test_place, 0, sizeof(test_place));
        snprintf(test_place.city, sizeof(test_place.city), "Vice City");
        snprintf(test_place.place, sizeof(test_place.place), "Tennis Courts");
        snprintf(test_place.place_phrase, sizeof(test_place.place_phrase),
                 "\xc3\xa0 Vice City, Tennis Courts");
        format_roaming(L(), &test_place, roaming, sizeof(roaming));
        format_mission(L(), "What's in the Bag?", 2, mission_line, sizeof(mission_line));
        format_playing_as("Jason", hover, sizeof(hover));
        esc(hover, hover_esc, sizeof(hover_esc));
        snprintf(assets, sizeof(assets),
                 ",\"assets\":{\"large_image\":\"gta6_cover\","
                 "\"large_text\":\"Grand Theft Auto VI\","
                 "\"small_image\":\"jason_vc\",\"small_text\":\"%s\"}",
                 hover_esc);
        (void)roaming;
        build_activity(mission_line, "", start_sec, assets, out, cap);
    }
}

// Discord IPC connection
#ifdef _WIN32
static HANDLE g_pipe = INVALID_HANDLE_VALUE;
static int g_pipe_index = -1;
static volatile int g_handshake_state = 0; // 0 pending, 1 OK, -1 refused, -2 pipe closed
static volatile int g_activity_answered = 0;
static long long g_last_activity_sent = 0;
static int g_activity_timeout_logged = 0;
static int g_privacy_hint_logged = 0;
static unsigned long g_nonce_counter = 0;
static volatile int g_response_count = 0;   // SET_ACTIVITY responses received
static volatile int g_last_response_error = 0;
static volatile int g_reader_generation = 0;
static volatile long g_write_lock = 0;


static void log_line(const char *msg) { printf("%s\n", msg); }
// Extract a text value from a Discord JSON response.
static int json_str(const char *txt, const char *key, char *out, size_t cap) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char *p = strstr(txt, pat);
    if (!p) { // variant with a space after the colon
        snprintf(pat, sizeof(pat), "\"%s\": \"", key);
        p = strstr(txt, pat);
        if (!p) return 0;
    }
    p += strlen(pat);
    size_t o = 0;
    while (*p && *p != '"' && o + 1 < cap) {
        if (*p == '\\' && p[1]) p++;
        out[o++] = *p++;
    }
    out[o] = 0;
    return 1;
}
static void handle_discord_frame(unsigned opcode, const char *payload) {
    char cmd[64] = "", evt[64] = "", nonce[64] = "", msg[512] = "";
    json_str(payload, "cmd", cmd, sizeof(cmd));
    json_str(payload, "evt", evt, sizeof(evt));
    json_str(payload, "nonce", nonce, sizeof(nonce));
    char line[1600];
    if (opcode == 2) {
        snprintf(line, sizeof(line),
                 "[Discord] Discord closed the IPC connection (CLOSE opcode): %s", payload);
        log_line(line);
        g_handshake_state = -2;
        return;
    }
    if (!strcmp(evt, "READY")) {
        char user[128] = "";
        json_str(payload, "username", user, sizeof(user));
        if (user[0])
            snprintf(line, sizeof(line),
                     "[Discord] Handshake OK: connected to Discord as %s.", user);
        else
            snprintf(line, sizeof(line), "[Discord] Handshake OK: connected to Discord.");
        log_line(line);
        g_handshake_state = 1;
        return;
    }
    if (!strcmp(evt, "ERROR")) {
        double code = 0;
        json_num(payload, "code", &code);
        json_str(payload, "message", msg, sizeof(msg));
        if (!strcmp(cmd, "SET_ACTIVITY")) {
            snprintf(line, sizeof(line),
                     "[Discord] SET_ACTIVITY REJECTED by Discord: code %d, message '%s' (nonce %s).",
                     (int)code, msg[0] ? msg : "?", nonce[0] ? nonce : "?");
            log_line(line);
            log_line("[Discord] Hints: unknown client_id or assets not yet propagated "
                     "on Discord's side (wait a few minutes after uploading the images), "
                     "or an asset name different from jason_vc/lucia_vc/both_vc/gta6_cover in config.ini.");
            g_activity_answered = 1;
            g_last_response_error = 1;
            g_response_count++;
        } else {
            snprintf(line, sizeof(line),
                     "[Discord] Handshake REJECTED by Discord: code %d, message '%s'.",
                     (int)code, msg[0] ? msg : "?");
            log_line(line);
            log_line("[Discord] Hints: invalid client_id in config.ini, or Discord application "
                     "not yet propagated. Check the ID at discord.com/developers.");
            g_handshake_state = -1;
        }
        return;
    }
    if (!strcmp(cmd, "SET_ACTIVITY")) {
        // Routine success is not logged every time: over a long
        // session that meant thousands of synchronous log writes.
        static int ok_logged = 0;
        if (!ok_logged) {
            ok_logged = 1;
            snprintf(line, sizeof(line),
                     "[Discord] Presence accepted by Discord (SET_ACTIVITY OK, nonce %s).",
                     nonce[0] ? nonce : "?");
            log_line(line);
        }
        g_activity_answered = 1;
        g_last_response_error = 0;
        g_response_count++;
        if (!g_privacy_hint_logged) {
            g_privacy_hint_logged = 1;
            log_line("[Discord] If nothing shows on your profile despite this: "
                     "the Discord desktop client must be running and signed in to the same account, "
                     "and activity sharing must be allowed in the privacy "
                     "settings.");
        }
        return;
    }
    snprintf(line, sizeof(line), "[Discord] IPC response received (cmd=%s, evt=%s).",
             cmd[0] ? cmd : "?", evt[0] ? evt : "-");
    log_line(line);
}
static int read_exact(HANDLE h, HANDLE ev, char *buf, unsigned n, unsigned *done_out) {
    // Overlapped read: it does not block writes from the main thread.
    // The loop reassembles frames received in several chunks.
    unsigned done = 0;
    if (!ev) { if (done_out) *done_out = 0; return 0; }
    while (done < n) {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        ov.hEvent = ev;
        DWORD got = 0;
        BOOL ok = ReadFile(h, buf + done, n - done, &got, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            WaitForSingleObject(ev, INFINITE);
            ok = GetOverlappedResult(h, &ov, &got, 0);
        }
        if (!ok || got == 0) {
            if (done_out) *done_out = done;
            return 0;
        }
        done += got;
    }
    if (done_out) *done_out = done;
    return 1;
}
static unsigned long g_last_write_error = 0;
static int write_frame_to(HANDLE h, unsigned opcode, const char *payload) {
    // Header and payload are written as a single block, under lock.
    unsigned len = (unsigned)strlen(payload); // UTF-8 bytes, not characters
    static char frame_buf[8192];
    if (8 + len > sizeof(frame_buf)) return 0;
    char *frame = frame_buf;
    if (!frame) { g_last_write_error = 0; return 0; }
    while (__sync_lock_test_and_set(&g_write_lock, 1)) Sleep(1); // atomic, no import
    unsigned hdr[2] = { opcode, len };
    memcpy(frame, hdr, 8);
    memcpy(frame + 8, payload, len);
    // Routine frames are not logged: synchronous log writes on every
    // presence update can disturb a long game session.
    // Overlapped write with completion wait, compatible with the read.
    DWORD written = 0;
    static HANDLE ev = NULL;
    if (!ev) ev = CreateEventA(NULL, 1, 0, NULL);
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = ev;
    BOOL wok = ev && WriteFile(h, frame, 8 + len, &written, &ov);
    if (ev && !wok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ev, 1000) == WAIT_OBJECT_0)
            wok = GetOverlappedResult(h, &ov, &written, 0);
        else { CancelIoEx(h, &ov); wok = 0; }
    }
    int ok = wok && written == 8 + len;
    if (!ok) g_last_write_error = GetLastError();
    __sync_lock_release(&g_write_lock);
    return ok;
}
static int write_frame(unsigned opcode, const char *payload) {
    return write_frame_to(g_pipe, opcode, payload);
}
typedef struct { HANDLE h; int generation; } ReaderArg;
static DWORD WINAPI reader_thread(LPVOID arg) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    ReaderArg *ra = (ReaderArg *)arg;
    HANDLE h = ra->h;
    int generation = ra->generation;
    free(ra);
    HANDLE ev = CreateEventA(NULL, 1, 0, NULL);
    // Continuously read Discord responses and PINGs.
    for (;;) {
        unsigned hdr[2];
        unsigned done = 0;
        if (!read_exact(h, ev, (char *)hdr, 8, &done)) {
            if (done)
                log_line("[Discord] Pipe closed in the middle of a frame header "
                         "(partial frame): reader thread finished.");
            break;
        }
        unsigned opcode = hdr[0], len = hdr[1];
        if (len > 65535) {
            char line[256];
            snprintf(line, sizeof(line),
                     "[Discord] Received frame too large (opcode %u, length %u): "
                     "cannot resynchronize, reader thread finished.",
                     opcode, len);
            log_line(line);
            break;
        }
        static char payload_buf[65536];
        char *payload = payload_buf;
        if (len && !read_exact(h, ev, payload, len, &done)) {
            char line[256];
            snprintf(line, sizeof(line),
                     "[Discord] Pipe closed in the middle of a frame (opcode %u, "
                     "%u/%u bytes received): reader thread finished.",
                     opcode, done, len);
            log_line(line);
            break;
        }
        payload[len] = 0;
        if (opcode == 3) { // PING: reply PONG with the same payload
            log_line("[Discord] PING received, sending PONG.");
            if (!write_frame_to(h, 4, payload)) {
                log_line("[Discord] Failed to send PONG: broken pipe, "
                         "reader thread finished.");
                break;
            }
        } else {
            handle_discord_frame(opcode, payload);
            if (opcode == 2) break;
        }
    }
    if (ev) CloseHandle(ev);
    // Only the current generation's reader reports a disconnect.
    if (generation == g_reader_generation) {
        if (g_handshake_state == 1 || g_handshake_state == 0)
            g_handshake_state = -2;
        log_line("[Discord] IPC pipe closed (Discord closed or restarted?). "
                 "Automatic reconnection on the next send.");
    }
    return 0;
}
static int discord_connect(const char *client_id) {
    char line[1024];
    log_line("[Discord] Looking for IPC pipe discord-ipc-0 to discord-ipc-9...");
    unsigned long last_err = 0;
    int first_pipe = g_discord_pipe >= 0 ? g_discord_pipe : 0;
    int last_pipe = g_discord_pipe >= 0 ? g_discord_pipe : 9;
    for (int i = first_pipe; i <= last_pipe; i++) {
        char path[64];
        snprintf(path, sizeof(path), "\\\\.\\pipe\\discord-ipc-%d", i);
        // Short timeout for each candidate pipe.
        if (!WaitNamedPipeA(path, 10)) {
            last_err = GetLastError();
            continue;
        }
        // FILE_FLAG_OVERLAPPED allows simultaneous reading and writing.
        HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            last_err = GetLastError();
            snprintf(line, sizeof(line),
                     "[Discord]   discord-ipc-%d: open refused (Windows error %lu).",
                     i, last_err);
            log_line(line);
            continue;
        }
        g_pipe = h;
        g_pipe_index = i;
        g_handshake_state = 0;
        snprintf(line, sizeof(line),
                 "[Discord] Pipe discord-ipc-%d found, sending handshake (client_id %s)...",
                 i, client_id);
        log_line(line);
        char eid[256], hs[512];
        esc(client_id, eid, sizeof(eid));
        snprintf(hs, sizeof(hs), "{\"v\":1,\"client_id\":\"%s\"}", eid);
        if (!write_frame(0, hs)) {
            snprintf(line, sizeof(line),
                     "[Discord] Failed to write handshake on discord-ipc-%d "
                     "(Windows error %lu).", i, g_last_write_error);
            log_line(line);
            CloseHandle(h);
            g_pipe = INVALID_HANDLE_VALUE;
            g_pipe_index = -1;
            continue;
        }
        ReaderArg *ra = (ReaderArg *)malloc(sizeof(ReaderArg));
        if (!ra) { CloseHandle(h); g_pipe = INVALID_HANDLE_VALUE; g_pipe_index = -1; return 0; }
        ra->h = h;
        ra->generation = ++g_reader_generation;
        HANDLE t = CreateThread(NULL, 0, reader_thread, ra, 0, NULL);
        if (t) CloseHandle(t);
        else { free(ra); CloseHandle(h); g_pipe = INVALID_HANDLE_VALUE; g_pipe_index = -1; return 0; }
        for (int w = 0; w < 30 && g_handshake_state == 0; w++) Sleep(100);
        if (g_handshake_state == 1) return 1;
        if (g_handshake_state == -1 || g_handshake_state == -2) {
            g_reader_generation++;
            CancelIoEx(h, NULL);
            CloseHandle(h);
            g_pipe = INVALID_HANDLE_VALUE;
            g_pipe_index = -1;
            return 0;
        }
        log_line("[Discord] No handshake response after 3 s: continuing anyway, "
                 "any response will show here. If this persists, is the Discord desktop "
                 "client running and signed in?");
        return 1;
    }
    snprintf(line, sizeof(line),
             "[Discord] No discord-ipc-* pipe found (last Windows error %lu).",
             last_err);
    log_line(line);
    log_line("[Discord] The Discord desktop client is probably not running. "
             "Open the Discord desktop client, signed in to the same account, "
             "then leave this program running.");
    return 0;
}
static int discord_set_activity(const char *activity_json) {
    char payload[4096];
    g_nonce_counter++;
    build_set_activity_payload((unsigned long)GetCurrentProcessId(), activity_json,
                               now_sec(), g_nonce_counter,
                               payload, sizeof(payload));
    // Reset before writing, so a fast response is not lost.
    g_activity_answered = 0;
    g_activity_timeout_logged = 0;
    int ok = write_frame(1, payload);
    if (ok) {
        g_last_activity_sent = now_sec();
    } else {
        char line[512];
        snprintf(line, sizeof(line),
                 "[Discord] Failed to write SET_ACTIVITY on discord-ipc-%d "
                 "(Windows error %lu): broken pipe, reconnecting on the next send.",
                 g_pipe_index, g_last_write_error);
        log_line(line);
    }
    return ok;
}
static void discord_close(void) {
    g_reader_generation++;
    if (g_pipe != INVALID_HANDLE_VALUE) {
        CancelIoEx(g_pipe, NULL);
        CloseHandle(g_pipe);
        g_pipe = INVALID_HANDLE_VALUE;
    }
    g_pipe_index = -1;
    g_handshake_state = 0;
}

// Discord connection test
// Four steps progressively add the presence elements.
static int test_wait_response(int before_count, int timeout_sec) {
    for (int w = 0; w < timeout_sec * 10; w++) {
        if (g_response_count != before_count) return 1;
        if (g_handshake_state == -2) return -1;
        Sleep(100);
    }
    return g_response_count != before_count ? 1 : 0;
}
static int run_test_discord(const char *client_id) {
    printf("[Test Discord] Isolated test mode: 4 steps, 20 seconds each.\n");
    printf("[Test Discord] Keep your Discord profile open and watch it at each step.\n");
    if (!discord_connect(client_id)) {
        printf("[Test Discord] FAILED: could not connect to Discord. "
               "Open the Discord desktop client, signed in to your account, then run the test again.\n");
        return 1;
    }
    if (g_handshake_state != 1)
        printf("[Test Discord] Warning: handshake not confirmed OK, continuing anyway.\n");
    static const char *labels[4] = {
        "minimal activity (type + details only, no assets or timestamps)",
        "same activity + timestamps",
        "same activity + gta6_cover/jason_vc assets",
        "current full payload (place details, timestamps, assets with text, instance)"
    };
    int results[4];
    long long start_sec = now_sec();
    for (int step = 1; step <= 4; step++) {
        char activity[4096];
        build_test_activity(step, start_sec, activity, sizeof(activity));
        printf("[Test Discord] Step %d/4: %s.\n", step, labels[step - 1]);
        int before = g_response_count;
        unsigned long long t_send = mini_tick_ms();
        if (!discord_set_activity(activity)) {
            printf("[Test Discord] Step %d: FAILED to write to the pipe, test aborted.\n", step);
            results[step - 1] = -2;
            for (int k = step; k < 4; k++) results[k] = -2;
            break;
        }
        printf("[Test Discord] Step %d sent, look at your Discord profile now "
               "(presence left for 20 seconds).\n", step);
        int r = test_wait_response(before, 5);
        results[step - 1] = r;
        if (r == 1)
            printf("[Test Discord] Step %d: Discord response received in under 5 s (%s). "
                   "If you see the presence on your profile, this step works.\n",
                   step, g_last_response_error ? "REJECTED, see the code above" : "accepted");
        else if (r == 0)
            printf("[Test Discord] Step %d: TIMEOUT, no Discord response after 5 s. "
                   "Note whether the presence still shows on your profile.\n", step);
        else
            printf("[Test Discord] Step %d: pipe closed by Discord while waiting.\n", step);
        int halfway_logged = 0;
        while (mini_tick_ms() - t_send < 20000 && g_handshake_state != -2) {
            if (!halfway_logged && mini_tick_ms() - t_send >= 10000) {
                halfway_logged = 1;
                printf("[Test Discord] Step %d: 10 more seconds, look at your profile...\n", step);
            }
            Sleep(100);
        }
        if (g_handshake_state == -2) {
            printf("[Test Discord] Connection lost, test aborted at step %d.\n", step);
            for (int k = step; k < 4; k++) results[k] = -1;
            break;
        }
    }
    printf("[Test Discord] End of test, clearing the presence...\n");
    if (g_handshake_state != -2) {
        int before = g_response_count;
        if (discord_set_activity("null")) {
            int r = test_wait_response(before, 5);
            printf("[Test Discord] Clearing: %s.\n",
                   r == 1 ? "Discord response received" : r == 0 ? "no response after 5 s" : "pipe closed");
        }
    }
    discord_close();
    printf("[Test Discord] Summary:\n");
    for (int step = 1; step <= 4; step++)
        printf("[Test Discord]   Step %d (%s): %s.\n", step, labels[step - 1],
               results[step - 1] == 1 ? "response received"
               : results[step - 1] == 0 ? "TIMEOUT with no response"
               : results[step - 1] == -1 ? "pipe closed" : "not sent");
    printf("[Test Discord] Send the latest file from the Documents\\ViceCityRich folder along with what you saw "
           "on your profile at each step (shown / nothing).\n");
    return 0;
}
#endif

// Log in Documents\ViceCityRich
// A timestamped file is created on each launch in
// Documents\ViceCityRich (project name). Old logs from
// Documents\Logs GTARICH are migrated there on first launch. If that
// folder is inaccessible, the log is created in a Logs folder
// next to the executable.
static char g_logs_dir[1200] = "";
static void build_logs_path(const char *documents, const char *name,
                            char *out, size_t cap) {
    char docs[1100];
    snprintf(docs, sizeof(docs), "%s", documents ? documents : "");
    size_t n = strlen(docs);
    while (n > 3 && (docs[n-1] == '\\' || docs[n-1] == '/')) docs[--n] = 0;
    snprintf(out, cap, "%s\\%s", docs, name);
}
#ifdef _WIN32
static void pad2(char *out, int v) {
    out[0] = (char)('0' + (v / 10) % 10);
    out[1] = (char)('0' + v % 10);
    out[2] = 0;
}
static void create_dir_chain(const char *path) {
    char tmp[1400];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *q = tmp + 3; *q; q++) {
        if (*q == '\\') { *q = 0; CreateDirectoryA(tmp, NULL); *q = '\\'; }
    }
    CreateDirectoryA(tmp, NULL);
}
static int documents_dir(char *out, size_t cap) {
    char known[1024] = "";
    // Real Documents folder, including when redirected.
    if (SHGetFolderPathA(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT,
                         known) == 0 && known[0]) {
        snprintf(out, cap, "%s", known);
        return 1;
    }
    const char *profile = getenv("USERPROFILE");
    if (profile && *profile) {
        snprintf(out, cap, "%s\\Documents", profile);
        return 1;
    }
    return 0;
}
static int try_open_log_in(const char *logs_dir, char *path, size_t cap,
                           DWORD *err) {
    create_dir_chain(logs_dir);
    SYSTEMTIME st;
    GetLocalTime(&st);
    char mo[3], da[3], ho[3], mi[3], se[3];
    pad2(mo, st.wMonth); pad2(da, st.wDay); pad2(ho, st.wHour);
    pad2(mi, st.wMinute); pad2(se, st.wSecond);
    snprintf(path, cap, "%s\\GTA6RichPresence-%d-%s-%s_%sh%sm%ss.log",
             logs_dir, (int)st.wYear, mo, da, ho, mi, se);
    if (mini_log_open(path)) return 1;
    if (err) *err = GetLastError();
    return 0;
}

// Gentle migration: move old logs from
// Documents\Logs GTARICH to Documents\ViceCityRich without overwriting
// an existing file (-old suffix on collision), then
// remove the old folder if it became empty.
static int migrate_old_logs(const char *old_dir, const char *new_dir) {
    char pattern[1400];
    snprintf(pattern, sizeof(pattern), "%s\\*", old_dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    create_dir_chain(new_dir);
    int moved = 0;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char src[1600], dst[1600];
        snprintf(src, sizeof(src), "%s\\%s", old_dir, fd.cFileName);
        snprintf(dst, sizeof(dst), "%s\\%s", new_dir, fd.cFileName);
        if (GetFileAttributesA(dst) != INVALID_FILE_ATTRIBUTES) {
            char stem[512], ext[64] = "";
            snprintf(stem, sizeof(stem), "%s", fd.cFileName);
            char *dot = strrchr(stem, '.');
            if (dot) { snprintf(ext, sizeof(ext), "%s", dot); *dot = 0; }
            snprintf(dst, sizeof(dst), "%s\\%s-old%s", new_dir, stem, ext);
            if (GetFileAttributesA(dst) != INVALID_FILE_ATTRIBUTES) continue;
        }
        if (MoveFileA(src, dst)) moved++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    RemoveDirectoryA(old_dir);
    return moved;
}
static void log_init(void) {
    char documents[1100] = "", logs[1200] = "", path[1400] = "";
    DWORD err = 0;
    int have_documents = documents_dir(documents, sizeof(documents));
    if (have_documents) {
        char old_logs[1200] = "";
        build_logs_path(documents, "ViceCityRich", logs, sizeof(logs));
        build_logs_path(documents, "Logs GTARICH", old_logs, sizeof(old_logs));
        int migrated = migrate_old_logs(old_logs, logs);
        if (try_open_log_in(logs, path, sizeof(path), &err)) {
            snprintf(g_logs_dir, sizeof(g_logs_dir), "%s", logs);
            printf("Log for this launch: %s\n", path);
            if (migrated > 0)
                printf("[Log] %d old log(s) migrated from Documents\\Logs GTARICH to Documents\\ViceCityRich.\n",
                       migrated);
            return;
        }
    }
    // Fallback next to the executable.
    char dir[1024], fallback[1200];
    exe_dir(dir, sizeof(dir));
    snprintf(fallback, sizeof(fallback), "%s\\Logs", dir);
    DWORD err2 = 0;
    if (try_open_log_in(fallback, path, sizeof(path), &err2)) {
        snprintf(g_logs_dir, sizeof(g_logs_dir), "%s", fallback);
        printf("Log for this launch: %s\n", path);
        if (have_documents)
            printf("[Log] Documents\\ViceCityRich inaccessible (%s, Windows error %lu): log created in Logs next to the executable.\n",
                   logs, (unsigned long)err);
        else
            printf("[Log] Documents folder not found: log created in Logs next to the executable.\n");
        return;
    }
    snprintf(g_logs_dir, sizeof(g_logs_dir), "%s", fallback);
    printf("[Log] Could not create the log in Documents\\ViceCityRich or next to the executable (Windows error %lu). The program continues without a log file.\n",
           (unsigned long)err2);
}
#endif

// Saved manual choice and Windows language (fallback).
static void language_file(char *out, size_t cap) {
    char dir[1024];
    state_dir(dir, sizeof(dir));
    snprintf(out, cap, "%s\\language.txt", dir);
}
static void save_language_choice(const char *code) {
    char dir[1024], path[1200];
    state_dir(dir, sizeof(dir));
#ifdef _WIN32
    CreateDirectoryA(dir, NULL);
#endif
    language_file(path, sizeof(path));
    FILE *f = fopen(path, "wb");
    if (f) { fputs(code, f); fputs("\n", f); fclose(f); }
}
#ifdef _WIN32
static int windows_language_idx(void) {
    unsigned short id = GetUserDefaultUILanguage();
    unsigned primary = id & 0x3ff;
    switch (primary) {
        case 0x09: return lang_by_code("en");
        case 0x0c: return lang_by_code("fr");
        case 0x10: return lang_by_code("it");
        case 0x07: return lang_by_code("de");
        case 0x0a: return lang_by_code(id == 0x080a ? "es-MX" : "es-ES");
        case 0x16: return lang_by_code("pt-BR");
        case 0x11: return lang_by_code("ja");
        case 0x12: return lang_by_code("ko");
        case 0x15: return lang_by_code("pl");
        case 0x19: return lang_by_code("ru");
        case 0x04: return lang_by_code((id == 0x0404 || id == 0x0c04 || id == 0x1404)
                                       ? "zh-TW" : "zh-CN");
        default: return lang_by_code("en");
    }
}
#endif
static void init_language(const char *config_language) {
    int idx = lang_by_code(config_language);
    if (idx >= 0) { set_language(idx, 1, "config.ini"); return; }
    char path[1200];
    language_file(path, sizeof(path));
    char *saved = read_file(path, NULL);
    if (saved) {
        trim(saved);
        idx = lang_by_code(saved);
        free(saved);
        if (idx >= 0) { set_language(idx, 1, "manual choice"); return; }
    }
#ifdef _WIN32
    set_language(windows_language_idx(), 0, "Windows, until the game is detected");
    printf("[Language] Automatic: the game language will take over as soon as it is detected.\n");
#else
    set_language(lang_by_code("fr"), 0, "default");
#endif
}

// Notification area icon
// No window or taskbar entry in normal use.
#ifdef _WIN32
static int g_console_mode = 0;
static int normalize_vodka_path(const char *in, char *out, size_t cap);
static volatile int g_tray_action = 0;
static volatile int g_update_busy = 0;
static char g_status[512] = "";
static HWND g_tray_hwnd = NULL;
#define WM_TRAYICON (WM_APP + 1)
#define ID_MENU_STATUS 1001
#define ID_MENU_LOGS 1002
#define ID_MENU_REINSTALL 1003
#define ID_MENU_UNINSTALL 1004
#define ID_MENU_QUIT 1005
#define ID_MENU_UPDATE 1006
#define ID_MENU_STARTUP 1007
#define ID_MENU_MEDAL_PRIORITY 1008
#define ID_MENU_LANG_AUTO 2000
#define ID_MENU_LANG_BASE 2001

// Internal text is UTF-8. The Windows UI receives UTF-16 so that
// accents display correctly everywhere.
static void utf8_to_wide(const char *src, unsigned short *dst, int cap) {
    if (cap <= 0) return;
    int n = MultiByteToWideChar(CP_UTF8, 0, src ? src : "", -1, dst, cap);
    if (n <= 0) dst[0] = 0;
}
static void wide_to_utf8(const unsigned short *src, char *dst, int cap) {
    if (cap <= 0) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, NULL, NULL);
    if (n <= 0) dst[0] = 0;
}

static void tray_notify(const char *title, const char *text) {
    if (!g_tray_hwnd) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    utf8_to_wide(title, nid.szInfoTitle, 64);
    utf8_to_wide(text, nid.szInfo, 256);
    nid.dwInfoFlags = 1;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}
static void tray_remove(void) {
    if (!g_tray_hwnd) return;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_tray_hwnd = NULL;
}
static void open_logs(void) {
    if (!g_logs_dir[0]) return;
    unsigned short verb[8], path[1400];
    utf8_to_wide("open", verb, 8);
    utf8_to_wide(g_logs_dir, path, 1400);
    ShellExecuteW(NULL, verb, path, NULL, NULL, 1);
}
static int confirm_dialog(const char *title, const char *text) {
    unsigned short wtitle[256], wtext[1024];
    utf8_to_wide(title, wtitle, 256);
    utf8_to_wide(text, wtext, 1024);
    return MessageBoxW(NULL, wtext, wtitle, MB_YESNO | MB_ICONQUESTION) == IDYES;
}
static void info_dialog(const char *title, const char *text) {
    unsigned short wtitle[256], wtext[1024];
    utf8_to_wide(title, wtitle, 256);
    utf8_to_wide(text, wtext, 1024);
    MessageBoxW(NULL, wtext, wtitle, MB_OK | MB_ICONINFORMATION);
}

// Vodka path entry window.
static char g_ask_result[1200];
static int g_ask_done = 0, g_ask_ok = 0;
static HWND g_ask_edit = NULL;
static LRESULT CALLBACK ask_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COMMAND) {
        if (LOWORD(wp) == IDOK) {
            unsigned short wide[1200];
            GetWindowTextW(g_ask_edit, wide, 1200);
            wide_to_utf8(wide, g_ask_result, sizeof(g_ask_result));
            g_ask_ok = 1; g_ask_done = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) {
            g_ask_ok = 0; g_ask_done = 1;
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE) { g_ask_done = 1; DestroyWindow(hwnd); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static int ask_path_dialog(char *out, size_t cap) {
    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = ask_wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW_W);
    unsigned short class_name[64], title[128], label[256], empty[2];
    unsigned short install_label[32], skip_label[32];
    unsigned short static_class[16], edit_class[16], button_class[16];
    utf8_to_wide("GTA6RichPresencePathPrompt", class_name, 64);
    utf8_to_wide(L()->ask_title, title, 128);
    utf8_to_wide(L()->ask_label, label, 256);
    utf8_to_wide("", empty, 2);
    utf8_to_wide(L()->install, install_label, 32);
    utf8_to_wide(L()->skip, skip_label, 32);
    utf8_to_wide("STATIC", static_class, 16);
    utf8_to_wide("EDIT", edit_class, 16);
    utf8_to_wide("BUTTON", button_class, 16);
    wc.lpszClassName = class_name;
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, title,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        300, 300, 560, 190, NULL, NULL, inst, NULL);
    if (!hwnd) return 0;
    CreateWindowExW(0, static_class, label,
        WS_CHILD | WS_VISIBLE, 15, 12, 520, 42, hwnd, NULL, inst, NULL);
    g_ask_edit = CreateWindowExW(WS_EX_CLIENTEDGE, edit_class, empty,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        15, 62, 520, 26, hwnd, NULL, inst, NULL);
    CreateWindowExW(0, button_class, install_label,
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        330, 105, 100, 32, hwnd, (HMENU)(long long)IDOK, inst, NULL);
    CreateWindowExW(0, button_class, skip_label,
        WS_CHILD | WS_VISIBLE,
        440, 105, 95, 32, hwnd, (HMENU)(long long)IDCANCEL, inst, NULL);
    g_ask_done = 0; g_ask_ok = 0; g_ask_result[0] = 0;
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    MSG msg;
    while (!g_ask_done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (!g_ask_ok) {
        printf("[Installation] Installation skipped from the prompt window.\n");
        return 0;
    }
    if (!normalize_vodka_path(g_ask_result, out, cap)) return 0;
    char exe[1400];
    snprintf(exe, sizeof(exe), "%s\\vodka.exe", out);
    if (!file_exists(exe))
        printf("[Installation] WARNING: no vodka.exe in %s, continuing installation in its mods folder.\n", out);
    return 1;
}

static LRESULT CALLBACK tray_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAYICON) {
        if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            HMENU lang_menu = CreatePopupMenu();
            char status_line[640];
            unsigned short w_status[640], w_logs[128], w_reinstall[128];
            unsigned short w_uninstall[128], w_quit[128], w_lang[128], w_item[128];
            unsigned short w_update[128], w_startup[128], w_medal[128];
            const char *status = g_status[0] ? g_status : L()->waiting_both;
            replace_all(L()->status, "{status}", status, status_line, sizeof(status_line));
            utf8_to_wide(status_line, w_status, 640);
            utf8_to_wide(L()->logs, w_logs, 128);
            utf8_to_wide(L()->reinstall, w_reinstall, 128);
            utf8_to_wide(L()->uninstall, w_uninstall, 128);
            utf8_to_wide(L()->quit, w_quit, 128);
            utf8_to_wide(L()->language, w_lang, 128);
            utf8_to_wide(L()->update, w_update, 128);
            utf8_to_wide(L()->start_with_windows, w_startup, 128);
            utf8_to_wide(L()->prioritize_over_medal, w_medal, 128);
            AppendMenuW(menu, MF_STRING | MF_GRAYED, ID_MENU_STATUS, w_status);
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, ID_MENU_LOGS, w_logs);
            utf8_to_wide(L()->automatic, w_item, 128);
            AppendMenuW(lang_menu, MF_STRING | (!g_lang_manual ? MF_CHECKED : 0),
                        ID_MENU_LANG_AUTO, w_item);
            AppendMenuW(lang_menu, MF_SEPARATOR, 0, NULL);
            for (int i = 0; i < LANG_COUNT; i++) {
                utf8_to_wide(LANGS[i].name, w_item, 128);
                AppendMenuW(lang_menu,
                            MF_STRING | ((g_lang_manual && i == g_lang_idx) ? MF_CHECKED : 0),
                            ID_MENU_LANG_BASE + i, w_item);
            }
            AppendMenuW(menu, MF_POPUP, (unsigned long long)(size_t)lang_menu, w_lang);
            AppendMenuW(menu, MF_STRING, ID_MENU_REINSTALL, w_reinstall);
            AppendMenuW(menu, MF_STRING | (g_update_busy ? MF_GRAYED : 0),
                        ID_MENU_UPDATE, w_update);
            AppendMenuW(menu,
                        MF_STRING | (autostart_is_enabled() ? MF_CHECKED : 0),
                        ID_MENU_STARTUP, w_startup);
            AppendMenuW(menu,
                        MF_STRING | (g_prioritize_over_medal ? MF_CHECKED : 0),
                        ID_MENU_MEDAL_PRIORITY, w_medal);
            AppendMenuW(menu, MF_STRING, ID_MENU_UNINSTALL, w_uninstall);
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, ID_MENU_QUIT, w_quit);
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(menu);
            return 0;
        }
        if (lp == WM_LBUTTONDBLCLK) { open_logs(); return 0; }
    }
    if (msg == WM_COMMAND) {
        switch (LOWORD(wp)) {
        case ID_MENU_LOGS: open_logs(); return 0;
        case ID_MENU_REINSTALL: g_tray_action = 1; return 0;
        case ID_MENU_UNINSTALL:
            if (confirm_dialog(L()->uninstall_title, L()->uninstall_text))
                g_tray_action = 2;
            return 0;
        case ID_MENU_QUIT: g_tray_action = 3; return 0;
        case ID_MENU_UPDATE: if (!g_update_busy) g_tray_action = 4; return 0;
        case ID_MENU_STARTUP: g_tray_action = 5; return 0;
        case ID_MENU_MEDAL_PRIORITY: g_tray_action = 6; return 0;
        default:
            if (LOWORD(wp) == ID_MENU_LANG_AUTO) {
                save_language_choice("auto");
                g_lang_manual = 0;
                printf("[Language] Automatic (game) re-enabled.\n");
                return 0;
            }
            if (LOWORD(wp) >= ID_MENU_LANG_BASE &&
                LOWORD(wp) < ID_MENU_LANG_BASE + LANG_COUNT) {
                int idx = LOWORD(wp) - ID_MENU_LANG_BASE;
                set_language(idx, 1, "manual choice");
                save_language_choice(LANGS[idx].code);
                return 0;
            }
            break;
        }
    }
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static DWORD WINAPI tray_thread(void *arg) {
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = tray_wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW_W);
    unsigned short class_name[64], title[64];
    utf8_to_wide("GTA6RichPresenceBackground", class_name, 64);
    utf8_to_wide("GTA6RichPresence", title, 64);
    wc.lpszClassName = class_name;
    if (!RegisterClassW(&wc)) return 1;
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName,
        title, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!hwnd) return 1;
    g_tray_hwnd = hwnd;
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    utf8_to_wide(L()->tip, nid.szTip, 128);
    Shell_NotifyIconW(NIM_ADD, &nid);
    printf("[Background] GTA VI icon added near the clock. Right-click: menu. Double-click: Logs.\n");
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
static void tray_start(void) {
    HANDLE th = CreateThread(NULL, 0, tray_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    for (int i = 0; i < 20 && !g_tray_hwnd; i++) Sleep(50);
}
#endif


// Manual update check
// Runs only when the user clicks "Check for updates" in the tray menu
// or passes --update. Nothing here runs on a timer or at startup, and
// no telemetry is sent: the only requests are a GET to the GitHub
// releases API and, after the user confirms, the release archive (and
// its SHA256SUMS file when the release provides one).
//
// Flow: read the latest release of Nvctiis/ViceCityRich, compare its
// tag with VCR_VERSION, download the .zip asset, verify its SHA-256
// against the published SHA256SUMS asset when available, otherwise
// against the digest GitHub reports for the asset, extract
// GTA6RichPresence.exe next to the running executable, rename the
// running executable to .old, move the new one into place and relaunch
// it with --after-update. The new process waits for this one to exit
// (single-instance mutex), deletes the .old file and reinstalls the
// plugin through the normal startup path. Any failure before the
// rename leaves the installation untouched.
#ifdef _WIN32
static int console_confirm(const char *question);
typedef void *HINTERNET;
__declspec(dllimport) HINTERNET __stdcall WinHttpOpen(const unsigned short *, DWORD, const unsigned short *, const unsigned short *, DWORD);
__declspec(dllimport) HINTERNET __stdcall WinHttpConnect(HINTERNET, const unsigned short *, unsigned short, DWORD);
__declspec(dllimport) HINTERNET __stdcall WinHttpOpenRequest(HINTERNET, const unsigned short *, const unsigned short *, const unsigned short *, const unsigned short *, const unsigned short **, DWORD);
__declspec(dllimport) BOOL __stdcall WinHttpSendRequest(HINTERNET, const unsigned short *, DWORD, void *, DWORD, DWORD, unsigned long long);
__declspec(dllimport) BOOL __stdcall WinHttpReceiveResponse(HINTERNET, void *);
__declspec(dllimport) BOOL __stdcall WinHttpQueryHeaders(HINTERNET, DWORD, const unsigned short *, void *, DWORD *, DWORD *);
__declspec(dllimport) BOOL __stdcall WinHttpReadData(HINTERNET, void *, DWORD, DWORD *);
__declspec(dllimport) BOOL __stdcall WinHttpCloseHandle(HINTERNET);
__declspec(dllimport) BOOL __stdcall WinHttpSetTimeouts(HINTERNET, int, int, int, int);
#define WINHTTP_ACCESS_TYPE_DEFAULT_PROXY 0
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#define WINHTTP_FLAG_SECURE 0x00800000UL
#define WINHTTP_QUERY_STATUS_CODE 19
#define WINHTTP_QUERY_FLAG_NUMBER 0x20000000UL
#define UPDATE_API_URL "https://api.github.com/repos/Nvctiis/ViceCityRich/releases/latest"
#define UPDATE_MAX_JSON (1024 * 1024)
#define UPDATE_MAX_SUMS (256 * 1024)
#define UPDATE_MAX_ZIP (64 * 1024 * 1024)

// Download an https URL into memory (NUL-terminated). Returns NULL on
// any failure; *out_len receives the byte count. Redirects are
// followed by WinHTTP, except https-to-http downgrades, which it
// refuses by default.
static unsigned char *https_get(const char *url, size_t max_len, long *out_len) {
    if (strncmp(url, "https://", 8)) return NULL;
    const char *host_begin = url + 8;
    const char *path_begin = strchr(host_begin, '/');
    if (!path_begin || path_begin == host_begin) return NULL;
    char host[256];
    size_t host_len = (size_t)(path_begin - host_begin);
    if (host_len >= sizeof(host)) return NULL;
    memcpy(host, host_begin, host_len);
    host[host_len] = 0;
    // Only plain host names: no userinfo, no explicit port.
    for (size_t i = 0; i < host_len; i++) {
        char c = host[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '-'))
            return NULL;
    }
    if (strlen(path_begin) > 2048) return NULL;
    unsigned short w_agent[128], w_host[256], w_path[2200], w_get[8];
    unsigned short w_headers[256];
    utf8_to_wide("ViceCityRich/" VCR_VERSION
                 " (+https://github.com/Nvctiis/ViceCityRich)",
                 w_agent, 128);
    utf8_to_wide(host, w_host, 256);
    utf8_to_wide(path_begin, w_path, 2200);
    utf8_to_wide("GET", w_get, 8);
    utf8_to_wide("Accept: application/vnd.github+json\r\n"
                 "X-GitHub-Api-Version: 2022-11-28\r\n", w_headers, 256);
    HINTERNET session = WinHttpOpen(w_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    NULL, NULL, 0);
    if (!session)
        session = WinHttpOpen(w_agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              NULL, NULL, 0);
    if (!session) return NULL;
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);
    HINTERNET connect = WinHttpConnect(session, w_host, 443, 0);
    HINTERNET request = connect
        ? WinHttpOpenRequest(connect, w_get, w_path, NULL, NULL, NULL,
                             WINHTTP_FLAG_SECURE)
        : NULL;
    unsigned char *buf = NULL;
    size_t len = 0, cap = 0;
    DWORD status = 0, status_len = sizeof(status);
    int ok = request &&
             WinHttpSendRequest(request, w_headers, (DWORD)-1L,
                                NULL, 0, 0, 0) &&
             WinHttpReceiveResponse(request, NULL) &&
             WinHttpQueryHeaders(request,
                                 WINHTTP_QUERY_STATUS_CODE |
                                     WINHTTP_QUERY_FLAG_NUMBER,
                                 NULL, &status, &status_len, NULL) &&
             status == 200;
    if (ok) {
        for (;;) {
            if (len + 65536 + 1 > cap) {
                size_t next = cap ? cap * 2 : 131072;
                unsigned char *grown = (unsigned char *)realloc(buf, next);
                if (!grown) { ok = 0; break; }
                buf = grown; cap = next;
            }
            DWORD got = 0;
            if (!WinHttpReadData(request, buf + len, 65536, &got)) {
                ok = 0; break;
            }
            if (got == 0) break;
            len += got;
            if (len > max_len) { ok = 0; break; }
        }
    } else if (status) {
        printf("[Update] HTTP %lu for %s.\n", (unsigned long)status, url);
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    if (!ok) { free(buf); return NULL; }
    buf[len] = 0;
    if (out_len) *out_len = (long)len;
    return buf;
}

typedef struct {
    char name[256];
    char url[1024];
    char digest[128]; // "sha256:<hex>" as reported by GitHub, or empty
} ReleaseAsset;

// Parse the assets of a GitHub release reply. Each asset is located by
// its browser_download_url; the name is the nearest "name" before it
// (bounded by the previous asset) and the digest, when present, sits
// between this asset's URL and the next one.
static int parse_release_assets(const char *json, ReleaseAsset *assets,
                                int max_assets) {
    const char *p = strstr(json, "\"assets\"");
    if (!p) return 0;
    int count = 0;
    const char *cursor = p;
    while (count < max_assets) {
        const char *url_key = strstr(cursor, "\"browser_download_url\"");
        if (!url_key) break;
        ReleaseAsset *a = &assets[count];
        memset(a, 0, sizeof(*a));
        if (!json_get_string(url_key, NULL, "browser_download_url",
                             a->url, sizeof(a->url)))
            break;
        // Nearest preceding "name" since the previous asset.
        const char *name_key = NULL, *scan = cursor;
        while (1) {
            const char *hit = strstr(scan, "\"name\"");
            if (!hit || hit >= url_key) break;
            name_key = hit;
            scan = hit + 6;
        }
        if (!name_key ||
            !json_get_string(name_key, url_key, "name",
                             a->name, sizeof(a->name)))
            break;
        const char *next = strstr(url_key + 22, "\"browser_download_url\"");
        json_get_string(url_key, next, "digest", a->digest, sizeof(a->digest));
        count++;
        cursor = url_key + 22;
    }
    return count;
}
static int asset_name_contains_ci(const char *name, const char *needle) {
    size_t nl = strlen(name), ml = strlen(needle);
    if (ml > nl) return 0;
    for (size_t i = 0; i + ml <= nl; i++) {
        size_t j = 0;
        while (j < ml) {
            char x = name[i + j], y = needle[j];
            if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
            if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
            if (x != y) break;
            j++;
        }
        if (j == ml) return 1;
    }
    return 0;
}
static void update_notify(const char *text) {
    printf("[Update] %s\n", text);
    if (g_tray_hwnd) tray_notify("GTA6RichPresence", text);
    else if (!g_console_mode) info_dialog("GTA6RichPresence", text);
}
static void update_format(const char *tpl, const char *version,
                          char *out, size_t cap) {
    char tmp[1024];
    replace_all(tpl, "{version}", version, tmp, sizeof(tmp));
    replace_all(tmp, "{current}", VCR_VERSION_LABEL, out, cap);
}

// Returns 1 when a newer version was installed and relaunched, so the
// caller must exit; 0 in every other case (up to date, declined or
// failed, with the installation left untouched).
static int run_update_check(void) {
    g_update_busy = 1;
    char msg[1024];
    snprintf(g_status, sizeof(g_status), "%s", L()->update_checking);
    printf("[Update] Checking %s (current %s)...\n",
           UPDATE_API_URL, VCR_VERSION_LABEL);
    long json_len = 0;
    unsigned char *json = https_get(UPDATE_API_URL, UPDATE_MAX_JSON, &json_len);
    if (!json) {
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    char tag[64] = "";
    ReleaseAsset assets[16];
    int n_assets = parse_release_assets((const char *)json, assets, 16);
    int have_tag = json_get_string((const char *)json, NULL, "tag_name",
                                   tag, sizeof(tag));
    free(json);
    int tag_parts[4];
    if (!have_tag || !version_parse(tag, tag_parts)) {
        printf("[Update] Could not read the latest release tag.\n");
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    printf("[Update] Latest release: %s (%d assets).\n", tag, n_assets);
    if (version_compare(tag, VCR_VERSION) <= 0) {
        update_format(L()->update_up_to_date, tag, msg, sizeof(msg));
        update_notify(msg);
        g_update_busy = 0;
        return 0;
    }
    // Pick the release archive and the optional SHA256SUMS asset.
    const ReleaseAsset *zip_asset = NULL, *sums_asset = NULL;
    for (int i = 0; i < n_assets; i++) {
        const char *name = assets[i].name;
        size_t nl = strlen(name);
        if (asset_name_contains_ci(name, "sha256sums"))
            sums_asset = &assets[i];
        else if (nl > 4 && asset_name_contains_ci(name + nl - 4, ".zip")) {
            if (!zip_asset ||
                asset_name_contains_ci(name, "GTA6RichPresence") ||
                asset_name_contains_ci(name, "ViceCityRich"))
                zip_asset = &assets[i];
        }
    }
    if (!zip_asset) {
        printf("[Update] No .zip asset in release %s.\n", tag);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    update_format(L()->update_available, tag, msg, sizeof(msg));
    int confirmed = g_console_mode
        ? console_confirm(msg)
        : confirm_dialog("GTA6RichPresence", msg);
    if (!confirmed) {
        printf("[Update] Update to %s declined by the user.\n", tag);
        g_update_busy = 0;
        return 0;
    }
    update_format(L()->update_downloading, tag, msg, sizeof(msg));
    snprintf(g_status, sizeof(g_status), "%s", msg);
    update_notify(msg);
    long zip_len = 0;
    unsigned char *zip = https_get(zip_asset->url, UPDATE_MAX_ZIP, &zip_len);
    if (!zip || zip_len < 1024) {
        printf("[Update] Download of %s failed.\n", zip_asset->name);
        free(zip);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    // Verify the archive before touching anything on disk. Preferred
    // source: the SHA256SUMS asset published with the release.
    // Fallback: the digest GitHub reports for the asset itself. With
    // neither, refuse to install.
    char expected[65] = "";
    const char *expected_source = NULL;
    if (sums_asset) {
        long sums_len = 0;
        unsigned char *sums = https_get(sums_asset->url, UPDATE_MAX_SUMS,
                                        &sums_len);
        if (sums) {
            if (sha256sums_lookup((const char *)sums, zip_asset->name,
                                  expected))
                expected_source = "SHA256SUMS";
            free(sums);
        }
    }
    if (!expected[0] && !strncmp(zip_asset->digest, "sha256:", 7) &&
        strlen(zip_asset->digest) == 7 + 64) {
        memcpy(expected, zip_asset->digest + 7, 64);
        expected[64] = 0;
        expected_source = "GitHub asset digest";
    }
    char actual[65];
    sha256_hex(zip, (size_t)zip_len, actual);
    if (!expected[0] || !hex_equal_ci(expected, actual)) {
        printf("[Update] SHA-256 verification failed for %s "
               "(expected %s from %s, got %s). Nothing installed.\n",
               zip_asset->name, expected[0] ? expected : "(none)",
               expected_source ? expected_source : "no source", actual);
        free(zip);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    printf("[Update] SHA-256 verified via %s: %s\n", expected_source, actual);
    unsigned char *exe = (unsigned char *)malloc(UPDATE_MAX_ZIP);
    long exe_len = exe ? zip_extract_basename(zip, (size_t)zip_len,
                                              "GTA6RichPresence.exe",
                                              exe, UPDATE_MAX_ZIP)
                       : -1;
    free(zip);
    if (exe_len < 100000 || exe[0] != 'M' || exe[1] != 'Z') {
        printf("[Update] GTA6RichPresence.exe not found in the archive.\n");
        free(exe);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    // Stage the new executable next to the running one, then swap.
    char self[1400], staged[1500], old[1500];
    DWORD self_len = GetModuleFileNameA(NULL, self, sizeof(self));
    if (!self_len || self_len >= sizeof(self)) {
        free(exe);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    snprintf(staged, sizeof(staged), "%s.new", self);
    snprintf(old, sizeof(old), "%s.old", self);
    DeleteFileA(staged);
    FILE *f = fopen(staged, "wb");
    int staged_ok = f && fwrite(exe, 1, (size_t)exe_len, f) == (size_t)exe_len;
    if (f) fclose(f);
    free(exe);
    if (!staged_ok) {
        printf("[Update] Could not write %s (folder not writable?).\n", staged);
        DeleteFileA(staged);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    SetFileAttributesA(old, FILE_ATTRIBUTE_NORMAL);
    DeleteFileA(old);
    if (file_exists(old))
        snprintf(old, sizeof(old), "%s.old.%lu", self,
                 (unsigned long)GetTickCount64());
    if (!MoveFileExA(self, old, 0)) {
        printf("[Update] Could not rename the running executable "
               "(error %lu). Nothing changed.\n",
               (unsigned long)GetLastError());
        DeleteFileA(staged);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    if (!MoveFileExA(staged, self, 0)) {
        printf("[Update] Could not move the new executable into place "
               "(error %lu); restoring the previous one.\n",
               (unsigned long)GetLastError());
        MoveFileExA(old, self, 0);
        DeleteFileA(staged);
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    // Relaunch. The new process waits for the single-instance mutex,
    // deletes the .old file and reinstalls the plugin at startup.
    char cmdline[3200];
    snprintf(cmdline, sizeof(cmdline), "\"%s\" --after-update \"%s\"",
             self, old);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    if (!CreateProcessA(NULL, cmdline, NULL, NULL, 0, 0, NULL, NULL,
                        &si, &pi)) {
        printf("[Update] Could not relaunch %s (error %lu); "
               "restoring the previous executable.\n",
               self, (unsigned long)GetLastError());
        char rejected[1500];
        snprintf(rejected, sizeof(rejected), "%s.rejected", self);
        DeleteFileA(rejected);
        if (MoveFileExA(self, rejected, 0)) {
            MoveFileExA(old, self, 0);
            DeleteFileA(rejected);
        }
        update_notify(L()->update_error);
        g_update_busy = 0;
        return 0;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    printf("[Update] %s installed; restarting.\n", tag);
    mini_log_flush();
    g_update_busy = 0;
    return 1;
}
#endif


// Installation and uninstallation
// Installation is idempotent. Any replaced file is first backed up
// with a .bak extension, then restored on uninstallation.
static void strip_quotes_trim(char *s) {
    trim(s);
    size_t n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n-1] == '"') {
        memmove(s, s + 1, n - 2); s[n-2] = 0; trim(s);
    }
    n = strlen(s);
    while (n > 3 && (s[n-1] == '\\' || s[n-1] == '/')) s[--n] = 0;
}
static int ends_with_ci(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    if (n < m) return 0;
    const char *t = s + n - m;
    for (size_t i = 0; i < m; i++) {
        char a = t[i], b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}
static int normalize_vodka_path(const char *in, char *out, size_t cap) {
    char tmp[1200];
    snprintf(tmp, sizeof(tmp), "%s", in);
    strip_quotes_trim(tmp);
    if (!tmp[0]) return 0;
    for (char *p = tmp; *p; p++) if (*p == '/') *p = '\\';
    const char *exes[] = { "\\vodka.exe", "\\vodka-launcher.exe",
                           "\\larp.exe", "\\larpcity.exe", NULL };
    for (int i = 0; exes[i]; i++)
        if (ends_with_ci(tmp, exes[i])) { tmp[strlen(tmp) - strlen(exes[i])] = 0; break; }
    if (ends_with_ci(tmp, "\\mods")) tmp[strlen(tmp) - 5] = 0;
    strip_quotes_trim(tmp);
    if (!tmp[0]) return 0;
    snprintf(out, cap, "%s", tmp);
    return 1;
}
static int is_dir(const char *path) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    (void)path; return 0;
#endif
}
static void mkdir_p(const char *path) {
#ifdef _WIN32
    char tmp[1400];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 3; *p; p++) {
        if (*p == '\\') { *p = 0; CreateDirectoryA(tmp, NULL); *p = '\\'; }
    }
    CreateDirectoryA(tmp, NULL);
#else
    (void)path;
#endif
}
static int bytes_equal_file(const char *path, const unsigned char *bytes,
                            unsigned long len) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    if (n != (long)len) { fclose(f); return 0; }
    fseek(f, 0, SEEK_SET);
    unsigned char buf[8192];
    unsigned long done = 0;
    while (done < len) {
        unsigned long want = len - done > sizeof(buf) ? sizeof(buf) : len - done;
        if (fread(buf, 1, want, f) != want ||
            memcmp(buf, bytes + done, want) != 0) { fclose(f); return 0; }
        done += want;
    }
    fclose(f);
    return 1;
}
static int copy_file_bytes(const char *src, const char *dst) {
    long n = 0;
    char *txt = read_file(src, &n);
    if (!txt) return 0;
    FILE *f = fopen(dst, "wb");
    if (!f) { free(txt); return 0; }
    int ok = n == 0 || fwrite(txt, 1, (size_t)n, f) == (size_t)n;
    fclose(f); free(txt);
    return ok;
}
static int install_embedded(const char *mods, const char *name,
                            const unsigned char *bytes, unsigned long len,
                            int force) {
    char dst[1400], bak[1500];
    snprintf(dst, sizeof(dst), "%s\\%s", mods, name);
    snprintf(bak, sizeof(bak), "%s.bak", dst);
    if (!force && bytes_equal_file(dst, bytes, len)) {
        printf("[Installation] %s: already up to date, nothing to do.\n", name);
        return 1;
    }
    if (file_exists(dst) && !bytes_equal_file(dst, bytes, len)) {
        if (!file_exists(bak)) {
            if (copy_file_bytes(dst, bak))
                printf("[Installation] Old %s backed up as %s.bak.\n", name, name);
            else
                printf("[Installation] WARNING: could not back up old %s, replacing anyway.\n", name);
        } else {
            printf("[Installation] %s.bak already exists: original backup kept.\n", name);
        }
    }
    FILE *f = fopen(dst, "wb");
    if (!f) {
        printf("[Installation] FAILED: could not write %s.\n", dst);
        printf("[Installation] Hint: the game may be running and locking the file. Close GTA VI, then run this program again.\n");
        return 0;
    }
    int ok = fwrite(bytes, 1, len, f) == len;
    fclose(f);
    if (!ok || !bytes_equal_file(dst, bytes, len)) {
        printf("[Installation] FAILED: %s written but verification differs. Disk full? Antivirus?\n", dst);
        return 0;
    }
    printf("[Installation] %s installed and verified (%lu bytes).\n", name, len);
    return 1;
}
static void vodka_path_file(char *out, size_t cap) {
    char dir[1200];
    state_dir(dir, sizeof(dir));
    snprintf(out, cap, "%s\\vodka-path.txt", dir);
}
static int remembered_vodka(char *out, size_t cap) {
    char pf[1400];
    vodka_path_file(pf, sizeof(pf));
    char *txt = read_file(pf, NULL);
    if (!txt) return 0;
    int ok = normalize_vodka_path(txt, out, cap);
    free(txt);
    if (!ok) return 0;
    char exe[1400];
    snprintf(exe, sizeof(exe), "%s\\vodka.exe", out);
    return file_exists(exe) || is_dir(out);
}
static void remember_vodka(const char *vodka) {
    char dir[1200], pf[1400];
    state_dir(dir, sizeof(dir));
    mkdir_p(dir);
    vodka_path_file(pf, sizeof(pf));
    FILE *f = fopen(pf, "wb");
    if (f) { fputs(vodka, f); fputs("\n", f); fclose(f); }
}
static int valid_game_dir(const char *dir) {
    const char *markers[] = { "\\vodka.exe", "\\vodka-launcher.exe",
        "\\mods\\ViceHook.dll", "\\mods\\RichPresence.asi", NULL };
    for (int i = 0; markers[i]; i++) {
        char path[1500];
        snprintf(path, sizeof(path), "%s%s", dir, markers[i]);
        if (file_exists(path)) return 1;
    }
    return 0;
}
#ifdef _WIN32
static int g_search_budget;
static int search_vodka_rec(const char *dir, int depth, char *out, size_t cap) {
    if (valid_game_dir(dir)) { snprintf(out, cap, "%s", dir); return 1; }
    if (depth <= 0 || g_search_budget <= 0) return 0;
    char pat[1400];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    do {
        if (g_search_budget-- <= 0) break;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        if (!strcmp(fd.cFileName, "Windows") || !strcmp(fd.cFileName, "AppData") ||
            !strcmp(fd.cFileName, "$Recycle.Bin") ||
            !strcmp(fd.cFileName, "System Volume Information") ||
            !strcmp(fd.cFileName, "ProgramData"))
            continue;
        char sub[1400];
        snprintf(sub, sizeof(sub), "%s\\%s", dir, fd.cFileName);
        if (search_vodka_rec(sub, depth - 1, out, cap)) { found = 1; break; }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return found;
}
static int detect_running_game(char *out, size_t cap) {
    // A running Vodka/Larp process gives the exact installation path,
    // whatever drive or folder name the user chose.
    HANDLE snap = CreateToolhelp32Snapshot(0x2, 0); // TH32CS_SNAPPROCESS
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32A pe;
    memset(&pe, 0, sizeof(pe));
    pe.dwSize = sizeof(pe);
    typedef BOOL (__stdcall *Process32Fn)(HANDLE, PROCESSENTRY32A *);
    HANDLE kernel32 = GetModuleHandleA("kernel32.dll");
    Process32Fn process_first = kernel32
        ? (Process32Fn)GetProcAddress(kernel32, "Process32First") : NULL;
    Process32Fn process_next = kernel32
        ? (Process32Fn)GetProcAddress(kernel32, "Process32Next") : NULL;
    if (!process_first || !process_next) { CloseHandle(snap); return 0; }
    int found = 0;
    if (process_first(snap, &pe)) {
        do {
            if (strcmp(pe.szExeFile, "vodka.exe") &&
                strcmp(pe.szExeFile, "vodka-launcher.exe") &&
                strcmp(pe.szExeFile, "larp.exe") &&
                strcmp(pe.szExeFile, "larpcity.exe"))
                continue;
            HANDLE proc = OpenProcess(0x1000, 0, pe.th32ProcessID);
            if (!proc) continue;
            char path[1400];
            DWORD n = sizeof(path);
            if (QueryFullProcessImageNameA(proc, 0, path, &n) &&
                normalize_vodka_path(path, out, cap) && valid_game_dir(out))
                found = 1;
            CloseHandle(proc);
            if (found) break;
        } while (process_next(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}
#endif
static int try_candidate(const char *candidate, const char *source,
                         char *out, size_t cap) {
    char normalized[1200];
    if (!candidate || !normalize_vodka_path(candidate, normalized,
                                            sizeof(normalized)))
        return 0;
    if (!valid_game_dir(normalized)) return 0;
    snprintf(out, cap, "%s", normalized);
    printf("[Installation] Game detected (%s): %s\n", source, out);
    return 1;
}
static int detect_vodka(char *out, size_t cap) {
    // 1. Explicit per-user configuration or --game-path.
    if (try_candidate(g_config_game_path, "configuration", out, cap)) return 1;
#ifdef _WIN32
    // 2. Running process: exact path for any installation layout.
    if (detect_running_game(out, cap)) {
        printf("[Installation] Game detected (running process): %s\n", out);
        return 1;
    }
#endif
    // 3. Path remembered from a previous successful installation.
    if (remembered_vodka(out, cap) && valid_game_dir(out)) {
        printf("[Installation] Game found (saved path): %s\n", out);
        return 1;
    }
    // 4. Next to this executable, or one level above it.
    {
        char dir[1200], parent[1200];
        exe_dir(dir, sizeof(dir));
        if (try_candidate(dir, "next to ViceCityRich", out, cap)) return 1;
        snprintf(parent, sizeof(parent), "%s", dir);
        char *slash = strrchr(parent, '\\');
        if (slash && slash != parent) {
            *slash = 0;
            if (try_candidate(parent, "parent folder", out, cap)) return 1;
        }
    }
#ifdef _WIN32
    // 5. Common user locations, searched a few levels deep. This covers
    // Desktop, Downloads, Documents and per-user game folders.
    const char *envs[] = { "USERPROFILE", "LOCALAPPDATA", "APPDATA",
                           "PUBLIC", "ProgramFiles", "ProgramFiles(x86)", NULL };
    const char *subs[] = { "", "\\Desktop", "\\Downloads", "\\Documents",
                           "\\Games", "\\Game", NULL };
    for (int e = 0; envs[e]; e++) {
        const char *base = getenv(envs[e]);
        if (!base || !*base) continue;
        char base_copy[1024];
        snprintf(base_copy, sizeof(base_copy), "%s", base);
        for (int i = 0; subs[i]; i++) {
            char root[1400];
            snprintf(root, sizeof(root), "%s%s", base_copy, subs[i]);
            if (!is_dir(root)) continue;
            g_search_budget = 20000;
            if (search_vodka_rec(root, 4, out, cap)) {
                printf("[Installation] Game detected (user folders): %s\n", out);
                return 1;
            }
        }
    }
    // 6. Every fixed or removable drive: common roots and folder names.
    // No drive letter or installation path is assumed.
    DWORD drives = GetLogicalDrives();
    const char *roots[] = { "", "\\Games", "\\Game", "\\SteamLibrary",
                            "\\Program Files", "\\Program Files (x86)", NULL };
    const char *names[] = { "Vodka", "vodka", "Larp", "LarpCity",
                            "GTA VI", "GTAVI", "Grand Theft Auto VI",
                            "GTA6", NULL };
    for (int d = 0; d < 26; d++) {
        if (!(drives & (1u << d))) continue;
        char drive[8];
        snprintf(drive, sizeof(drive), "%c:\\", 'A' + d);
        DWORD type = GetDriveTypeA(drive);
        if (type != 3 && type != 2) continue; // fixed or removable only
        for (int r = 0; roots[r]; r++) {
            for (int n = 0; names[n]; n++) {
                char candidate[1400];
                snprintf(candidate, sizeof(candidate), "%c:%s\\%s",
                         'A' + d, roots[r], names[n]);
                if (try_candidate(candidate, "drive scan", out, cap)) return 1;
            }
            char root[1400];
            snprintf(root, sizeof(root), "%c:%s", 'A' + d, roots[r]);
            if (roots[r][0] && is_dir(root)) {
                g_search_budget = 20000;
                if (search_vodka_rec(root, 3, out, cap)) {
                    printf("[Installation] Game detected (drive scan): %s\n", out);
                    return 1;
                }
            }
        }
    }
#endif
    return 0;
}
#ifdef _WIN32
static int console_read_line(char *out, size_t cap) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (in == INVALID_HANDLE_VALUE || !in) return 0;
    DWORD got = 0;
    if (!ReadFile(in, out, (DWORD)cap - 1, &got, NULL) || got == 0) return 0;
    out[got] = 0;
    for (DWORD i = 0; i < got; i++)
        if (out[i] == '\r' || out[i] == '\n') { out[i] = 0; break; }
    return 1;
}
static int console_choice_timeout(int seconds) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (in == INVALID_HANDLE_VALUE || !in) return 1;
    DWORD wait = WaitForSingleObject(in, (DWORD)seconds * 1000);
    if (wait != WAIT_OBJECT_0) return 1;
    char line[64];
    if (!console_read_line(line, sizeof(line))) return 1;
    trim(line);
    if (line[0] == '2') return 2;
    if (line[0] == '3') return 3;
    return 1;
}
static int console_confirm(const char *question) {
    printf("%s (y/n): ", question);
    char line[64];
    if (!console_read_line(line, sizeof(line))) return 0;
    trim(line);
    return line[0] == 'o' || line[0] == 'O' || line[0] == 'y' || line[0] == 'Y';
}
#endif
static int ask_vodka_path(char *out, size_t cap) {
#ifdef _WIN32
    if (!g_console_mode) {
        return ask_path_dialog(out, cap);
    }
    printf("[Installation] Vodka could not be found automatically.\n");
    printf("[Installation] Drag the Vodka folder (or vodka.exe) into this window, then press Enter.\n");
    printf("[Installation] Or type the path, e.g. D:\\My Games\\Vodka. Enter alone to skip installation.\n");
    printf("Vodka path: ");
    char line[1200];
    if (!console_read_line(line, sizeof(line))) return 0;
    if (!normalize_vodka_path(line, out, cap)) {
        printf("[Installation] Installation skipped. Run the program again or use --install.\n");
        return 0;
    }
    char exe[1400];
    snprintf(exe, sizeof(exe), "%s\\vodka.exe", out);
    if (!file_exists(exe))
        printf("[Installation] WARNING: no vodka.exe in %s, continuing installation in its mods folder.\n", out);
    return 1;
#else
    (void)out; (void)cap; return 0;
#endif
}
static int ensure_installed(int force) {
    char vodka[1200];
    if (!detect_vodka(vodka, sizeof(vodka)) && !ask_vodka_path(vodka, sizeof(vodka)))
        return 0;
    char mods[1400];
    snprintf(mods, sizeof(mods), "%s\\mods", vodka);
    mkdir_p(mods);
    if (!is_dir(mods)) {
        printf("[Installation] FAILED: could not create %s. Write permissions? Correct path?\n", mods);
        return 0;
    }
    int ok1 = install_embedded(mods, "RichPresence.asi", ASI_BYTES, ASI_LEN, force);
    // Respect an existing ViceHook installation: it may be newer than the
    // bundled copy. Only install the bundled one when absent, or when the
    // user explicitly reinstalls.
    char vicehook_path[1500];
    snprintf(vicehook_path, sizeof(vicehook_path), "%s\\ViceHook.dll", mods);
    int ok2;
    if (!force && file_exists(vicehook_path) &&
        !bytes_equal_file(vicehook_path, VICEHOOK_BYTES, VICEHOOK_LEN)) {
        printf("[Installation] Existing ViceHook.dll kept as-is.\n");
        ok2 = 1;
    } else {
        ok2 = install_embedded(mods, "ViceHook.dll", VICEHOOK_BYTES,
                               VICEHOOK_LEN, force);
    }
    const char *bad[2] = { "ViceMenu.asi", "Kerosene.asi" };
    for (int i = 0; i < 2; i++) {
        char bp[1500];
        snprintf(bp, sizeof(bp), "%s\\%s", mods, bad[i]);
        if (file_exists(bp))
            printf("[Installation] Note: %s is present in mods (cheat menu): delete it if you do not want it.\n", bad[i]);
    }
    if (ok1 && ok2) {
        remember_vodka(vodka);
        printf("[Installation] Installation complete in %s. If the game was already running, restart it to load the plugin.\n", mods);
        return 1;
    }
    printf("[Installation] Installation incomplete, see the hints above. Presence continues anyway.\n");
    return 0;
}
static int already_installed(void) {
    char vodka[1200], pf[1400];
    vodka_path_file(pf, sizeof(pf));
    if (file_exists(pf)) return 1;
    if (remembered_vodka(vodka, sizeof(vodka))) {
        char a[1500], b[1500];
        snprintf(a, sizeof(a), "%s\\mods\\RichPresence.asi", vodka);
        snprintf(b, sizeof(b), "%s\\mods\\ViceHook.dll", vodka);
        if (file_exists(a) || file_exists(b)) return 1;
    }
    return 0;
}
#ifdef _WIN32
static void delete_tree_rec(const char *dir) {
    char pat[1500];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            char sub[1600];
            snprintf(sub, sizeof(sub), "%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) delete_tree_rec(sub);
            else if (DeleteFileA(sub)) printf("[Uninstall] Deleted: %s\n", sub);
            else printf("[Uninstall] Could not delete %s (file open?)\n", sub);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (RemoveDirectoryA(dir)) printf("[Uninstall] Folder deleted: %s\n", dir);
}
#endif
static int uninstall_all(void) {
    printf("[Uninstall] Starting uninstallation.\n");
#ifdef _WIN32
    if (autostart_set_registry(0))
        printf("[Uninstall] Windows sign-in startup entry removed.\n");
    else
        printf("[Uninstall] WARNING: could not remove the Windows sign-in startup entry.\n");
#endif
    char vodka[1200];
    int have = detect_vodka(vodka, sizeof(vodka));
    if (!have) have = ask_vodka_path(vodka, sizeof(vodka));
    if (have) {
        char mods[1400];
        snprintf(mods, sizeof(mods), "%s\\mods", vodka);
        const char *names[2] = { "RichPresence.asi", "ViceHook.dll" };
        for (int i = 0; i < 2; i++) {
            char dst[1500], bak[1600];
            snprintf(dst, sizeof(dst), "%s\\%s", mods, names[i]);
            snprintf(bak, sizeof(bak), "%s.bak", dst);
#ifdef _WIN32
            if (file_exists(dst)) {
                if (DeleteFileA(dst)) printf("[Uninstall] Removed from mods: %s\n", dst);
                else printf("[Uninstall] FAILED to remove %s: game running? Close GTA VI and try again.\n", dst);
            } else printf("[Uninstall] %s already absent from mods.\n", names[i]);
            if (file_exists(bak)) {
                if (!file_exists(dst) && MoveFileA(bak, dst))
                    printf("[Uninstall] Backup restored: %s\n", dst);
                else printf("[Uninstall] Backup kept as-is: %s\n", bak);
            }
#endif
        }
    } else {
        printf("[Uninstall] Vodka not found: nothing to remove from mods.\n");
    }
#ifdef _WIN32
    char logs[1200] = "", old_logs[1200] = "", state[1200];
    {
        char documents[1100] = "";
        if (documents_dir(documents, sizeof(documents))) {
            build_logs_path(documents, "ViceCityRich", logs, sizeof(logs));
            build_logs_path(documents, "Logs GTARICH", old_logs, sizeof(old_logs));
        } else if (g_logs_dir[0]) {
            snprintf(logs, sizeof(logs), "%s", g_logs_dir);
        } else {
            char dir[1024];
            exe_dir(dir, sizeof(dir));
            snprintf(logs, sizeof(logs), "%s\\Logs", dir);
        }
    }
    state_dir(state, sizeof(state));
    printf("[Uninstall] Local data: log folders (%s and %s) and %s.\n", logs, old_logs, state);
    int del = g_console_mode
        ? console_confirm("[Uninstall] Also delete the log folders (Documents\\ViceCityRich and Documents\\Logs GTARICH) and the local data?")
        : confirm_dialog(L()->delete_title, L()->delete_text);
    if (del) {
        mini_log_close();
        if (is_dir(logs)) delete_tree_rec(logs);
        if (old_logs[0] && is_dir(old_logs)) delete_tree_rec(old_logs);
        if (g_logs_dir[0] && strcmp(g_logs_dir, logs) &&
            strcmp(g_logs_dir, old_logs) && is_dir(g_logs_dir))
            delete_tree_rec(g_logs_dir);
        if (is_dir(state)) delete_tree_rec(state);
        printf("[Uninstall] Local data deleted.\n");
    } else {
        printf("[Uninstall] Logs and local data kept.\n");
    }
#endif
    printf("[Uninstall] Done. You can delete GTA6RichPresence.exe.\n");
    return 0;
}
int main(int argc, char **argv) {
#ifdef _WIN32
    // Presence publishing must never compete with the game for CPU.
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    // With no option, the program stays in the background with its icon
    // near the clock. Explicit options open the console.
    int explicit_mode = 0;
    char after_update_old[1500] = "";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--console")) g_console_mode = 1;
        if (!strcmp(argv[i], "--background")) continue;
        // Internal relaunch flag after a manual update: background
        // mode, with the previous executable to clean up.
        if (!strcmp(argv[i], "--after-update") && i + 1 < argc) {
            snprintf(after_update_old, sizeof(after_update_old), "%s",
                     argv[i + 1]);
            i++;
            continue;
        }
        if (argv[i][0] == '-' && argv[i][1] == '-' &&
            strcmp(argv[i], "--background"))
            explicit_mode = 1;
    }
    if (g_console_mode || explicit_mode) {
        if (!AttachConsole(0xFFFFFFFFUL)) AllocConsole();
        g_console_mode = 1;
    }
    SetConsoleOutputCP(65001);
    log_init();
    {
        Config early_cfg = load_config();
        init_language(early_cfg.language);
        snprintf(g_status, sizeof(g_status), "%s", L()->waiting_both);
        if (!explicit_mode)
            apply_startup_preference(early_cfg.start_with_windows);
        apply_medal_priority_preference(early_cfg.prioritize_over_medal);
    }
    if (!explicit_mode) {
        HANDLE mutex = NULL;
        // After an update, the previous process is still exiting:
        // wait for it to release the single-instance mutex.
        for (int attempt = 0; attempt < 240; attempt++) {
            mutex = CreateMutexA(NULL, 0, "GTA6RichPresence-SingleInstance");
            if (!mutex || GetLastError() != 183) break;
            CloseHandle(mutex);
            mutex = NULL;
            if (!after_update_old[0]) break;
            Sleep(250);
        }
        if (!mutex) {
            printf("[Background] GTA6RichPresence is already running in the background, near the clock.\n");
            info_dialog("GTA6RichPresence", L()->already);
            return 0;
        }
        if (!after_update_old[0]) {
            // Leftover from an interrupted earlier update, if any.
            char self[1400], stale[1500];
            DWORD n = GetModuleFileNameA(NULL, self, sizeof(self));
            if (n && n < sizeof(self)) {
                snprintf(stale, sizeof(stale), "%s.old", self);
                SetFileAttributesA(stale, FILE_ATTRIBUTE_NORMAL);
                if (DeleteFileA(stale))
                    printf("[Update] Removed leftover %s.\n", stale);
            }
        }
        tray_start();
    }
    unsigned long long t0 = mini_tick_ms();
#endif
    printf("GTA VI Rich Presence %s: starting.\n", VCR_VERSION_LABEL);
#ifdef _WIN32
    printf("[Startup] Loading places... (%llu ms)\n", mini_tick_ms() - t0);
#endif
    load_places();
    build_district_centers();
    printf("GTA VI Rich Presence: %d places loaded.\n", g_nplaces);
#ifdef _WIN32
    printf("[Startup] Places ready in %llu ms.\n", mini_tick_ms() - t0);
#endif
    if (argc >= 2 && !strcmp(argv[1], "--language-examples")) {
        Resolved r;
        resolve(491.9f, -523.0f, &r);
        for (int i = 0; i < LANG_COUNT; i++) {
            char roaming[512], mission[512], hover_jason[256], hover_lucia[256];
            format_roaming(&LANGS[i], &r, roaming, sizeof(roaming));
            format_mission(&LANGS[i], "What's in the Bag?", 2, mission, sizeof(mission));
            format_playing_as("Jason", hover_jason, sizeof(hover_jason));
            format_playing_as("Lucia", hover_lucia, sizeof(hover_lucia));
            printf("%s | %s | %s | %s | %s\n", LANGS[i].code, roaming, mission,
                   hover_jason, hover_lucia);
        }
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "--place")) {
        float x = (float)atof(argv[2]), y = (float)atof(argv[3]);
        if (argc >= 5) {
            int idx = lang_by_code(argv[4]);
            if (idx >= 0) g_lang_idx = idx;
        }
        Resolved r;
        char roaming[512];
        resolve(x, y, &r);
        format_roaming(L(), &r, roaming, sizeof(roaming));
        printf("%s\n", roaming);
        return 0;
    }
#ifndef _WIN32
    printf("Linux version: %d places loaded. Use --place <x> <y>.\n", g_nplaces);
    return 0;
#else
    Config cfg = load_config();
    g_discord_pipe = cfg.discord_pipe;
    snprintf(g_config_game_path, sizeof(g_config_game_path), "%s", cfg.game_path);
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--game-path"))
            snprintf(g_config_game_path, sizeof(g_config_game_path), "%s",
                     argv[i + 1]);
    int shared_app = cfg.client_id[0] == 0;
    const char *client_id = shared_app ? DEFAULT_CLIENT_ID : cfg.client_id;
    printf("Configuration ready: client_id %s (%s).\n", client_id,
           shared_app ? "shared ViceCityRich application"
                      : "custom application from config.ini");
    if (argc >= 2 && !strcmp(argv[1], "--detect-game")) {
        char detected[1200];
        if (detect_vodka(detected, sizeof(detected))) {
            printf("Detected game folder: %s\n", detected);
            return 0;
        }
        printf("No game installation detected automatically.\n");
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "--test-discord"))
        return run_test_discord(client_id);
    if (argc >= 2 && !strcmp(argv[1], "--uninstall"))
        return uninstall_all();
    if (argc >= 2 && !strcmp(argv[1], "--update")) {
        // Hold the single-instance mutex so a relaunched updated
        // process waits for this one, and refuse to swap the
        // executable under a running background instance.
        HANDLE mutex = CreateMutexA(NULL, 0,
                                    "GTA6RichPresence-SingleInstance");
        if (mutex && GetLastError() == 183) {
            printf("[Update] GTA6RichPresence is already running: use "
                   "\"Check for updates\" in its tray menu instead.\n");
            return 1;
        }
        run_update_check();
        return 0;
    }
    if (argc >= 2 && (!strcmp(argv[1], "--install") ||
                      !strcmp(argv[1], "--reinstall"))) {
        ensure_installed(1);
    } else if (already_installed() && !g_console_mode) {
        ensure_installed(0);
    } else if (already_installed()) {
        printf("\nGTA6RichPresence is already installed. What would you like to do?\n");
        printf("  1. Start presence (default)\n");
        printf("  2. Reinstall (rewrite the plugin and ViceHook in Vodka)\n");
        printf("  3. Uninstall completely\n");
        printf("Your choice (Enter or 5 seconds with no answer = start): ");
        int choice = console_choice_timeout(5);
        printf("\n");
        if (choice == 3) return uninstall_all();
        if (choice == 2) ensure_installed(1);
        else ensure_installed(0);
    } else {
        printf("[Installation] First launch: automatic installation into Vodka...\n");
        if (ensure_installed(0) && !g_console_mode)
            tray_notify(L()->installed_title, L()->installed_text);
    }
    if (after_update_old[0]) {
        // The plugin was reinstalled by the startup path above; now
        // remove the previous executable and tell the user.
        int removed = 0;
        for (int attempt = 0; attempt < 20 && !removed; attempt++) {
            SetFileAttributesA(after_update_old, FILE_ATTRIBUTE_NORMAL);
            removed = DeleteFileA(after_update_old);
            if (!removed) Sleep(250);
        }
        printf("[Update] Previous executable %s %s.\n", after_update_old,
               removed ? "deleted" : "could not be deleted yet");
        char done_msg[1024];
        update_format(L()->update_done, VCR_VERSION_LABEL,
                      done_msg, sizeof(done_msg));
        tray_notify("GTA6RichPresence", done_msg);
    }
    char spath[1200];
    state_path(spath, sizeof(spath));
    printf("Watched game file: %s\n", spath);
    printf("Waiting for the game (state.json) and Discord... Ctrl+C to quit.\n");
    printf("Each step is shown here and in the Documents\\ViceCityRich log: if something gets stuck, send the latest log file.\n");

    int connected = 0;
    long long session_start = 0, last_send_ts = 0, last_connect_try = 0;
    long long last_wait_log = 0;
    int last_wait_code = -1;
    char last_sent[4096] = "";
    for (;;) {
        if (g_tray_action == 1) {
            g_tray_action = 0;
            printf("[Background] Reinstallation requested from the tray menu.\n");
            ensure_installed(1);
            tray_notify("GTA6RichPresence", L()->reinstall_done);
        } else if (g_tray_action == 2) {
            printf("[Background] Uninstallation requested from the tray menu.\n");
            if (connected) discord_set_activity("null");
            tray_remove();
            return uninstall_all();
        } else if (g_tray_action == 3) {
            printf("[Background] Quit requested from the tray menu.\n");
            if (connected) discord_set_activity("null");
            tray_remove();
            return 0;
        } else if (g_tray_action == 5) {
            g_tray_action = 0;
            int enabled = toggle_start_with_windows();
            tray_notify("GTA6RichPresence",
                        enabled ? L()->startup_enabled
                                : L()->startup_disabled);
        } else if (g_tray_action == 6) {
            g_tray_action = 0;
            int enabled = toggle_medal_priority();
            tray_notify("GTA6RichPresence",
                        enabled ? L()->medal_priority_enabled
                                : L()->medal_priority_disabled);
        } else if (g_tray_action == 4) {
            g_tray_action = 0;
            printf("[Background] Update check requested from the tray menu.\n");
            if (run_update_check()) {
                if (connected) discord_set_activity("null");
                tray_remove();
                return 0;
            }
        }
        State st;
        memset(&st, 0, sizeof(st));
        int code = read_state(&st);
        if (!g_lang_manual && code == STATE_OK && st.language_code[0]) {
            int idx = lang_by_code(st.language_code);
            if (idx >= 0 && idx != g_lang_idx)
                set_language(idx, 0, "game");
        }
        long long age = (code == STATE_OK) ? now_sec() - st.ts : -1;
        int fresh = code == STATE_OK && st.in_game && age >= -5 && age <= 45;
        // Connect to Discord from startup.
        if (connected && g_handshake_state == -2) {
            discord_close();
            connected = 0;
            last_sent[0] = 0;
            printf("[Discord] Connection lost, retrying in 5 s...\n");
            last_connect_try = now_sec() - 10;
        }
        static int connect_backoff = 30;
        if (!connected && now_sec() - last_connect_try >= connect_backoff) {
            last_connect_try = now_sec();
            connected = discord_connect(client_id);
            if (!connected) {
                printf("[Discord] Retrying connection in %d s...\n", connect_backoff);
                if (connect_backoff < 120) connect_backoff *= 2;
            } else {
                connect_backoff = 30;
                printf("[Discord] Connected: presence will be sent as soon as the game is detected.\n");
            }
        }
        if (!fresh) {
            if (session_start != 0) {
                if (connected) discord_set_activity("null");
                session_start = 0; last_sent[0] = 0;
                g_medal_running = -1;
                g_medal_last_check = 0;
                printf("Game closed or paused: presence cleared.\n");
                last_wait_code = -1;
            }
            // Waiting log, on change then every ten seconds.
            int wait_code = code == STATE_ABSENT ? 1
                          : code == STATE_UNREADABLE ? 2
                          : !st.in_game ? 3 : 4;
            if (wait_code != last_wait_code || now_sec() - last_wait_log >= 60) {
                last_wait_code = wait_code;
                last_wait_log = now_sec();
                if (wait_code == 1)
                    printf("[Game] Waiting: state.json missing (%s). Start GTA VI under Vodka "
                           "(RichPresence.asi plugin + ViceHook.dll in the mods folder), "
                           "or restart the game if it was already running before installation.\n", spath);
                else if (wait_code == 2)
                    printf("[Game] Waiting: state.json present but unreadable (%s). "
                           "The plugin may be writing an old version of the file: restart the game.\n", spath);
                else if (wait_code == 3)
                    printf("[Game] Waiting: the plugin responds but reports 'not in game' "
                           "(character %s, state.json %lld s old). Load a save.\n",
                           st.character, age);
                else
                    printf("[Game] Waiting: state.json stale (%lld s old, character %s). "
                           "The game is closed, paused for a long time, or the plugin stopped writing: restart the game.\n",
                           age, st.character);
            }
            snprintf(g_status, sizeof(g_status), "%s",
                     connected ? L()->waiting_game : L()->waiting_both);
            mini_log_flush();
            sleep_secs(5);
            continue;
        }
        last_wait_code = -1;
        if (session_start == 0) {
            session_start = now_sec();
            printf("In game: %s (fresh state.json, %lld s old).\n", st.character, age);
        }
        // Reuse the previous place when the player barely moved and
        // nothing else changed: resolving scans all places.
        static float cache_x = 1e9f, cache_y = 1e9f;
        static int cache_mission = -1, cache_lang = -1;
        static char cache_character[64] = "", cache_mission_name[256] = "";
        static char cache_details[1024] = "";
        float mdx = st.x - cache_x, mdy = st.y - cache_y;
        int reuse = cache_details[0] && mdx * mdx + mdy * mdy < 10000.0f &&
                    cache_mission == st.in_mission && cache_lang == g_lang_idx &&
                    !strcmp(cache_character, st.character) &&
                    !strcmp(cache_mission_name, st.mission);
        Resolved r;
        char tmp[1024], tmp2[1024], details[1024];
        if (reuse) {
            snprintf(details, sizeof(details), "%s", cache_details);
            goto details_ready;
        }
        if (!st.in_mission) resolve(st.x, st.y, &r);
        if (st.in_mission) {
            format_mission(L(), st.mission, st.chapter, details, sizeof(details));
        } else if (!strcmp(cfg.details_template, DEFAULT_DETAILS_TEMPLATE)) {
            format_roaming(L(), &r, details, sizeof(details));
        } else {
            char place_phrase[512];
            format_place_phrase(L(), &r, place_phrase, sizeof(place_phrase));
            replace_all(cfg.details_template, "{place_phrase}", place_phrase, tmp, sizeof(tmp));
            replace_all(tmp, "{district}", r.district, tmp2, sizeof(tmp2));
            replace_all(tmp2, "{city}", r.city, tmp, sizeof(tmp));
            replace_all(tmp, "{landmark}", r.landmark, tmp2, sizeof(tmp2));
            replace_all(tmp2, "{place}", r.place, details, sizeof(details));
        }
        cache_x = st.x; cache_y = st.y;
        cache_mission = st.in_mission; cache_lang = g_lang_idx;
        snprintf(cache_character, sizeof(cache_character), "%s", st.character);
        snprintf(cache_mission_name, sizeof(cache_mission_name), "%s", st.mission);
        snprintf(cache_details, sizeof(cache_details), "%s", details);
    details_ready:;
        const char *small = cfg.small_unknown, *small_name = "";
        if (!strcmp(st.character, "jason")) { small = cfg.small_jason; small_name = "Jason"; }
        else if (!strcmp(st.character, "lucia")) { small = cfg.small_lucia; small_name = "Lucia"; }
        else if (!strcmp(st.character, "both")) { small = cfg.small_both; small_name = "Jason & Lucia"; }
        char small_hover[256] = "";
        if (small_name[0])
            format_playing_as(small_name, small_hover, sizeof(small_hover));

        char assets[1024] = "";
        {
            char parts[1024] = "";
            if (cfg.large_image[0]) {
                char ei[256], et[512];
                esc(cfg.large_image, ei, sizeof(ei));
                esc(cfg.large_text, et, sizeof(et));
                snprintf(parts + strlen(parts), sizeof(parts) - strlen(parts),
                         "\"large_image\":\"%s\",\"large_text\":\"%s\"", ei, et);
            }
            if (small[0]) {
                char es[256], eh[512];
                esc(small, es, sizeof(es));
                esc(small_hover, eh, sizeof(eh));
                if (parts[0]) strncat(parts, ",", sizeof(parts) - strlen(parts) - 1);
                if (cfg.small_text && small_hover[0])
                    snprintf(parts + strlen(parts), sizeof(parts) - strlen(parts),
                             "\"small_image\":\"%s\",\"small_text\":\"%s\"", es, eh);
                else
                    snprintf(parts + strlen(parts), sizeof(parts) - strlen(parts),
                             "\"small_image\":\"%s\"", es);
            }
            if (parts[0]) snprintf(assets, sizeof(assets), ",\"assets\":{%s}", parts);
        }
        snprintf(g_status, sizeof(g_status), "%s: %s, %s",
                 L()->in_game, small_name[0] ? small_name : st.character, details);
        char activity[4096];
        build_activity(details, "", session_start, assets, activity, sizeof(activity));
        if (connected && g_last_activity_sent && !g_activity_answered &&
            !g_activity_timeout_logged && now_sec() - g_last_activity_sent >= 5) {
            g_activity_timeout_logged = 1;
            printf("[Discord] No response to SET_ACTIVITY for 5 s: "
                   "Discord neither confirms nor rejects. Hints: is the Discord desktop "
                   "client running and signed in to the same account? The images may also "
                   "still be propagating "
                   "on Discord's side, or the activity may be hidden by privacy settings.\n");
        }
        int changed = strcmp(activity, last_sent) != 0;
        long long since_last_send = now_sec() - last_send_ts;
        // Medal priority only applies to a fresh in-game state with
        // Discord connected. It refreshes the unchanged activity at
        // the same 20-second minimum used for changed activities;
        // without Medal, the normal changed/600-second rules apply.
        int medal_priority = connected &&
                             update_medal_detection(now_sec());
        if ((changed && since_last_send >= 20) ||
            since_last_send >= 600 ||
            (medal_priority && since_last_send >= 20)) {
            if (connected) {
                static int send_logged = 0;
                if (!send_logged) { send_logged = 1; printf("[Discord] Sending SET_ACTIVITY: %s\n", details); }
                if (discord_set_activity(activity)) {
                    snprintf(last_sent, sizeof(last_sent), "%s", activity);
                    last_send_ts = now_sec();
                } else { discord_close(); connected = 0; last_connect_try = now_sec() - 10; }
            } else {
                printf("[Discord] In game (%s) but Discord not connected: presence pending, "
                       "retrying connection in a few seconds.\n", details);
                last_send_ts = now_sec();
            }
        }
        mini_log_flush();
        sleep_secs(5);
    }
#endif
}
