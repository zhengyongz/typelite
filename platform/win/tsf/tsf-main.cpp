/*
 * TypeLite TSF —— 文本服务主类实现 + COM 服务器基础设施（T-030b）
 * ============================================================================
 * 生命周期：TSF 激活本服务时经类工厂创建 TypeliteTSF（每线程管理器一份），
 * Activate 里 Advise 各 sink；Deactivate 里 Unadvise 并释放。
 * 按键：OnTestKeyDown 即执行（翻译 → IPC → 渲染），OnKeyDown 用
 * pending 标志去重（Weasel 模式：兼容 QQ2012 只发 OnKeyDown、
 * Word 2010 多次 OnTestKeyDown 的应用怪癖）。
 */
#include "tsf-main.h"

#include <objbase.h>

#include <string>

#include "typelite/im.h"
#include "guids.h"
#include "keys.h"

/* llvm-mingw 头缺此宏（真 SDK 有）；fallback 值零风险
 *（TfClientId 即 DWORD，NULL=0） */
#ifndef TF_CLIENTID_NULL
#define TF_CLIENTID_NULL ((TfClientId)0)
#endif

/* ================= 模块全局（COM 服务器） ================= */

static HMODULE g_module = NULL;
static LONG g_object_count = 0;
static LONG g_lock_count = 0;

HMODULE tl_tsf_module_handle(void) { return g_module; }
void tl_tsf_object_count_add(LONG delta) { InterlockedExchangeAdd(&g_object_count, delta); }

/* ================= 工具 ================= */

/* UTF-8（引擎 ABI 契约）→ UTF-16（TSF 契约） */
static std::wstring utf8_to_wide(const char *s) {
    if (s == NULL || s[0] == '\0')
        return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring w((size_t)n - 1, L'\0'); /* n 含 NUL */
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    return w;
}

/* 编码区显示串：模式指示 + 引擎 preedit（对齐 Linux 端形态） */
static std::wstring make_preedit(const TLResult &r) {
    const wchar_t *tag;
    switch (r.mode) {
    case TL_MODE_WUBI:
        tag = L"[\x4E94\x7B14] "; /* [五笔] */
        break;
    case TL_MODE_PINYIN:
        tag = L"[\x62FC\x97F3] "; /* [拼音] */
        break;
    case TL_MODE_LOOKUP:
        tag = L"[\x53CD\x67E5] "; /* [反查] */
        break;
    default:
        tag = L"";
        break;
    }
    std::wstring w = tag;
    w += utf8_to_wide(r.preedit);
    return w;
}

/* ================= TypeliteTSF ================= */

TypeliteTSF::TypeliteTSF()
    : ref_count_(1), thread_mgr_(NULL), client_id_(TF_CLIENTID_NULL),
      tm_sink_cookie_(TF_INVALID_COOKIE),
      key_sink_cookie_(TF_INVALID_COOKIE), composition_(NULL),
      test_key_pending_(FALSE), last_eaten_(FALSE) {
    memset(&last_resp_, 0, sizeof(last_resp_));
    candwin_.setKeySink(mouseKeyTrampoline, this);
    tl_tsf_object_count_add(1);
}

TypeliteTSF::~TypeliteTSF() {
    candwin_.hide();
    if (last_ctx_ != NULL) {
        last_ctx_->Release();
        last_ctx_ = NULL;
    }
    if (composition_ != NULL) {
        composition_->Release();
        composition_ = NULL;
    }
    if (thread_mgr_ != NULL) {
        thread_mgr_->Release();
        thread_mgr_ = NULL;
    }
    tl_tsf_object_count_add(-1);
}

/* ---------- IUnknown ---------- */

STDMETHODIMP TypeliteTSF::QueryInterface(REFIID riid, void **ppv) {
    if (ppv == NULL)
        return E_INVALIDARG;
    *ppv = NULL;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor))
        *ppv = (ITfTextInputProcessor *)this;
    else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
        *ppv = (ITfThreadMgrEventSink *)this;
    else if (IsEqualIID(riid, IID_ITfKeyEventSink))
        *ppv = (ITfKeyEventSink *)this;
    else if (IsEqualIID(riid, IID_ITfCompositionSink))
        *ppv = (ITfCompositionSink *)this;
    else
        return E_NOINTERFACE;

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) TypeliteTSF::AddRef() { return ++ref_count_; }

STDMETHODIMP_(ULONG) TypeliteTSF::Release() {
    LONG r = --ref_count_;
    if (r == 0)
        delete this;
    return r;
}

/* ---------- ITfTextInputProcessor ---------- */

STDMETHODIMP TypeliteTSF::Activate(ITfThreadMgr *ptm, TfClientId tid) {
    if (ptm == NULL)
        return E_INVALIDARG;

    thread_mgr_ = ptm;
    thread_mgr_->AddRef();
    client_id_ = tid;

    if (!initThreadMgrEventSink() || !initKeyEventSink()) {
        Deactivate();
        return E_FAIL;
    }
    /* server 连接不预热：首键按需拉起（正式部署走登录自启，
     * 按需拉起仅兜底；拉起等待 ≤1.5s 只发生在首次） */
    return S_OK;
}

STDMETHODIMP TypeliteTSF::Deactivate() {
    candwin_.hide();
    if (last_ctx_ != NULL) {
        last_ctx_->Release();
        last_ctx_ = NULL;
    }
    if (composition_ != NULL && thread_mgr_ != NULL) {
        /* 尽力清组合串（取当前焦点 context） */
        ITfDocumentMgr *doc = NULL;
        if (SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc != NULL) {
            ITfContext *ctx = NULL;
            if (SUCCEEDED(doc->GetTop(&ctx)) && ctx != NULL) {
                endComposition(ctx, TRUE);
                ctx->Release();
            }
            doc->Release();
        }
    }
    finalizeComposition();

    uninitKeyEventSink();
    uninitThreadMgrEventSink();

    if (thread_mgr_ != NULL) {
        thread_mgr_->Release();
        thread_mgr_ = NULL;
    }
    client_id_ = TF_CLIENTID_NULL;
    return S_OK;
}

/* ---------- ITfThreadMgrEventSink（文档焦点） ---------- */

STDMETHODIMP TypeliteTSF::OnInitDocumentMgr(ITfDocumentMgr *) { return S_OK; }
STDMETHODIMP TypeliteTSF::OnUninitDocumentMgr(ITfDocumentMgr *) {
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnSetFocus(ITfDocumentMgr *focus,
                                     ITfDocumentMgr *prev) {
    /* 焦点文档切换：切走清码（对齐 Linux focus_out 语义，防跨窗口串扰
     * —— T-020b 已知取舍：多上下文独立状态留待 ABI v3） */
    if ((composition_ != NULL || candwin_.visible()) && focus != prev) {
        candwin_.hide();
        ITfContext *ctx = NULL;
        if (focus != NULL && SUCCEEDED(focus->GetTop(&ctx)) && ctx != NULL) {
            abortComposition(ctx);
            ctx->Release();
        } else {
            resetEngine(NULL);
            finalizeComposition();
        }
    }
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnPushContext(ITfContext *) { return S_OK; }
STDMETHODIMP TypeliteTSF::OnPopContext(ITfContext *) { return S_OK; }

/* ---------- ITfKeyEventSink ---------- */

STDMETHODIMP TypeliteTSF::OnSetFocus(BOOL fForeground) {
    /* 进程前后台切换：失焦隐藏候选窗 + 清码 */
    if (!fForeground) {
        candwin_.hide();
        if (composition_ != NULL) {
            ITfDocumentMgr *doc = NULL;
            if (thread_mgr_ != NULL &&
                SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc != NULL) {
                ITfContext *ctx = NULL;
                if (SUCCEEDED(doc->GetTop(&ctx)) && ctx != NULL) {
                    abortComposition(ctx);
                    ctx->Release();
                }
                doc->Release();
            }
        }
    }
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnTestKeyDown(ITfContext *ctx, WPARAM wParam,
                                        LPARAM, BOOL *pfEaten) {
    test_key_pending_ = FALSE;
    processKey(ctx, wParam, pfEaten);
    if (*pfEaten)
        test_key_pending_ = TRUE; /* 等 OnKeyDown 消费，勿重复喂引擎 */
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnKeyDown(ITfContext *ctx, WPARAM wParam, LPARAM,
                                    BOOL *pfEaten) {
    if (test_key_pending_) {
        test_key_pending_ = FALSE;
        *pfEaten = last_eaten_; /* Test 已执行，只回结果 */
    } else {
        processKey(ctx, wParam, pfEaten); /* 怪癖路径：只发 OnKeyDown 的应用 */
    }
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnTestKeyUp(ITfContext *, WPARAM, LPARAM,
                                      BOOL *pfEaten) {
    test_key_pending_ = FALSE;
    *pfEaten = FALSE; /* 键抬起一律直通（引擎不消费 release） */
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnKeyUp(ITfContext *, WPARAM, LPARAM,
                                  BOOL *pfEaten) {
    test_key_pending_ = FALSE;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnPreservedKey(ITfContext *, REFGUID,
                                         BOOL *pfEaten) {
    *pfEaten = FALSE;
    return S_OK;
}

/* ---------- ITfCompositionSink ---------- */

STDMETHODIMP TypeliteTSF::OnCompositionTerminated(TfEditCookie,
                                                  ITfComposition *comp) {
    /* 正常关闭路径（EndSession 先清指针再 EndComposition）到达时
     * isCurrentComposition 为假，直接忽略；真外部终止（应用清场）：
     * 隐藏候选窗 + 引擎同步清码 */
    if (isCurrentComposition(comp)) {
        candwin_.hide();
        finalizeComposition();
        resetEngine(NULL);
    }
    return S_OK;
}

/* ---------- 按键处理与渲染 ---------- */

void TypeliteTSF::sendEngineKey(ITfContext *ctx, uint32_t key, uint32_t mods,
                                BOOL *eaten, TLProtoResponse *resp) {
    *eaten = FALSE;
    if (ctx == NULL)
        return;
    /* 记住最近 context：候选窗鼠标回路（无 ctx 可拿）复用 */
    if (ctx != last_ctx_) {
        if (last_ctx_ != NULL)
            last_ctx_->Release();
        last_ctx_ = ctx;
        last_ctx_->AddRef();
    }

    memset(resp, 0, sizeof(*resp));
    if (!ipc_.request_key(key, mods, resp)) {
        /* 管道故障：直通（不卡应用铁律；引擎状态按未收到处理） */
        return;
    }
    *eaten = resp->eaten ? TRUE : FALSE;
}

void TypeliteTSF::processKey(ITfContext *ctx, WPARAM vk, BOOL *pfEaten) {
    *pfEaten = FALSE;
    if (ctx == NULL)
        return;

    const typelite::TranslatedKey t = typelite::translate_key(vk);
    if (!t.valid)
        return; /* 功能键/快捷键/大写：本地直通，省管道往返 */

    TLProtoResponse resp;
    BOOL eaten = FALSE;
    sendEngineKey(ctx, t.key, t.mods, &eaten, &resp);

    last_resp_ = resp;
    last_eaten_ = eaten;
    *pfEaten = eaten;

    if (eaten)
        applyResult(ctx, resp, t.key);
}

/* 候选窗鼠标事件回路：数字选词/翻页 → 引擎键（同一渲染路径） */
void TypeliteTSF::mouseKeyTrampoline(uint32_t key, void *user) {
    TypeliteTSF *self = (TypeliteTSF *)user;
    if (self->last_ctx_ == NULL)
        return;
    TLProtoResponse resp;
    BOOL eaten = FALSE;
    self->sendEngineKey(self->last_ctx_, key, 0, &eaten, &resp);
    if (eaten)
        self->applyResult(self->last_ctx_, resp, 0);
}

/* T-030c：候选刷新（位置随插入点，防溢出翻转由 CandWindow 负责） */
void TypeliteTSF::updateCandidates(ITfContext *ctx, const TLResult &r) {
    if (r.candidate_count <= 0) {
        candwin_.hide();
        return;
    }
    RECT anchor;
    if (getCaretRect(ctx, &anchor)) {
        candwin_.update(r, anchor);
    } else {
        /* 取不到光标（个别宿主）：屏幕左下角兜底，宁显示不消失 */
        RECT fallback = {0, 0, 0, 0};
        candwin_.update(r, fallback);
    }
}

void TypeliteTSF::applyResult(ITfContext *ctx, const TLProtoResponse &resp,
                              uint32_t vk) {
    const TLResult &r = resp.result;

    switch (r.action) {
    case TLA_NOTHING:
        if (r.preedit[0] != '\0') {
            if (!isComposing())
                startComposition(ctx);
            const std::wstring pre = make_preedit(r);
            if (!pre.empty())
                updatePreeditText(ctx, pre.c_str(), (LONG)pre.size());
        } else {
            /* 引擎回到空闲（ESC/误触清空）：结束组合串 */
            if (isComposing())
                endComposition(ctx, TRUE);
        }
        updateCandidates(ctx, r); /* T-030c：候选随编码态刷新 */
        break;

    case TLA_COMMIT: {
        /* 连续上屏：编码区文本原地变结果文本，之后 preedit 继续 */
        const std::wstring text = utf8_to_wide(r.commit_text);
        if (!text.empty())
            insertText(ctx, text.c_str(), (LONG)text.size());
        if (r.preedit[0] != '\0') {
            if (!isComposing())
                startComposition(ctx);
            const std::wstring pre = make_preedit(r);
            if (!pre.empty())
                updatePreeditText(ctx, pre.c_str(), (LONG)pre.size());
        } else if (isComposing()) {
            endComposition(ctx, TRUE);
        }
        updateCandidates(ctx, r); /* 连续上屏后编码继续 → 候选仍在 */
        break;
    }

    case TLA_COMMIT_CLEAR: {
        const std::wstring text = utf8_to_wide(r.commit_text);
        if (!text.empty())
            insertText(ctx, text.c_str(), (LONG)text.size());
        if (isComposing())
            endComposition(ctx, TRUE);
        candwin_.hide(); /* 完成一次输入：无后续编码 */
        break;
    }

    case TLA_COMMIT_PASS: {
        /* 标点顶首选：上屏 候选词 + 本键标点（半角，TSF 侧无法像 ibus
         * 一样把已吃键再转发给应用，改为连同标点一并插入——语义等价） */
        std::wstring text = utf8_to_wide(r.commit_text);
        if (vk >= 0x21 && vk <= 0x7E)
            text += (wchar_t)vk;
        if (!text.empty())
            insertText(ctx, text.c_str(), (LONG)text.size());
        if (isComposing())
            endComposition(ctx, TRUE);
        candwin_.hide();
        break;
    }

    default:
        break;
    }
}

void TypeliteTSF::resetEngine(ITfContext *ctx) {
    /* 引擎清码（ESC）；ctx 仅为将来渲染预留，当前无组合串联动需求 */
    (void)ctx;
    TLProtoResponse resp;
    memset(&resp, 0, sizeof(resp));
    ipc_.request_key(TLK_ESCAPE, 0, &resp); /* 结果弃用：清码是目的 */
}

/* ---------- sink 注册 ---------- */

BOOL TypeliteTSF::initKeyEventSink() {
    ITfKeystrokeMgr *km = NULL;
    if (FAILED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr,
                                           (void **)&km)))
        return FALSE;
    HRESULT hr = km->AdviseKeyEventSink(client_id_, (ITfKeyEventSink *)this,
                                         TRUE);
    km->Release();
    return SUCCEEDED(hr);
}

void TypeliteTSF::uninitKeyEventSink() {
    if (thread_mgr_ == NULL)
        return;
    ITfKeystrokeMgr *km = NULL;
    if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr,
                                              (void **)&km))) {
        km->UnadviseKeyEventSink(client_id_);
        km->Release();
    }
    key_sink_cookie_ = TF_INVALID_COOKIE;
}

BOOL TypeliteTSF::initThreadMgrEventSink() {
    ITfSource *src = NULL;
    if (FAILED(thread_mgr_->QueryInterface(IID_ITfSource, (void **)&src)))
        return FALSE;
    HRESULT hr = src->AdviseSink(IID_ITfThreadMgrEventSink,
                                 (ITfThreadMgrEventSink *)this,
                                 &tm_sink_cookie_);
    src->Release();
    return SUCCEEDED(hr);
}

void TypeliteTSF::uninitThreadMgrEventSink() {
    if (thread_mgr_ == NULL || tm_sink_cookie_ == TF_INVALID_COOKIE)
        return;
    ITfSource *src = NULL;
    if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfSource,
                                              (void **)&src))) {
        src->UnadviseSink(tm_sink_cookie_);
        src->Release();
    }
    tm_sink_cookie_ = TF_INVALID_COOKIE;
}

/* ================= COM 服务器基础设施 ================= */

class TypeliteClassFactory : public IClassFactory {
public:
    TypeliteClassFactory() : ref_count_(1) {}
    virtual ~TypeliteClassFactory() {} /* Release 经基类指针 delete：必须虚 */

    /* IUnknown */
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) {
        if (ppv == NULL)
            return E_INVALIDARG;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_IClassFactory)) {
            *ppv = (IClassFactory *)this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return ++ref_count_; }
    STDMETHODIMP_(ULONG) Release() {
        LONG r = --ref_count_;
        if (r == 0)
            delete this;
        return r;
    }

    /* IClassFactory */
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID riid, void **ppv) {
        if (ppv == NULL)
            return E_INVALIDARG;
        *ppv = NULL;
        if (outer != NULL)
            return CLASS_E_NOAGGREGATION;
        TypeliteTSF *svc = new TypeliteTSF();
        if (svc == NULL)
            return E_OUTOFMEMORY;
        HRESULT hr = svc->QueryInterface(riid, ppv);
        svc->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) {
        InterlockedExchangeAdd(&g_lock_count, lock ? 1 : -1);
        return S_OK;
    }

private:
    LONG ref_count_;
};

/* ---------- DLL 入口与导出 ---------- */

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}

/* COM 导出四件套：导出名由 exports.def 声明（MSVC 与 clang 通用，
 * 避免 dllexport 与 STDAPI 展开式的重声明告警） */

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv) {
    if (!IsEqualCLSID(rclsid, CLSID_TypeLiteTSF))
        return CLASS_E_CLASSNOTAVAILABLE;
    TypeliteClassFactory *fac = new TypeliteClassFactory();
    if (fac == NULL)
        return E_OUTOFMEMORY;
    HRESULT hr = fac->QueryInterface(riid, ppv);
    fac->Release();
    return hr;
}

STDAPI DllCanUnloadNow(void) {
    return (g_object_count == 0 && g_lock_count == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer(void) { return tl_tsf_register_server(); }

STDAPI DllUnregisterServer(void) { return tl_tsf_unregister_server(); }
