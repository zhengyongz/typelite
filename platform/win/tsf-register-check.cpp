/*
 * tl-tsf-register-check —— TSF DLL 注册冒烟（T-030b，CI Windows 跑）
 * ============================================================================
 *
 * 验证 DllRegisterServer/DllUnregisterServer 的 HKCU 全链：
 *   1. LoadLibrary typelite-tsf.dll（真实验证 DllMain + 导出表）
 *   2. 调 DllRegisterServer → 断言 HKCU\Software\Classes\CLSID\{..}\
 *      InprocServer32 = DLL 真实路径、ThreadingModel = Apartment
 *   3. 调 DllUnregisterServer → 断言键已清理
 *
 * 注意：RegisterProfile/RegisterCategory 写入 CTF 的 HKCU 区
 * （HKCU\Software\Microsoft\CTF\...），CI 无交互会话的 runner 上
 * CTF 服务可能不完整——那部分失败可容忍（只断言 COM 类注册表，
 * profile 注册留真机验证 T-030d）。工具退出码只由断言驱动。
 *
 * CLSID 字符串与 guids.h 人工同步（guids.h 若改 GUID，本断言会失败
 * 提醒同步——双保险）。
 */
#include <windows.h>

#include <objbase.h>
#include <stdio.h>
#include <string.h>

/* 必须与 tsf/guids.h 的 CLSID_TypeLiteTSF 一致 */
static const wchar_t kClsidStr[] =
    L"{7AA11396-80A8-45FC-A93F-74CE727B879B}";

static int g_failures = 0;

static void check(bool ok, const char *what) {
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        g_failures++;
}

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

int main(void) {
    SetConsoleOutputCP(CP_UTF8);

    /* DLL 与本工具同目录（CI 构建输出） */
    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        fprintf(stderr, "cannot locate self\n");
        return 1;
    }
    wchar_t dll[MAX_PATH];
    wcscpy_s(dll, MAX_PATH, self);
    wchar_t *slash = wcsrchr(dll, L'\\');
    if (slash == NULL) {
        fprintf(stderr, "bad self path\n");
        return 1;
    }
    wcscpy_s(slash + 1, MAX_PATH - (size_t)(slash + 1 - dll),
             L"typelite-tsf.dll");

    /* 注册 COM 环境（DllRegisterServer 内部 CoCreateInstance 需要） */
    check(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)),
          "CoInitializeEx");

    HMODULE dll_mod = LoadLibraryW(dll);
    check(dll_mod != NULL, "LoadLibrary typelite-tsf.dll");
    if (dll_mod == NULL) {
        printf("last error: %lu\n", (unsigned long)GetLastError());
        return 1;
    }

    typedef HRESULT(STDAPICALLTYPE * reg_fn_t)(void);
    reg_fn_t reg = (reg_fn_t)GetProcAddress(dll_mod, "DllRegisterServer");
    reg_fn_t unreg =
        (reg_fn_t)GetProcAddress(dll_mod, "DllUnregisterServer");
    check(reg != NULL, "export DllRegisterServer");
    check(unreg != NULL, "export DllUnregisterServer");
    if (reg == NULL || unreg == NULL)
        return 1;

    wchar_t inproc_key[200];
    _snwprintf_s(inproc_key, 200, _TRUNCATE,
                 L"Software\\Classes\\CLSID\\%s\\InprocServer32", kClsidStr);
    wchar_t clsid_key[160];
    _snwprintf_s(clsid_key, 160, _TRUNCATE,
                 L"Software\\Classes\\CLSID\\%s", kClsidStr);

    /* --- 注册 --- */
    /* COM 类部分必须成功；TSF profile 部分在无会话 CI 容忍失败
     *（DllRegisterServer 聚合返回 SELFREG_E_CLASS 会覆盖 COM 成功），
     * 故不直接断言 HRESULT，而断言注册表结果。 */
    HRESULT hr = reg();
    printf("DllRegisterServer -> 0x%08lX\n", (unsigned long)hr);

    wchar_t got[MAX_PATH];
    check(read_reg_sz(inproc_key, NULL, got, MAX_PATH) &&
              _wcsicmp(got, dll) == 0,
          "HKCU InprocServer32 == dll path");
    check(read_reg_sz(inproc_key, L"ThreadingModel", got, MAX_PATH) &&
              wcscmp(got, L"Apartment") == 0,
          "ThreadingModel == Apartment");

    /* --- 注销 --- */
    hr = unreg();
    printf("DllUnregisterServer -> 0x%08lX\n", (unsigned long)hr);
    check(!key_exists(clsid_key), "CLSID key removed");

    FreeLibrary(dll_mod);
    CoUninitialize();

    printf("\n%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
