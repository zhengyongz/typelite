/*
 * tl-tsf-register-check —— TSF 注册工具（T-030b 起源，T-030d 扩为四模式）
 * ============================================================================
 *
 * 模式：
 *   （无参）     CI 冒烟：注册 → HKCU 断言 → 注销 → 清理断言（无会话
 *               runner 上 profile 部分失败可容忍，故只断言 COM 类）
 *   --install   安装注册（真机用）：注册 → 全量断言（含 CTF profile 键）
 *               → 状态报告；退出码非零 = 装不上，输出即排障依据
 *   --uninstall 卸载注册：DllUnregisterServer → 清理报告
 *   --status    只读诊断：COM 类键 / CTF TIP 键 / Run 自启键 / server
 *               进程——真机排障第一步，不动任何东西
 *
 * 背景（2026-12-16 真机实证）：regsvr32 /s 静默吞错 + 其调用上下文
 * COM apartment 不保证就绪，注册失败完全不可见——故安装链改走本工具
 * --install（HRESULT 与注册表全打印）。
 *
 * CLSID 字符串与 tsf/guids.h 人工同步（guids.h 改 GUID 会在断言时提醒）。
 */
#include <windows.h>

#include <objbase.h>
#include <stdio.h>
#include <string.h>
#include <tlhelp32.h>

/* 必须与 tsf/guids.h 的 CLSID_TypeLiteTSF 一致 */
static const wchar_t kClsidStr[] =
    L"{7AA11396-80A8-45FC-A93F-74CE727B879B}";
static const wchar_t kProfileName[] = L"TypeLite";

static int g_failures = 0;

static void check(bool ok, const char *what) {
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        g_failures++;
}

static void info(const char *what) { printf("[INFO] %s\n", what); }

/* 读 REG_SZ 值；成功且 out 有值返回 true */
static bool read_reg_sz(const wchar_t *subkey, const wchar_t *value,
                        wchar_t *out, DWORD out_cch) {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD bytes = out_cch * sizeof(wchar_t);
    BOOL ok = RegQueryValueExW(key, value, NULL, &type, (BYTE *)out,
                               &bytes) == ERROR_SUCCESS &&
              type == REG_SZ;
    RegCloseKey(key);
    return !!ok;
}

static bool key_exists(const wchar_t *subkey) {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

/* server 进程是否在跑 */
static bool server_running(void) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W pe;
    memset(&pe, 0, sizeof(pe));
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"typelite-server.exe") == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

/* ---- 注册硬指标断言（--install / --status 共用） ----
 *
 * --install 只断言这些：Run 自启键与引擎进程由安装脚本在注册
 * 完成后才写入/启动，注册时它们尚未存在，混在一起断言会让
 * --install 必然误报失败。全貌（运行时）用 --status 看。 */

static void report_registration(void) {
    wchar_t clsid_key[160], inproc_key[200], tip_key[160];
    _snwprintf_s(clsid_key, 160, _TRUNCATE, L"Software\\Classes\\CLSID\\%s",
                 kClsidStr);
    _snwprintf_s(inproc_key, 200, _TRUNCATE,
                 L"Software\\Classes\\CLSID\\%s\\InprocServer32", kClsidStr);
    _snwprintf_s(tip_key, 160, _TRUNCATE, L"Software\\Microsoft\\CTF\\TIP\\%s",
                 kClsidStr);

    check(key_exists(clsid_key), "HKCU COM class key exists");
    wchar_t got[MAX_PATH];
    if (read_reg_sz(inproc_key, NULL, got, MAX_PATH))
        printf("[INFO] InprocServer32 = %ls\n", got);
    else
        check(false, "InprocServer32 readable");
    if (read_reg_sz(inproc_key, L"ThreadingModel", got, MAX_PATH))
        printf("[INFO] ThreadingModel = %ls\n", got);

    /* CTF TIP profile 键——输入法列表出现的关键（真机必须有） */
    check(key_exists(tip_key), "HKCU CTF TIP profile key exists");
}

/* ---- 完整状态（--status：注册硬指标 + 运行时） ---- */

static void report_status(void) {
    report_registration();

    wchar_t run_val[MAX_PATH];
    if (read_reg_sz(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                    L"TypeLite", run_val, MAX_PATH))
        printf("[INFO] autostart Run entry = %ls\n", run_val);
    else
        info("autostart Run entry: missing");

    check(server_running(), "typelite-server.exe process running");
}

/* ---- DLL 装载工具 ---- */

typedef HRESULT(STDAPICALLTYPE *reg_fn_t)(void);

static bool load_dll(wchar_t *dll_out, HMODULE *mod_out, reg_fn_t *reg_out,
                      reg_fn_t *unreg_out) {
    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        fprintf(stderr, "cannot locate self\n");
        return false;
    }
    wcscpy_s(dll_out, MAX_PATH, self);
    wchar_t *slash = wcsrchr(dll_out, L'\\');
    if (slash == NULL) {
        fprintf(stderr, "bad self path\n");
        return false;
    }
    wcscpy_s(slash + 1, MAX_PATH - (size_t)(slash + 1 - dll_out),
             L"typelite-tsf.dll");

    HMODULE m = LoadLibraryW(dll_out);
    if (m == NULL) {
        printf("[FAIL] LoadLibrary typelite-tsf.dll (last error %lu)\n",
               (unsigned long)GetLastError());
        return false;
    }
    *mod_out = m;
    *reg_out = (reg_fn_t)GetProcAddress(m, "DllRegisterServer");
    *unreg_out = (reg_fn_t)GetProcAddress(m, "DllUnregisterServer");
    if (*reg_out == NULL || *unreg_out == NULL) {
        printf("[FAIL] COM exports missing\n");
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    SetConsoleOutputCP(CP_UTF8);

    enum Mode { M_TEST, M_INSTALL, M_UNINSTALL, M_STATUS } mode = M_TEST;
    if (argc >= 2) {
        if (strcmp(argv[1], "--install") == 0)
            mode = M_INSTALL;
        else if (strcmp(argv[1], "--uninstall") == 0)
            mode = M_UNINSTALL;
        else if (strcmp(argv[1], "--status") == 0)
            mode = M_STATUS;
        else {
            fprintf(stderr,
                    "usage: tl-tsf-register-check [--install | --uninstall | --status]\n");
            return 2;
        }
    }

    if (mode == M_STATUS) {
        info("== TypeLite registration status (read-only) ==");
        report_status();
        printf("\n%d failure(s)\n", g_failures);
        return 0; /* status 永不失败退出：它就是给人看的 */
    }

    if (!SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) {
        fprintf(stderr, "CoInitializeEx failed\n");
        return 1;
    }

    wchar_t dll[MAX_PATH];
    HMODULE dll_mod = NULL;
    reg_fn_t reg = NULL, unreg = NULL;
    if (!load_dll(dll, &dll_mod, &reg, &unreg)) {
        CoUninitialize();
        return 1;
    }

    int rc = 0;
    if (mode == M_TEST) {
        /* CI 冒烟：注册 → COM 类断言（profile 在无会话 runner 可容忍）
         * → 注销 → 清理断言 */
        HRESULT hr = reg();
        printf("DllRegisterServer -> 0x%08lX\n", (unsigned long)hr);

        wchar_t inproc_key[200], clsid_key[160], got[MAX_PATH];
        _snwprintf_s(inproc_key, 200, _TRUNCATE,
                     L"Software\\Classes\\CLSID\\%s\\InprocServer32",
                     kClsidStr);
        _snwprintf_s(clsid_key, 160, _TRUNCATE,
                     L"Software\\Classes\\CLSID\\%s", kClsidStr);
        check(read_reg_sz(inproc_key, NULL, got, MAX_PATH) &&
                  _wcsicmp(got, dll) == 0,
              "HKCU InprocServer32 == dll path");
        check(read_reg_sz(inproc_key, L"ThreadingModel", got, MAX_PATH) &&
                  wcscmp(got, L"Apartment") == 0,
              "ThreadingModel == Apartment");

        hr = unreg();
        printf("DllUnregisterServer -> 0x%08lX\n", (unsigned long)hr);
        check(!key_exists(clsid_key), "CLSID key removed");

        rc = g_failures == 0 ? 0 : 1;
    } else if (mode == M_INSTALL) {
        info("== TypeLite install registration ==");
        HRESULT hr = reg();
        printf("[INFO] DllRegisterServer -> 0x%08lX\n", (unsigned long)hr);
        if (FAILED(hr)) {
            printf("[FAIL] registration failed\n");
            rc = 1;
        }
        report_registration();
        printf("\n%d failure(s)\n", g_failures);
        rc = (rc != 0 || g_failures != 0) ? 1 : 0;
    } else { /* M_UNINSTALL */
        info("== TypeLite uninstall registration ==");
        HRESULT hr = unreg();
        printf("[INFO] DllUnregisterServer -> 0x%08lX\n", (unsigned long)hr);
        if (FAILED(hr)) {
            printf("[FAIL] unregistration failed\n");
            rc = 1;
        }
        wchar_t clsid_key[160];
        _snwprintf_s(clsid_key, 160, _TRUNCATE,
                     L"Software\\Classes\\CLSID\\%s", kClsidStr);
        check(!key_exists(clsid_key), "CLSID key removed");
        printf("\n%d failure(s)\n", g_failures);
        rc = (rc != 0 || g_failures != 0) ? 1 : 0;
    }

    FreeLibrary(dll_mod);
    CoUninitialize();
    return rc;
}
