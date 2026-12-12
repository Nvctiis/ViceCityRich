// Windows mini-runtime without a CRT.
#include "minilib.h"

void *malloc(size_t n) { return HeapAlloc(GetProcessHeap(), 0, n ? n : 1); }
void *realloc(void *p, size_t n) {
    if (!p) return malloc(n);
    return HeapReAlloc(GetProcessHeap(), 0, p, n ? n : 1);
}
void free(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

void *memcpy(void *d, const void *s, size_t n) {
    unsigned char *dd = d; const unsigned char *ss = s;
    for (size_t i = 0; i < n; i++) dd[i] = ss[i];
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    unsigned char *dd = d; const unsigned char *ss = s;
    if (dd < ss) { for (size_t i = 0; i < n; i++) dd[i] = ss[i]; }
    else { for (size_t i = n; i-- > 0;) dd[i] = ss[i]; }
    return d;
}
void *memset(void *d, int c, size_t n) {
    unsigned char *dd = d;
    for (size_t i = 0; i < n; i++) dd[i] = (unsigned char)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *aa = a, *bb = b;
    for (size_t i = 0; i < n; i++) if (aa[i] != bb[i]) return aa[i] - bb[i];
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i]) return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}
char *strchr(const char *s, int c) {
    for (;; s++) { if (*s == c) return (char *)s; if (!*s) return NULL; }
}
char *strrchr(const char *s, int c) {
    const char *last = NULL;
    for (;; s++) { if (*s == c) last = s; if (!*s) return (char *)last; }
}
char *strstr(const char *h, const char *n) {
    if (!*n) return (char *)h;
    size_t nl = strlen(n);
    for (; *h; h++) if (!strncmp(h, n, nl)) return (char *)h;
    return NULL;
}
char *strncat(char *d, const char *s, size_t n) {
    size_t dl = strlen(d), i = 0;
    while (i < n && s[i]) { d[dl + i] = s[i]; i++; }
    d[dl + i] = 0;
    return d;
}
static int is_delim(char c, const char *delim) {
    for (; *delim; delim++) if (c == *delim) return 1;
    return 0;
}
char *strtok_r(char *str, const char *delim, char **save) {
    char *p = str ? str : *save;
    if (!p) return NULL;
    while (*p && is_delim(*p, delim)) p++;
    if (!*p) { *save = p; return NULL; }
    char *start = p;
    while (*p && !is_delim(*p, delim)) p++;
    if (*p) { *p = 0; *save = p + 1; } else *save = p;
    return start;
}
double strtod(const char *s, char **end) {
    const char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    int neg = 0;
    if (*p == '-' || *p == '+') { neg = (*p == '-'); p++; }
    double v = 0; int any = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; any = 1; }
    if (*p == '.') {
        p++; double f = 0.1;
        while (*p >= '0' && *p <= '9') { v += (*p - '0') * f; f /= 10; p++; any = 1; }
    }
    if (any && (*p == 'e' || *p == 'E')) {
        const char *q = p + 1; int eneg = 0, e = 0, eany = 0;
        if (*q == '-' || *q == '+') { eneg = (*q == '-'); q++; }
        while (*q >= '0' && *q <= '9') { e = e * 10 + (*q - '0'); q++; eany = 1; }
        if (eany) {
            double m = 1;
            for (int i = 0; i < e; i++) m *= 10;
            v = eneg ? v / m : v * m;
            p = q;
        }
    }
    if (end) *end = (char *)(any ? p : s);
    return neg ? -v : v;
}
float strtof(const char *s, char **end) { return (float)strtod(s, end); }
double atof(const char *s) { return strtod(s, NULL); }

static char env_buf[2048];
char *getenv(const char *name) {
    DWORD n = GetEnvironmentVariableA(name, env_buf, sizeof(env_buf));
    if (n == 0 || n >= sizeof(env_buf)) return NULL;
    return env_buf;
}
long long mini_time(void) {
    unsigned long long ft = 0;
    GetSystemTimeAsFileTime(&ft);
    // Convert FILETIME to Unix seconds.
    return (long long)(ft / 10000000ULL) - 11644473600LL;
}

// Files
FILE *fopen(const char *path, const char *mode) {
    int write = 0;
    for (const char *p = mode; *p; p++) if (*p == 'w' || *p == 'a' || *p == '+') write = 1;
    HANDLE h = CreateFileA(path, write ? GENERIC_WRITE : GENERIC_READ,
                           0x1 | 0x2, NULL,
                           write ? CREATE_ALWAYS : OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    FILE *f = (FILE *)malloc(sizeof(FILE));
    if (!f) { CloseHandle(h); return NULL; }
    f->h = h;
    return f;
}
int fclose(FILE *f) { if (f) { CloseHandle(f->h); free(f); } return 0; }
size_t fread(void *buf, size_t sz, size_t n, FILE *f) {
    DWORD got = 0;
    if (!ReadFile(f->h, buf, (DWORD)(sz * n), &got, NULL)) return 0;
    return sz ? got / sz : 0;
}
size_t fwrite(const void *buf, size_t sz, size_t n, FILE *f) {
    DWORD put = 0;
    if (!WriteFile(f->h, buf, (DWORD)(sz * n), &put, NULL)) return 0;
    return sz ? put / sz : 0;
}
int fseek(FILE *f, long off, int whence) {
    DWORD r = SetFilePointer(f->h, off, NULL, (DWORD)whence);
    return r == 0xFFFFFFFFUL ? -1 : 0;
}
long ftell(FILE *f) {
    DWORD r = SetFilePointer(f->h, 0, NULL, 1);
    return r == 0xFFFFFFFFUL ? -1 : (long)r;
}
int fputs(const char *s, FILE *f) { return fwrite(s, 1, strlen(s), f) ? 0 : -1; }

// Formatting
static int fmt_ull(char *out, unsigned long long v, int neg) {
    char tmp[24]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = 0;
    if (neg) out[o++] = '-';
    while (n) out[o++] = tmp[--n];
    out[o] = 0;
    return o;
}
static int vsnprintf_mini(char *out, size_t cap, const char *fmt, va_list ap) {
    size_t o = 0;
    #define PUT(c) do { if (o + 1 < cap) out[o] = (c); o++; } while (0)
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { PUT(*p); continue; }
        p++;
        if (*p == '%') { PUT('%'); continue; }
        int is_long = 0, is_llong = 0;
        if (*p == 'l') { is_long = 1; p++; if (*p == 'l') { is_llong = 1; p++; } }
        char num[32]; const char *str = NULL;
        switch (*p) {
        case 's': str = va_arg(ap, const char *); if (!str) str = "(null)"; break;
        case 'c': num[0] = (char)va_arg(ap, int); num[1] = 0; str = num; break;
        case 'd': case 'i': {
            long long v = is_llong ? va_arg(ap, long long)
                        : is_long ? va_arg(ap, long) : va_arg(ap, int);
            fmt_ull(num, v < 0 ? (unsigned long long)(-v) : (unsigned long long)v, v < 0);
            str = num; break;
        }
        case 'u': {
            unsigned long long v = is_llong ? va_arg(ap, unsigned long long)
                        : is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            fmt_ull(num, v, 0); str = num; break;
        }
        default: PUT('%'); if (*p) PUT(*p); continue;
        }
        for (; *str; str++) PUT(*str);
    }
    if (cap) out[o < cap ? o : cap - 1] = 0;
    return (int)o;
    #undef PUT
}
int snprintf(char *out, size_t cap, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vsnprintf_mini(out, cap, fmt, ap);
    va_end(ap);
    return r;
}
// Logging: mirror console output to the log file immediately.
static HANDLE g_log_handle = INVALID_HANDLE_VALUE;
void mini_log_flush(void);
int mini_log_open(const char *path) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0x1 | 0x2, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    g_log_handle = h;
    return 1;
}
void mini_log_close(void) {
    mini_log_flush();
    if (g_log_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log_handle);
        g_log_handle = INVALID_HANDLE_VALUE;
    }
}
static char g_log_buf[8192];
static int g_log_len = 0;
static unsigned long long g_log_written = 0;
void mini_log_flush(void) {
    if (g_log_handle != INVALID_HANDLE_VALUE && g_log_len > 0 &&
        g_log_written < 512ULL * 1024) {
        DWORD put = 0;
        WriteFile(g_log_handle, g_log_buf, (DWORD)g_log_len, &put, NULL);
        g_log_written += put;
    }
    g_log_len = 0;
}
void mini_log_write(const char *buf, int n) {
    // Buffered and capped: synchronous log writes into a possibly
    // synced Documents folder must not disturb a game session.
    if (n <= 0 || g_log_written >= 512ULL * 1024) return;
    if (n > (int)sizeof(g_log_buf)) { mini_log_flush(); 
        if (g_log_handle != INVALID_HANDLE_VALUE) { DWORD put=0; WriteFile(g_log_handle, buf, (DWORD)n, &put, NULL); g_log_written += put; }
        return;
    }
    if (g_log_len + n > (int)sizeof(g_log_buf)) mini_log_flush();
    memcpy(g_log_buf + g_log_len, buf, (size_t)n);
    g_log_len += n;
}
int printf(const char *fmt, ...) {
    // Local buffer: log lines from different threads do not interleave.
    char buf[8192];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf_mini(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 1) n = (int)sizeof(buf) - 1;
    DWORD put = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), buf, (DWORD)n, &put, NULL);
    mini_log_write(buf, n);
    return n;
}
int fflush(void *f) { (void)f; return 0; }

// Entry point and command line
int main(int argc, char **argv);
void mainCRTStartup(void) {
    char *cmd = GetCommandLineA();
    static char buf[4096];
    static char *argv[64];
    size_t n = strlen(cmd);
    if (n >= sizeof(buf)) n = sizeof(buf) - 1;
    memcpy(buf, cmd, n); buf[n] = 0;
    int argc = 0;
    char *p = buf;
    while (*p && argc < 63) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++; argv[argc++] = p;
            while (*p && *p != '"') p++;
            if (*p) *p++ = 0;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = 0;
        }
    }
    argv[argc] = NULL;
    ExitProcess((unsigned)main(argc, argv));
}
// puts writes directly, without going through printf.
int puts(const char *s) {
    size_t n = strlen(s);
    DWORD put = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, (DWORD)n, &put, NULL);
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "\n", 1, &put, NULL);
    mini_log_write(s, (int)n);
    mini_log_write("\n", 1);
    return 0;
}
unsigned long long mini_tick_ms(void) { return GetTickCount64(); }
void __main(void) {}
