/*
 * TypeLite TSF —— SEH 设施实现（T-030e A1/A2），见 tsf-seh.h 头注释。
 */
#include "tsf-seh.h"

#include <dbghelp.h> /* MiniDumpWriteDump 类型（动态解析，不链接） */
#include <shlobj.h>  /* SHGetKnownFolderPath / SHCreateDirectoryExW */
#include <tlhelp32.h> /* 模块枚举（崩点定位） */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace tlseh {

/* ---------- 目录与文件 ---------- */

/* %APPDATA%\TypeLite\<sub>\ 创建（幂等） */
static bool ensure_appdata_dir(const wchar_t *sub, wchar_t *out,
                               size_t out_cch) {
    PWSTR roam = NULL;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData,
                                    KF_FLAG_DEFAULT, NULL, &roam)))
        return false;
    _snwprintf_s(out, out_cch, _TRUNCATE, L"%s\\TypeLite\\%s", roam, sub);
    CoTaskMemFree(roam);
    /* 逐级创建（SHCreateDirectoryEx 幂等，已存在返回 ERROR_ALREADY_EXISTS
     * 也算成功） */
    DWORD attrs = GetFileAttributesW(out);
    if (attrs != INVALID_FILE_ATTRIBUTES &&
        (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return true;
    HRESULT hr = SHCreateDirectoryExW(NULL, out, NULL);
    return SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

/* ---------- 运行日志（A2） ---------- */

static int g_log_state = 0; /* 0=未探测 1=关 2=开 */
static FILE *g_log_file = NULL;
static CRITICAL_SECTION g_log_lock;
static bool g_log_lock_init = false;

static void log_lock_init(void) {
    if (!g_log_lock_init) {
        InitializeCriticalSection(&g_log_lock);
        g_log_lock_init = true;
    }
}

bool logging_enabled(void) {
    if (g_log_state == 0) {
        wchar_t v[8] = L"";
        if (GetEnvironmentVariableW(L"TL_LOG", v, 8) > 0 &&
            (v[0] == L'1' || v[0] == L'y' || v[0] == L'Y'))
            g_log_state = 2;
        else
            g_log_state = 1;
    }
    return g_log_state == 2;
}

static FILE *log_file_get(void) {
    if (g_log_file != NULL)
        return g_log_file;
    wchar_t dir[MAX_PATH];
    if (!ensure_appdata_dir(L"log", dir, MAX_PATH))
        return NULL;
    wchar_t path[MAX_PATH + 40];
    _snwprintf_s(path, _countof(path), _TRUNCATE, L"%s\\tsf-%lu.log", dir,
                 (unsigned long)GetCurrentProcessId());
    _wfopen_s(&g_log_file, path, L"a");
    return g_log_file;
}

void tlog(const char *fmt, ...) {
    if (!logging_enabled())
        return;
    log_lock_init();
    EnterCriticalSection(&g_log_lock);
    FILE *f = log_file_get();
    if (f != NULL) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(f, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond,
                st.wMilliseconds);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fprintf(f, "\n");
        fflush(f);
    }
    LeaveCriticalSection(&g_log_lock);
}

/* ---------- 崩溃现场（A1：文本 + minidump，保留最近 5 个） ---------- */

/* 已崩过的崩点集合（小容量哈希去重：防崩溃循环刷盘） */
static const int kMaxCrashSites = 16;
static void *g_crash_sites[kMaxCrashSites];
static int g_crash_site_count = 0;
static CRITICAL_SECTION g_crash_lock;
static bool g_crash_lock_init = false;

static bool crash_site_seen(const void *addr) {
    if (!g_crash_lock_init) {
        InitializeCriticalSection(&g_crash_lock);
        g_crash_lock_init = true;
    }
    bool seen = false;
    EnterCriticalSection(&g_crash_lock);
    for (int i = 0; i < g_crash_site_count; ++i) {
        if (g_crash_sites[i] == (void *)(uintptr_t)addr) {
            seen = true;
            break;
        }
    }
    if (!seen && g_crash_site_count < kMaxCrashSites) {
        g_crash_sites[g_crash_site_count++] = (void *)(uintptr_t)addr;
    }
    LeaveCriticalSection(&g_crash_lock);
    return seen;
}

static void write_crash_text(EXCEPTION_POINTERS *ep, const char *where) {
    wchar_t dir[MAX_PATH];
    if (!ensure_appdata_dir(L"crash", dir, MAX_PATH))
        return;
    wchar_t path[MAX_PATH + 40];
    _snwprintf_s(path, _countof(path), _TRUNCATE, L"%s\\tsf-crash.txt", dir);
    FILE *f = NULL;
    _wfopen_s(&f, path, L"a");
    if (f == NULL)
        return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f,
            "==== TypeLite TSF crash ====\n"
            "time: %04u-%02u-%02u %02u:%02u:%02u\n"
            "pid: %lu\n"
            "site: %s\n"
            "code: 0x%08lX\n"
            "addr: %p\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
            (unsigned long)GetCurrentProcessId(), where,
            (unsigned long)(ep != NULL && ep->ExceptionRecord != NULL
                                 ? ep->ExceptionRecord->ExceptionCode
                                 : 0),
            ep != NULL && ep->ExceptionRecord != NULL
                ? ep->ExceptionRecord->ExceptionAddress
                : NULL);

    /* 崩点所在模块（hinstance 范围线性扫，足够诊断） */
    if (ep != NULL && ep->ExceptionRecord != NULL) {
        HMODULE mods[256];
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me;
            memset(&me, 0, sizeof(me));
            me.dwSize = sizeof(me);
            (void)mods;
            if (Module32FirstW(snap, &me)) {
                do {
                    if ((BYTE *)ep->ExceptionRecord->ExceptionAddress >=
                            me.modBaseAddr &&
                        (BYTE *)ep->ExceptionRecord->ExceptionAddress <
                            me.modBaseAddr + me.modBaseSize) {
                        fprintf(f, "module: %ls (base %p)\n", me.szExePath,
                                (void *)me.modBaseAddr);
                        break;
                    }
                } while (Module32NextW(snap, &me));
            }
            CloseHandle(snap);
        }
    }
    fprintf(f, "\n");
    fclose(f);
}

/* minidump：文件名带时间戳；目录内保留最近 5 个（审查 M4），溢出删最旧 */
static void write_minidump(EXCEPTION_POINTERS *ep) {
    typedef BOOL(WINAPI * MiniDumpWriteDump_t)(
        HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
        const MINIDUMP_EXCEPTION_INFORMATION *, const MINIDUMP_USER_STREAM *,
        const MINIDUMP_CALLBACK_INFORMATION *);

    HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
    if (dbghelp == NULL)
        return; /* 系统组件缺失：静默降级（文本已落盘） */
    MiniDumpWriteDump_t dump = (MiniDumpWriteDump_t)GetProcAddress(
        dbghelp, "MiniDumpWriteDump");
    if (dump == NULL)
        return;

    wchar_t dir[MAX_PATH];
    if (!ensure_appdata_dir(L"crash", dir, MAX_PATH))
        return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t path[MAX_PATH + 60];
    _snwprintf_s(path, _countof(path), _TRUNCATE,
                 L"%s\\tsf-%04u%02u%02u-%02u%02u%02u-%lu.dmp", dir, st.wYear,
                 st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                 (unsigned long)GetCurrentProcessId());

    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;

    MINIDUMP_EXCEPTION_INFORMATION mei;
    memset(&mei, 0, sizeof(mei));
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;

    dump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal,
         &mei, NULL, NULL);
    CloseHandle(file);

    /* 保留最近 5 个：枚举目录，最旧的删除 */
    WIN32_FIND_DATAW fd;
    wchar_t pattern[MAX_PATH + 8];
    _snwprintf_s(pattern, _countof(pattern), _TRUNCATE, L"%s\\tsf-*.dmp",
                 dir);
    HANDLE find = FindFirstFileW(pattern, &fd);
    if (find == INVALID_HANDLE_VALUE)
        return;
    wchar_t names[16][MAX_PATH + 60];
    FILETIME times[16];
    int count = 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 &&
            count < 16) {
            wcscpy_s(names[count], _countof(names[0]), fd.cFileName);
            times[count] = fd.ftLastWriteTime;
            ++count;
        }
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    /* 简单选择排序按时间升序，超出 5 个删最旧 */
    for (int i = 0; i < count - 1; ++i) {
        int min = i;
        for (int j = i + 1; j < count; ++j) {
            if (CompareFileTime(&times[j], &times[min]) < 0)
                min = j;
        }
        if (min != i) {
            wchar_t tmpName[MAX_PATH + 60];
            FILETIME tmpTime;
            wcscpy_s(tmpName, _countof(tmpName), names[i]);
            tmpTime = times[i];
            wcscpy_s(names[i], _countof(names[0]), names[min]);
            times[i] = times[min];
            wcscpy_s(names[min], _countof(names[0]), tmpName);
            times[min] = tmpTime;
        }
    }
    for (int i = 0; count - i > 5; ++i) {
        wchar_t victim[MAX_PATH * 2];
        _snwprintf_s(victim, _countof(victim), _TRUNCATE, L"%s\\%s", dir,
                     names[i]);
        DeleteFileW(victim);
    }
}

int crash_filter(EXCEPTION_POINTERS *ep, const char *where) {
    const void *addr =
        (ep != NULL && ep->ExceptionRecord != NULL)
            ? ep->ExceptionRecord->ExceptionAddress
            : (const void *)where;
    if (!crash_site_seen(addr)) {
        write_crash_text(ep, where);
        write_minidump(ep);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

} /* namespace tlseh */
