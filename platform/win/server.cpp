/*
 * typelite-server —— TypeLite 引擎宿主进程（阶段 3 T-030a，D-021 架构）
 * ============================================================================
 *
 * 职责：单实例常驻进程，持有一份 TLService（tl_open），通过命名管道
 * \\.\pipe\typelite-v1 服务 TSF DLL 的按键请求（协议见 proto.h）。
 *
 * 为什么进程外宿主（不在 TSF DLL 内直连引擎）：
 *   1. 词典 19.4 万行冷启解析 0.45s——进程内意味着每个宿主应用各一份
 *      （微信/浏览器/Office 同时开 = 首键延迟和内存都 ×N）；
 *   2. 用户词典 dict.json 必须单写者，多应用各自学习会互相覆盖丢数据；
 *   3. 引擎崩溃只重启 server，不拖垮宿主应用。
 *
 * 生命周期：开发/CI 期由 tsf-probe 按需拉起；日用期（T-030d）由
 * install.bat 写 HKCU Run 登录自启。TSF 侧断线时同样按需拉起（T-030b）。
 *
 * 数据目录解析（优先级：命令行 > 环境变量 > 默认）：
 *   --user-dir / TL_USER_DIR   默认 %APPDATA%\TypeLite\user（自动创建）
 *   --data-dir / TL_DATA_DIR   默认 exe 同目录 dict\（必须已存在）
 *
 * 线程模型：每个管道连接一个线程（PIPE_UNLIMITED_INSTANCES）；所有
 * 引擎调用过同一把全局锁（TLService 非线程安全）。SHUTDOWN 持锁
 * tl_close 后 ExitProcess——其余线程此刻必然阻塞在锁或管道 IO 上，
 * 进程终结即可，无需优雅汇合。
 *
 * 本文件为阶段 3 首个 Windows 原生模块：零第三方依赖，仅 Windows SDK。
 */

#include <windows.h>
#include <shellapi.h> /* CommandLineToArgvW（GUI 入口重组 argv） */
#include <shlobj.h> /* SHGetKnownFolderPath */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h> /* _wgetenv */
#include <string.h>

#include <mutex>
#include <string>
#include <thread>

#include "typelite/im.h"
#include "proto.h"

/* ================= 日志（T-030e A3：默认落文件） ================= */

static bool g_verbose = false;
static FILE *g_logf = NULL;
static CRITICAL_SECTION g_log_lock;
static bool g_log_lock_init = false;

static void log_lock_init(void) {
    if (!g_log_lock_init) {
        InitializeCriticalSection(&g_log_lock);
        g_log_lock_init = true;
    }
}

/* %APPDATA%\TypeLite\server.log：环形（>256KB 重写）。GUI 子系统下
 * stderr 无效，文件是唯一可靠出口（审查 M2/问题3）。 */
static FILE *log_file_get(void) {
    if (g_logf != NULL)
        return g_logf;
    PWSTR roam = NULL;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData,
                                    KF_FLAG_DEFAULT, NULL, &roam)))
        return NULL;
    wchar_t dir[MAX_PATH];
    _snwprintf_s(dir, MAX_PATH, _TRUNCATE, L"%s\\TypeLite", roam);
    wchar_t path[MAX_PATH + 32];
    _snwprintf_s(path, _countof(path), _TRUNCATE, L"%s\\server.log", dir);
    CoTaskMemFree(roam);
    CreateDirectoryW(dir, NULL); /* 幂等 */

    _wfopen_s(&g_logf, path, L"a");
    if (g_logf != NULL) {
        /* 环形：超 256KB 截断重写 */
        fseek(g_logf, 0, SEEK_END);
        if (ftell(g_logf) > 256 * 1024) {
            fclose(g_logf);
            _wfopen_s(&g_logf, path, L"w");
        }
    }
    return g_logf;
}

static void log_write(const char *fmt, va_list ap, bool force) {
    char buf[512];
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    SYSTEMTIME st;
    GetLocalTime(&st);
    log_lock_init();
    EnterCriticalSection(&g_log_lock);
    FILE *f = log_file_get();
    if (f != NULL) {
        fprintf(f, "[%02u-%02u %02u:%02u:%02u] ", st.wMonth, st.wDay,
                st.wHour, st.wMinute, st.wSecond);
        fprintf(f, "%s\n", buf);
        fflush(f);
    }
    LeaveCriticalSection(&g_log_lock);
    if (force || g_verbose) {
        fprintf(stderr, "%s\n", buf); /* 有控制台时可见（GUI 下无害） */
        fflush(stderr);
        OutputDebugStringA(buf);
        OutputDebugStringA("\n");
    }
}

/* 错误级：始终落盘 + 控制台/调试器可见 */
static void log_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_write(fmt, ap, true);
    va_end(ap);
}

/* 信息级：默认也落盘（server.log 是 A3 的主通道；现有调用点均为
 * 启动/关闭等关键事件，无高频路径） */
static void log_info(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_write(fmt, ap, true);
    va_end(ap);
}

/* ================= 路径工具 ================= */

static std::wstring exe_dir(void) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".\\";
    std::wstring s(path, n);
    size_t pos = s.find_last_of(L'\\');
    return (pos == std::wstring::npos) ? L".\\" : s.substr(0, pos + 1);
}

static std::wstring default_user_dir(void) {
    PWSTR roam = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData,
                                       KF_FLAG_DEFAULT, NULL, &roam))) {
        std::wstring s = std::wstring(roam) + L"\\TypeLite\\user";
        CoTaskMemFree(roam);
        return s;
    }
    return exe_dir() + L"user";
}

static std::wstring default_data_dir(void) {
    return exe_dir() + L"dict";
}

/* 递归确保目录存在（tl_open 要求 user_dir 已就位） */
static bool ensure_dir(const std::wstring &dir) {
    if (dir.empty()) return false;
    if (CreateDirectoryW(dir.c_str(), NULL)) return true;
    DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS) {
        DWORD attr = GetFileAttributesW(dir.c_str());
        return attr != INVALID_FILE_ATTRIBUTES &&
               (attr & FILE_ATTRIBUTE_DIRECTORY);
    }
    if (err == ERROR_PATH_NOT_FOUND) {
        /* 父目录不存在：逐级上溯创建（pos > 3 保护盘符根 "C:\"） */
        size_t pos = dir.find_last_of(L'\\');
        if (pos != std::wstring::npos && pos > 3) {
            if (!ensure_dir(dir.substr(0, pos))) return false;
            if (CreateDirectoryW(dir.c_str(), NULL)) return true;
            return GetLastError() == ERROR_ALREADY_EXISTS;
        }
    }
    return false;
}

/* 引擎 ABI 吃 UTF-8 路径 */
static std::string wide_to_utf8(const std::wstring &w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                                NULL, 0, NULL, NULL);
    if (n <= 0) return std::string();
    std::string s((size_t)n, '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                            &s[0], n, NULL, NULL) != n) {
        return std::string();
    }
    return s;
}

/* ================= 引擎与管道服务 ================= */

static TLService *g_svc = NULL;
static std::mutex g_engine_mu; /* 串行化所有引擎调用（TLService 非线程安全） */

static bool read_exact(HANDLE h, void *buf, DWORD size) {
    BYTE *p = (BYTE *)buf;
    DWORD off = 0;
    while (off < size) {
        DWORD got = 0;
        if (!ReadFile(h, p + off, size - off, &got, NULL) || got == 0)
            return false;
        off += got;
    }
    return true;
}

static bool write_exact(HANDLE h, const void *buf, DWORD size) {
    const BYTE *p = (const BYTE *)buf;
    DWORD off = 0;
    while (off < size) {
        DWORD put = 0;
        if (!WriteFile(h, p + off, size - off, &put, NULL) || put == 0)
            return false;
        off += put;
    }
    return true;
}

static void handle_client(HANDLE hPipe) {
    for (;;) {
        TLProtoRequest req;
        if (!read_exact(hPipe, &req, (DWORD)sizeof(req))) break;

        TLProtoResponse resp;
        memset(&resp, 0, sizeof(resp));
        resp.magic = TL_PROTO_RESP_MAGIC;
        resp.version = TL_PROTO_VERSION;
        resp.status = TL_ST_OK;
        resp.eaten = 0;

        bool bye = false;
        if (req.magic != TL_PROTO_REQ_MAGIC ||
            req.version != TL_PROTO_VERSION) {
            log_error("typelite-server: bad request magic/version");
            resp.status = TL_ST_ERR;
        } else if (req.cmd == TL_CMD_PING) {
            resp.status = TL_ST_OK;
        } else if (req.cmd == TL_CMD_KEY) {
            std::lock_guard<std::mutex> lk(g_engine_mu);
            if (g_svc == NULL) {
                resp.status = TL_ST_ERR;
            } else {
                /* out 由引擎全量覆写（ABI 覆写契约），eaten 回传头字段 */
                resp.eaten = tl_key(g_svc, req.key, req.mods,
                                    &resp.result) ? 1u : 0u;
                resp.status = TL_ST_OK;
            }
        } else if (req.cmd == TL_CMD_RELOAD) {
            std::lock_guard<std::mutex> lk(g_engine_mu);
            resp.status =
                (g_svc != NULL && tl_reload(g_svc)) ? TL_ST_OK : TL_ST_ERR;
        } else if (req.cmd == TL_CMD_SHUTDOWN) {
            resp.status = TL_ST_BYE;
            bye = true;
        } else {
            resp.status = TL_ST_ERR;
        }

        if (!write_exact(hPipe, &resp, (DWORD)sizeof(resp))) break;

        if (bye) {
            FlushFileBuffers(hPipe);
            DisconnectNamedPipe(hPipe);
            CloseHandle(hPipe);
            log_info("typelite-server: shutdown requested, closing engine");
            {
                std::lock_guard<std::mutex> lk(g_engine_mu);
                if (g_svc != NULL) {
                    tl_close(g_svc); /* 持久化用户词典 */
                    g_svc = NULL;
                }
            }
            ExitProcess(0); /* 其余线程必在锁或管道 IO 上，直接终结 */
        }
    }

    FlushFileBuffers(hPipe);
    DisconnectNamedPipe(hPipe);
    CloseHandle(hPipe);
}

/* ================= 入口 ================= */

static int server_main(int argc, wchar_t **argv) {
    std::wstring user_dir, data_dir;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--user-dir") == 0 && i + 1 < argc) {
            user_dir = argv[++i];
        } else if (wcscmp(argv[i], L"--data-dir") == 0 && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (wcscmp(argv[i], L"--verbose") == 0) {
            g_verbose = true;
        } else if (wcscmp(argv[i], L"--version") == 0) {
            log_info("typelite-server 0.0.1 (IPC proto v%u)",
                     TL_PROTO_VERSION);
            return 0;
        } else if (wcscmp(argv[i], L"--help") == 0) {
            log_info("usage: typelite-server [--user-dir DIR] "
                     "[--data-dir DIR] [--verbose]");
            return 0;
        } else {
            log_error("typelite-server: unknown option (try --help)");
            return 2;
        }
    }

    /* 目录优先级：命令行 > 环境变量（ctest/CI 注入口）> 默认 */
    if (user_dir.empty()) {
        const wchar_t *env = _wgetenv(L"TL_USER_DIR");
        if (env != NULL && *env != L'\0') user_dir = env;
    }
    if (user_dir.empty()) user_dir = default_user_dir();
    if (data_dir.empty()) {
        const wchar_t *env = _wgetenv(L"TL_DATA_DIR");
        if (env != NULL && *env != L'\0') data_dir = env;
    }
    if (data_dir.empty()) data_dir = default_data_dir();

    if (!ensure_dir(user_dir)) {
        log_error("typelite-server: cannot create user dir (0x%lX)",
                  (unsigned long)GetLastError());
        return 1;
    }

    /* 单实例：同会话第二个实例直接退出（probe 拉起/Run 自启并发场景） */
    HANDLE mutex =
        CreateMutexW(NULL, TRUE, L"Local\\TypeLite.Server.v1");
    if (mutex == NULL) {
        log_error("typelite-server: CreateMutexW failed");
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        log_info("typelite-server: already running, exiting");
        return 0;
    }

    std::string user8 = wide_to_utf8(user_dir);
    std::string data8 = wide_to_utf8(data_dir);
    g_svc = tl_open(user8.c_str(), data8.c_str());
    if (g_svc == NULL) {
        log_error("typelite-server: tl_open failed\n"
                  "  user_dir: %ls\n  data_dir: %ls",
                  user_dir.c_str(), data_dir.c_str());
        return 1;
    }
    log_info("typelite-server: engine ready, pipe " TL_PIPE_NAME_A);

    /* 管道循环：每连接一线程；连接线程 detach（进程终结时统一回收） */
    for (;;) {
        HANDLE hPipe = CreateNamedPipeW(
            TL_PIPE_NAME_W,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            (DWORD)sizeof(TLProtoResponse), /* nOutBufferSize */
            (DWORD)sizeof(TLProtoRequest),  /* nInBufferSize  */
            0, NULL);
        if (hPipe == INVALID_HANDLE_VALUE) {
            log_error("typelite-server: CreateNamedPipeW failed: %lu",
                      (unsigned long)GetLastError());
            break;
        }

        BOOL connected = ConnectNamedPipe(hPipe, NULL);
        if (!connected && GetLastError() != ERROR_PIPE_CONNECTED) {
            /* ERROR_PIPE_CONNECTED：客户端在 create 与 connect 之间已连上，
             * 属正常路径 */
            CloseHandle(hPipe);
            log_error("typelite-server: ConnectNamedPipe failed: %lu",
                      (unsigned long)GetLastError());
            break;
        }

        std::thread(handle_client, hPipe).detach();
    }

    {
        std::lock_guard<std::mutex> lk(g_engine_mu);
        if (g_svc != NULL) {
            tl_close(g_svc);
            g_svc = NULL;
        }
    }
    return 0;
}

/* ---------- 双入口（T-030e B：GUI 子系统消黑框） ----------
 * TL_GUI_SUBSYSTEM（CMake 于正式构建定义）→ wWinMain：WIN32 子系统
 * 无控制台窗口，stdout/stderr 无效（日志走 server.log，A3）；
 * 未定义时保留 wmain（Debug/交叉验证/ctest 路径不变）。 */
#ifdef TL_GUI_SUBSYSTEM
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int rc = server_main(argc, argv);
    if (argv != NULL)
        LocalFree(argv);
    return rc;
}
#else
int wmain(int argc, wchar_t **argv) { return server_main(argc, argv); }
#endif
