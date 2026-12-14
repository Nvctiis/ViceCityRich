// Windows mini-runtime without a CRT.
// Declarations used by the companion; implementations live in minilib.c.
#ifndef MINILIB_H
#define MINILIB_H
#include <stddef.h>
#include <stdarg.h>

typedef void *HANDLE;
typedef unsigned long DWORD;
typedef int BOOL;
typedef long LONG;
typedef HANDLE HMODULE;
#define INVALID_HANDLE_VALUE ((HANDLE)(long long)-1)
#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0x80
#define ERROR_ALREADY_EXISTS 183
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_INPUT_HANDLE ((DWORD)-10)
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFUL
#define FILE_FLAG_OVERLAPPED 0x40000000UL
#define ERROR_IO_PENDING 997
#define INFINITE 0xFFFFFFFFUL
#define WAIT_OBJECT_0 0
typedef struct {
    unsigned long long Internal;
    unsigned long long InternalHigh;
    unsigned long Offset;
    unsigned long OffsetHigh;
    HANDLE hEvent;
} OVERLAPPED;

__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL __stdcall ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
__declspec(dllimport) BOOL __stdcall WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
__declspec(dllimport) BOOL __stdcall CloseHandle(HANDLE);
__declspec(dllimport) HANDLE __stdcall CreateThread(void *, size_t, DWORD (__stdcall *)(void *), void *, DWORD, DWORD *);
__declspec(dllimport) void __stdcall Sleep(DWORD);
__declspec(dllimport) DWORD __stdcall GetModuleFileNameA(HANDLE, char *, DWORD);
__declspec(dllimport) DWORD __stdcall GetModuleFileNameW(HANDLE, unsigned short *, DWORD);
__declspec(dllimport) HMODULE __stdcall LoadLibraryA(const char *);
__declspec(dllimport) BOOL __stdcall CreateDirectoryA(const char *, void *);
__declspec(dllimport) DWORD __stdcall GetLastError(void);
__declspec(dllimport) DWORD __stdcall GetCurrentProcessId(void);
__declspec(dllimport) HANDLE __stdcall GetCurrentProcess(void);
__declspec(dllimport) HANDLE __stdcall GetCurrentThread(void);
__declspec(dllimport) BOOL __stdcall SetPriorityClass(HANDLE, DWORD);
__declspec(dllimport) BOOL __stdcall SetThreadPriority(HANDLE, int);
#define BELOW_NORMAL_PRIORITY_CLASS 0x00004000UL
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
__declspec(dllimport) BOOL __stdcall SetConsoleOutputCP(unsigned);
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD);
__declspec(dllimport) char *__stdcall GetCommandLineA(void);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
__declspec(dllimport) HANDLE __stdcall GetProcessHeap(void);
__declspec(dllimport) void *__stdcall HeapAlloc(HANDLE, DWORD, size_t);
__declspec(dllimport) void *__stdcall HeapReAlloc(HANDLE, DWORD, void *, size_t);
__declspec(dllimport) BOOL __stdcall HeapFree(HANDLE, DWORD, void *);
__declspec(dllimport) DWORD __stdcall GetEnvironmentVariableA(const char *, char *, DWORD);
__declspec(dllimport) void __stdcall GetSystemTimeAsFileTime(unsigned long long *);
__declspec(dllimport) DWORD __stdcall SetFilePointer(HANDLE, long, long *, DWORD);
__declspec(dllimport) BOOL __stdcall WaitNamedPipeA(const char *, DWORD);
typedef struct { unsigned short wYear,wMonth,wDayOfWeek,wDay,wHour,wMinute,wSecond,wMilliseconds; } SYSTEMTIME;
__declspec(dllimport) void __stdcall GetLocalTime(SYSTEMTIME *);
__declspec(dllimport) unsigned long long __stdcall GetTickCount64(void);
__declspec(dllimport) HANDLE __stdcall CreateEventA(void *, BOOL, BOOL, const char *);
__declspec(dllimport) DWORD __stdcall WaitForSingleObject(HANDLE, DWORD);
__declspec(dllimport) BOOL __stdcall GetOverlappedResult(HANDLE, OVERLAPPED *, DWORD *, BOOL);
__declspec(dllimport) BOOL __stdcall CancelIoEx(HANDLE, OVERLAPPED *);
__declspec(dllimport) BOOL __stdcall DeleteFileA(const char *);
__declspec(dllimport) BOOL __stdcall MoveFileA(const char *, const char *);
__declspec(dllimport) BOOL __stdcall MoveFileExA(const char *, const char *, DWORD);
__declspec(dllimport) BOOL __stdcall SetFileAttributesA(const char *, DWORD);
#define MOVEFILE_REPLACE_EXISTING 0x1UL
#define FILE_ATTRIBUTE_READONLY 0x1UL
typedef struct {
    DWORD cb; char *lpReserved, *lpDesktop, *lpTitle;
    DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars;
    DWORD dwFillAttribute, dwFlags;
    unsigned short wShowWindow, cbReserved2;
    unsigned char *lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOA;
typedef struct {
    HANDLE hProcess, hThread;
    DWORD dwProcessId, dwThreadId;
} PROCESS_INFORMATION;
__declspec(dllimport) BOOL __stdcall CreateProcessA(const char *, char *, void *, void *, BOOL, DWORD, void *, const char *, STARTUPINFOA *, PROCESS_INFORMATION *);
__declspec(dllimport) BOOL __stdcall RemoveDirectoryA(const char *);
__declspec(dllimport) DWORD __stdcall GetFileAttributesA(const char *);
typedef struct {
    DWORD dwFileAttributes;
    unsigned long long ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    char cFileName[260];
    char cAlternateFileName[14];
    DWORD dwFileType, dwCreatorType;
    unsigned short wFinderFlags;
} WIN32_FIND_DATAA;
__declspec(dllimport) HANDLE __stdcall FindFirstFileA(const char *, WIN32_FIND_DATAA *);
__declspec(dllimport) BOOL __stdcall FindNextFileA(HANDLE, WIN32_FIND_DATAA *);
__declspec(dllimport) BOOL __stdcall FindClose(HANDLE);
__declspec(dllimport) DWORD __stdcall GetLogicalDrives(void);
__declspec(dllimport) DWORD __stdcall GetDriveTypeA(const char *);
__declspec(dllimport) HANDLE __stdcall CreateToolhelp32Snapshot(DWORD, DWORD);
typedef struct {
    DWORD dwSize, cntUsage, th32ProcessID;
    unsigned long long th32DefaultHeapID;
    DWORD th32ModuleID, cntThreads, th32ParentProcessID;
    long pcPriClassBase;
    DWORD dwFlags;
    char szExeFile[260];
} PROCESSENTRY32A;
__declspec(dllimport) void *__stdcall GetProcAddress(HANDLE, const char *);
__declspec(dllimport) HANDLE __stdcall OpenProcess(DWORD, BOOL, DWORD);
__declspec(dllimport) BOOL __stdcall QueryFullProcessImageNameA(HANDLE, DWORD, char *, DWORD *);
__declspec(dllimport) HANDLE __stdcall CreateMutexA(void *, BOOL, const char *);
__declspec(dllimport) BOOL __stdcall AllocConsole(void);
__declspec(dllimport) BOOL __stdcall AttachConsole(DWORD);
__declspec(dllimport) HANDLE __stdcall GetModuleHandleA(const char *);
// Windows interface: notification icon, menu and dialogs.
typedef HANDLE HWND; typedef HANDLE HMENU; typedef HANDLE HICON; typedef HANDLE HINSTANCE;
typedef unsigned int UINT; typedef unsigned long long WPARAM; typedef long long LPARAM;
typedef long long LRESULT;
typedef struct { long x, y; } POINT;
typedef struct { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
typedef LRESULT (__stdcall *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra;
    HINSTANCE hInstance; HICON hIcon; HANDLE hCursor; HANDLE hbrBackground;
    const char *lpszMenuName; const char *lpszClassName;
} WNDCLASSA;
typedef struct {
    DWORD cbSize; HWND hWnd; UINT uID; UINT uFlags; UINT uCallbackMessage;
    HICON hIcon; char szTip[128]; DWORD dwState, dwStateMask;
    char szInfo[256]; UINT uTimeout; char szInfoTitle[64]; DWORD dwInfoFlags;
    unsigned char guidItem[16]; HANDLE hBalloonIcon;
} NOTIFYICONDATAA;
#define WM_DESTROY 2
#define WM_CLOSE 16
#define WM_COMMAND 0x0111
#define WM_CONTEXTMENU 0x007B
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONUP 0x0205
#define WM_APP 0x8000
#define WS_POPUP 0x80000000UL
#define WS_CHILD 0x40000000UL
#define WS_VISIBLE 0x10000000UL
#define WS_CAPTION 0x00C00000UL
#define WS_SYSMENU 0x00080000UL
#define WS_OVERLAPPED 0x00000000UL
#define WS_EX_TOPMOST 0x00000008UL
#define WS_EX_TOOLWINDOW 0x00000080UL
#define WS_EX_CLIENTEDGE 0x00000200UL
#define ES_AUTOHSCROLL 0x0080UL
#define BS_DEFPUSHBUTTON 0x0001UL
#define SW_SHOW 5
#define IDOK 1
#define IDCANCEL 2
#define IDYES 6
#define MB_OK 0
#define MB_YESNO 4
#define MB_ICONQUESTION 0x20
#define MB_ICONINFORMATION 0x40
#define MF_STRING 0
#define MF_GRAYED 1
#define MF_SEPARATOR 0x800
#define MF_POPUP 0x10
#define MF_CHECKED 0x8
#define TPM_RIGHTBUTTON 2
#define NIM_ADD 0
#define NIM_MODIFY 1
#define NIM_DELETE 2
#define NIF_MESSAGE 1
#define NIF_ICON 2
#define NIF_TIP 4
#define NIF_INFO 0x10
#define IDC_ARROW ((const char *)(long long)32512)
#define MAKEINTRESOURCEA(i) ((const char *)(long long)(i))
#define LOWORD(x) ((unsigned short)((x) & 0xffff))
__declspec(dllimport) unsigned short __stdcall RegisterClassA(const WNDCLASSA *);
__declspec(dllimport) HWND __stdcall CreateWindowExA(DWORD, const char *, const char *, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void *);
__declspec(dllimport) LRESULT __stdcall DefWindowProcA(HWND, UINT, WPARAM, LPARAM);
__declspec(dllimport) BOOL __stdcall GetMessageA(MSG *, HWND, UINT, UINT);
__declspec(dllimport) BOOL __stdcall TranslateMessage(const MSG *);
__declspec(dllimport) LRESULT __stdcall DispatchMessageA(const MSG *);
__declspec(dllimport) void __stdcall PostQuitMessage(int);
__declspec(dllimport) HICON __stdcall LoadIconA(HINSTANCE, const char *);
__declspec(dllimport) HANDLE __stdcall LoadCursorA(HINSTANCE, const char *);
__declspec(dllimport) HMENU __stdcall CreatePopupMenu(void);
__declspec(dllimport) BOOL __stdcall AppendMenuA(HMENU, UINT, unsigned long long, const char *);
__declspec(dllimport) BOOL __stdcall TrackPopupMenu(HMENU, UINT, int, int, int, HWND, const void *);
__declspec(dllimport) BOOL __stdcall DestroyMenu(HMENU);
__declspec(dllimport) BOOL __stdcall SetForegroundWindow(HWND);
__declspec(dllimport) BOOL __stdcall GetCursorPos(POINT *);
__declspec(dllimport) int __stdcall MessageBoxA(HWND, const char *, const char *, UINT);
__declspec(dllimport) BOOL __stdcall DestroyWindow(HWND);
__declspec(dllimport) int __stdcall GetWindowTextA(HWND, char *, int);
__declspec(dllimport) BOOL __stdcall ShowWindow(HWND, int);
__declspec(dllimport) BOOL __stdcall Shell_NotifyIconA(DWORD, NOTIFYICONDATAA *);
__declspec(dllimport) HANDLE __stdcall ShellExecuteA(HWND, const char *, const char *, const char *, const char *, int);
#define CSIDL_PERSONAL 0x0005
#define SHGFP_TYPE_CURRENT 0
__declspec(dllimport) long __stdcall SHGetFolderPathA(HWND, int, HANDLE, DWORD, char *);


typedef unsigned short WCHAR;
typedef struct {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra;
    HINSTANCE hInstance; HICON hIcon; HANDLE hCursor; HANDLE hbrBackground;
    const WCHAR *lpszMenuName; const WCHAR *lpszClassName;
} WNDCLASSW;
typedef struct {
    DWORD cbSize; HWND hWnd; UINT uID; UINT uFlags; UINT uCallbackMessage;
    HICON hIcon; WCHAR szTip[128]; DWORD dwState, dwStateMask;
    WCHAR szInfo[256]; UINT uTimeout; WCHAR szInfoTitle[64]; DWORD dwInfoFlags;
    unsigned char guidItem[16]; HANDLE hBalloonIcon;
} NOTIFYICONDATAW;
#define CP_UTF8 65001
__declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned, DWORD, const char *, int, WCHAR *, int);
__declspec(dllimport) int __stdcall WideCharToMultiByte(unsigned, DWORD, const WCHAR *, int, char *, int, const char *, int *);
__declspec(dllimport) unsigned short __stdcall RegisterClassW(const WNDCLASSW *);
__declspec(dllimport) HWND __stdcall CreateWindowExW(DWORD, const WCHAR *, const WCHAR *, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void *);
__declspec(dllimport) LRESULT __stdcall DefWindowProcW(HWND, UINT, WPARAM, LPARAM);
__declspec(dllimport) BOOL __stdcall GetMessageW(MSG *, HWND, UINT, UINT);
__declspec(dllimport) LRESULT __stdcall DispatchMessageW(const MSG *);
__declspec(dllimport) HICON __stdcall LoadIconW(HINSTANCE, const WCHAR *);
__declspec(dllimport) HANDLE __stdcall LoadCursorW(HINSTANCE, const WCHAR *);
__declspec(dllimport) unsigned short __stdcall GetUserDefaultUILanguage(void);
__declspec(dllimport) BOOL __stdcall AppendMenuW(HMENU, UINT, unsigned long long, const WCHAR *);
__declspec(dllimport) int __stdcall MessageBoxW(HWND, const WCHAR *, const WCHAR *, UINT);
__declspec(dllimport) int __stdcall GetWindowTextW(HWND, WCHAR *, int);
__declspec(dllimport) BOOL __stdcall Shell_NotifyIconW(DWORD, NOTIFYICONDATAW *);
__declspec(dllimport) HANDLE __stdcall ShellExecuteW(HWND, const WCHAR *, const WCHAR *, const WCHAR *, const WCHAR *, int);
#define MAKEINTRESOURCEW(i) ((const WCHAR *)(long long)(i))
#define IDC_ARROW_W ((const WCHAR *)(long long)32512)

typedef struct { HANDLE h; } FILE;
#define WINAPI __stdcall
#define CALLBACK __stdcall
typedef void *LPVOID;
#define SEEK_SET 0
#define SEEK_END 2

void *malloc(size_t);
void *realloc(void *, size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *strstr(const char *, const char *);
char *strncat(char *, const char *, size_t);
char *strtok_r(char *, const char *, char **);
double strtod(const char *, char **);
float strtof(const char *, char **);
double atof(const char *);
char *getenv(const char *);
long long mini_time(void);
#define time(x) mini_time()
#define sqrtf(x) __builtin_sqrtf(x)

FILE *fopen(const char *, const char *);
int fclose(FILE *);
size_t fread(void *, size_t, size_t, FILE *);
size_t fwrite(const void *, size_t, size_t, FILE *);
int fseek(FILE *, long, int);
long ftell(FILE *);
int fputs(const char *, FILE *);
int printf(const char *, ...);
int puts(const char *);
unsigned long long mini_tick_ms(void);
int mini_log_open(const char *path);
void mini_log_write(const char *buf, int n);
void mini_log_flush(void);
void mini_log_close(void);
int fflush(void *);
#define stdout ((void *)0)
int snprintf(char *, size_t, const char *, ...);
#endif
