/*
 * TypeLite TSF —— 注册/注销（T-030b，D-021：HKCU 用户级免管理员）
 * ============================================================================
 *
 * 三件事：
 *   1. COM 类：HKCU\Software\Classes\CLSID\{clsid}\InprocServer32
 *      = DLL 自身路径（注册时 DLL 已被加载，GetModuleFileName 取真名）
 *      ThreadingModel = Apartment。HKCU\Software\Classes 并入 HKCR 用户
 *      视图，COM 激活可解析——免管理员的官方路径。
 *   2. TSF 类别（ITfCategoryMgr::RegisterCategory，写 HKCU）：
 *      TIP + 键盘类 + 安全桌面支持 + COMLESS。
 *   3. TSF 配置文件（ITfInputProcessorProfileMgr::RegisterProfile）：
 *      zh-CN，显示名 "TypeLite"，无图标（MVP；icon 后补 T-030d）。
 *
 * 不声明：UIELEMENTENABLED（D-021 普通自绘窗口路线）、
 * IMMERSIVESUPPORT（UWP，T-035 观察）、INPUTMODECOMPARTMENT。
 */
#include "tsf-main.h"

#include <msctf.h>
#include <objbase.h>
#include <strsafe.h>

/* llvm-mingw 头缺此宏（真 SDK 在 olectl.h）；值 = TYPE_E_CLASSNOTREG
 * 公开稳定常量 */
#ifndef SELFREG_E_CLASS
#define SELFREG_E_CLASS ((HRESULT)0x80028017L)
#endif

#include "guids.h"

/* ---------- COM 类注册（HKCU） ---------- */

static BOOL set_reg_sz(HKEY root, const wchar_t *subkey, const wchar_t *value,
                       const wchar_t *data) {
    HKEY key = NULL;
    if (RegCreateKeyExW(root, subkey, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return FALSE;
    LSTATUS ok = RegSetValueExW(key, value, 0, REG_SZ, (const BYTE *)data,
                                (DWORD)((wcslen(data) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return ok == ERROR_SUCCESS;
}

static BOOL delete_reg_tree(HKEY root, const wchar_t *subkey) {
    return RegDeleteTreeW(root, subkey) == ERROR_SUCCESS ||
           GetLastError() == ERROR_FILE_NOT_FOUND;
}

static BOOL register_com_class(void) {
    wchar_t dll_path[MAX_PATH];
    HMODULE hmod = NULL;
    /* 本函数只会在 DLL 被加载后调用（regsvr32 / 自装工具） */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&register_com_class, &hmod))
        return FALSE;
    DWORD n = GetModuleFileNameW(hmod, dll_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return FALSE;

    wchar_t clsid_str[64];
    StringFromGUID2(CLSID_TypeLiteTSF, clsid_str, 64);

    wchar_t key_path[160];
    if (FAILED(StringCchPrintfW(key_path, 160,
                                L"Software\\Classes\\CLSID\\%s", clsid_str)))
        return FALSE;
    if (!set_reg_sz(HKEY_CURRENT_USER, key_path, NULL, TL_TSF_NAME_W))
        return FALSE;

    wchar_t inproc[200];
    if (FAILED(StringCchPrintfW(inproc, 200, L"%s\\InprocServer32",
                                key_path)))
        return FALSE;
    if (!set_reg_sz(HKEY_CURRENT_USER, inproc, NULL, dll_path))
        return FALSE;
    if (!set_reg_sz(HKEY_CURRENT_USER, inproc, L"ThreadingModel",
                    L"Apartment"))
        return FALSE;
    return TRUE;
}

static void unregister_com_class(void) {
    wchar_t clsid_str[64];
    StringFromGUID2(CLSID_TypeLiteTSF, clsid_str, 64);
    wchar_t key_path[160];
    if (SUCCEEDED(StringCchPrintfW(key_path, 160,
                                   L"Software\\Classes\\CLSID\\%s",
                                   clsid_str)))
        delete_reg_tree(HKEY_CURRENT_USER, key_path);
}

/* ---------- TSF 类别注册（经 CategoryMgr，写 HKCU） ---------- */

static const GUID *const kCategories[] = {
/* llvm-mingw 头缺部分 TFCAT 声明（真 SDK/uuid.lib 均有）：mingw
 * 交叉验证时只保留已声明的类别；全量注册由 CI 的 MSVC 验证 */
#ifndef __MINGW32__
    &GUID_TFCAT_CATEGORY_OF_TIP, /* TIP 基本类别（必须） */
    &GUID_TFCAT_TIPCAP_SECUREMODE, /* UAC 安全桌面可用 */
    &GUID_TFCAT_TIPCAP_COMLESS,    /* 无 COM 依赖宿主兼容 */
#endif
    &GUID_TFCAT_TIP_KEYBOARD, /* 键盘类输入处理（必须，mingw 亦有） */
};

static HRESULT register_categories(void) {
    ITfCategoryMgr *cat = NULL;
    HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, NULL,
                                  CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                  (void **)&cat);
    if (FAILED(hr))
        return hr;
    for (const GUID *g : kCategories) {
        hr = cat->RegisterCategory(CLSID_TypeLiteTSF, *g, CLSID_TypeLiteTSF);
        if (FAILED(hr))
            break;
    }
    cat->Release();
    return hr;
}

static void unregister_categories(void) {
    ITfCategoryMgr *cat = NULL;
    if (FAILED(CoCreateInstance(CLSID_TF_CategoryMgr, NULL,
                                CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                (void **)&cat)))
        return;
    for (const GUID *g : kCategories)
        cat->UnregisterCategory(CLSID_TypeLiteTSF, *g, CLSID_TypeLiteTSF);
    cat->Release();
}

/* ---------- TSF 配置文件注册（zh-CN，写 HKCU） ---------- */

static HRESULT register_profile(void) {
    ITfInputProcessorProfileMgr *mgr = NULL;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL,
                                  CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfileMgr,
                                  (void **)&mgr);
    if (FAILED(hr))
        return hr;
    hr = mgr->RegisterProfile(CLSID_TypeLiteTSF, TL_TSF_LANGID,
                              GUID_TypeLiteProfile, TL_TSF_NAME_W,
                              (ULONG)wcslen(TL_TSF_NAME_W) *
                                  sizeof(wchar_t),
                              NULL /* icon file：MVP 无图标 */, 0,
                              0 /* icon index */, NULL, 0, TRUE /* enable */,
                              0);
    mgr->Release();
    return hr;
}

static void unregister_profile(void) {
    ITfInputProcessorProfileMgr *mgr = NULL;
    if (FAILED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL,
                                CLSCTX_INPROC_SERVER,
                                IID_ITfInputProcessorProfileMgr,
                                (void **)&mgr)))
        return;
    mgr->UnregisterProfile(CLSID_TypeLiteTSF, TL_TSF_LANGID,
                           GUID_TypeLiteProfile, 0);
    mgr->Release();
}

/* ---------- 导出入口（DllRegisterServer / DllUnregisterServer） ---------- */

/* COM 防御初始化：regsvr32 / DllUnregisterServer 调用方上下文不保证
 * COM apartment 就绪，而本流程的 CategoryMgr/ProfileMgr 走
 * CoCreateInstance——未初始化时全部失败且 /s 静默吞错（真机
 * 2026-12-16 实证：安装后 Win+空格无 TypeLite）。CoInitializeEx
 * 幂等：已初始化的同 apartment 返回 S_FALSE，不破坏调用方。 */
static HRESULT com_ensure_init(BOOL *should_uninit) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    *should_uninit = SUCCEEDED(hr);
    return (hr == RPC_E_CHANGED_MODE) ? hr : S_OK; /* 不同模式已初始化：继续用 */
}

HRESULT tl_tsf_register_server(void) {
    BOOL uninit = FALSE;
    com_ensure_init(&uninit);

    /* COM 类直写注册表（HKCU\Software\Classes 是官方支持的 per-user
     * COM 位置，免管理员即可写） */
    if (!register_com_class()) {
        if (uninit) CoUninitialize();
        return SELFREG_E_CLASS;
    }

    /* 2026-12-16 真机二次实证：CategoryMgr/ProfileMgr 的注册落点是
     * HKLM\SOFTWARE\Microsoft\CTF\TIP（系统级），普通用户上下文返回
     * E_ACCESSDENIED——故安装须提权（install.bat 自提权，一次性 UAC）。
     * 两项独立尝试（写不同注册表键，失败互不掩盖），真实 HRESULT
     * 透出到 DllRegisterServer 返回值——--install 输出即排障依据。 */
    HRESULT hr_cat = register_categories();
    HRESULT hr_prof = register_profile();
    if (uninit)
        CoUninitialize();
    return FAILED(hr_cat) ? hr_cat : hr_prof;
}

HRESULT tl_tsf_unregister_server(void) {
    BOOL uninit = FALSE;
    com_ensure_init(&uninit);
    unregister_profile();
    unregister_categories();
    unregister_com_class();
    if (uninit)
        CoUninitialize();
    return S_OK; /* 注销尽力而为：残留键由下次注册覆盖 */
}
