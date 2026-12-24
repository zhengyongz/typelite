/*
 * TypeLite TSF —— 文本服务主类实现 + COM 服务器基础设施（T-030b）
 * ============================================================================
 * 生命周期：TSF 激活本服务时经类工厂创建 TypeliteTSF（每线程管理器一份），
 * Activate 里 Advise 各 sink；Deactivate 里 Unadvise 并释放。
 * 按键（T-030e H2b 修订）：OnTestKeyDown 只查询引擎+快照（无副作用，
 * 符合 TSF 规范），OnKeyDown 配对消费快照并执行渲染——兼容 QQ2012
 * 只发 OnKeyDown、Word 多次 OnTestKeyDown 的应用怪癖。
 * 防崩（T-030e A1）：高危回调套 SEH 薄壳（五步契约见 tsf-seh.h）。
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

/* 环境开关读取（T-030e D1/D2：排查双轴，审查 M4） */
static bool env_flag(const wchar_t *name) {
    wchar_t v[8] = L"";
    return GetEnvironmentVariableW(name, v, 8) > 0 && v[0] == L'1';
}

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
      test_key_pending_(FALSE), last_eaten_(FALSE), pending_vk_(0),
      pending_key_(0), anchor_valid_(FALSE), fail_streak_(0),
      server_dead_(false), no_cand_(false), no_composition_(false) {
    memset(&last_resp_, 0, sizeof(last_resp_));
    memset(&anchor_rect_, 0, sizeof(anchor_rect_));
    /* 排查双轴（T-030e M4）：TL_TSF_NOCAND / TL_TSF_NOCOMPOSITION */
    no_cand_ = env_flag(L"TL_TSF_NOCAND");
    no_composition_ = env_flag(L"TL_TSF_NOCOMPOSITION");
    candwin_.setKeySink(mouseKeyTrampoline, this);
    tl_tsf_object_count_add(1);
    TLOG("TypeliteTSF created (pid=%lu) no_cand=%d no_composition=%d",
         (unsigned long)GetCurrentProcessId(), (int)no_cand_,
         (int)no_composition_);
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

/* SEH 薄壳（T-030e A1，五步契约见 tsf-seh.h）：__try 体只 POD 透传 */

STDMETHODIMP TypeliteTSF::Activate(ITfThreadMgr *ptm, TfClientId tid) {
    __try {
        return ActivateImpl(ptm, tid);
    } __except (tlseh::crash_filter(GetExceptionInformation(), "Activate")) {
        crash_cleanup("Activate");
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::Deactivate() {
    __try {
        return DeactivateImpl();
    } __except (tlseh::crash_filter(GetExceptionInformation(), "Deactivate")) {
        crash_cleanup("Deactivate");
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::ActivateImpl(ITfThreadMgr *ptm, TfClientId tid) {
    if (ptm == NULL)
        return E_INVALIDARG;

    thread_mgr_ = ptm;
    thread_mgr_->AddRef();
    client_id_ = tid;

    if (!initThreadMgrEventSink() || !initKeyEventSink()) {
        DeactivateImpl();
        return E_FAIL;
    }
    /* server 连接不预热：首键按需拉起（正式部署走登录自启，
     * 按需拉起仅兜底）。重置失败退避（C2：新会话给 server 新机会） */
    server_dead_ = false;
    fail_streak_ = 0;
    TLOG("Activate tid=%lu (dead reset)", (unsigned long)tid);
    return S_OK;
}

STDMETHODIMP TypeliteTSF::DeactivateImpl() {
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
    /* pending 作废：切换后旧快照不可再消费 */
    test_key_pending_ = FALSE;
    pending_vk_ = 0;
    pending_key_ = 0;
    TLOG("Deactivate done");
    return S_OK;
}

/* ---------- ITfThreadMgrEventSink（文档焦点） ---------- */

STDMETHODIMP TypeliteTSF::OnInitDocumentMgr(ITfDocumentMgr *) { return S_OK; }
STDMETHODIMP TypeliteTSF::OnUninitDocumentMgr(ITfDocumentMgr *) {
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnSetFocus(ITfDocumentMgr *focus,
                                     ITfDocumentMgr *prev) {
    __try {
        return OnSetFocusDocImpl(focus, prev);
    } __except (tlseh::crash_filter(GetExceptionInformation(),
                                  "OnSetFocus(doc)")) {
        crash_cleanup("OnSetFocus(doc)");
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::OnSetFocusDocImpl(ITfDocumentMgr *focus,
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
        TLOG("OnSetFocus(doc): switched, cleared");
    }
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnPushContext(ITfContext *) { return S_OK; }
STDMETHODIMP TypeliteTSF::OnPopContext(ITfContext *) { return S_OK; }

/* ---------- ITfKeyEventSink ---------- */

STDMETHODIMP TypeliteTSF::OnSetFocus(BOOL fForeground) {
    __try {
        return OnSetFocusBoolImpl(fForeground);
    } __except (tlseh::crash_filter(GetExceptionInformation(),
                                  "OnSetFocus(fg)")) {
        crash_cleanup("OnSetFocus(fg)");
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::OnSetFocusBoolImpl(BOOL fForeground) {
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
                                        LPARAM lp, BOOL *pfEaten) {
    __try {
        return OnTestKeyDownImpl(ctx, wParam, lp, pfEaten);
    } __except (tlseh::crash_filter(GetExceptionInformation(),
                                  "OnTestKeyDown")) {
        crash_cleanup("OnTestKeyDown");
        if (pfEaten != NULL)
            *pfEaten = FALSE; /* 五步契约：该键放行给应用 */
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::OnTestKeyDownImpl(ITfContext *ctx, WPARAM wParam,
                                            LPARAM, BOOL *pfEaten) {
    /* T-030e H2b（审查 🔴）：Test 阶段无副作用——只查询引擎（有状态
     * 的判定必须问引擎）+ 快照结果；写宿主（applyResult）推迟到
     * OnKeyDown。原实现在此就写宿主，审查复现证实 Test/Key 双事件
     * 下会重复执行 = 重复上屏/宿主编辑状态竞争（闪退/吞键源）。 */
    *pfEaten = FALSE;
    pending_vk_ = 0;
    test_key_pending_ = FALSE;
    if (ctx == NULL)
        return S_OK;

    const typelite::TranslatedKey t = typelite::translate_key(wParam);
    if (!t.valid)
        return S_OK; /* 功能键/快捷键/大写：本地直通，省管道往返 */

    TLProtoResponse resp;
    BOOL eaten = FALSE;
    sendEngineKey(ctx, t.key, t.mods, &eaten, &resp);
    *pfEaten = eaten;

    if (eaten) {
        pending_vk_ = (uint32_t)wParam;
        pending_key_ = t.key;
        last_resp_ = resp;
        last_eaten_ = TRUE;
        test_key_pending_ = TRUE;
        TLOG("TestKeyDown vk=%lu key=%u eaten=1 -> pending",
             (unsigned long)wParam, (unsigned)t.key);
    } else {
        TLOG("TestKeyDown vk=%lu eaten=0", (unsigned long)wParam);
    }
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnKeyDown(ITfContext *ctx, WPARAM wParam, LPARAM lp,
                                    BOOL *pfEaten) {
    __try {
        return OnKeyDownImpl(ctx, wParam, lp, pfEaten);
    } __except (tlseh::crash_filter(GetExceptionInformation(), "OnKeyDown")) {
        crash_cleanup("OnKeyDown");
        if (pfEaten != NULL)
            *pfEaten = FALSE;
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::OnKeyDownImpl(ITfContext *ctx, WPARAM wParam,
                                        LPARAM, BOOL *pfEaten) {
    *pfEaten = FALSE;
    if (test_key_pending_) {
        if (pending_vk_ == (uint32_t)wParam) {
            /* 配对成功：消费 Test 快照——这里是真正写宿主的执行点 */
            test_key_pending_ = FALSE;
            pending_vk_ = 0;
            *pfEaten = last_eaten_;
            TLOG("KeyDown vk=%lu matched -> apply", (unsigned long)wParam);
            if (last_eaten_) {
                applyResult(ctx, last_resp_, pending_key_);
            }
            pending_key_ = 0;
            return S_OK;
        }
        /* 键不匹配（Test 与 Key 之间插入了其它键）：pending 作废 */
        test_key_pending_ = FALSE;
        pending_vk_ = 0;
        TLOG("KeyDown vk=%lu MISMATCH pending -> full path",
             (unsigned long)wParam);
    }
    /* 怪癖路径（QQ2012 只发 OnKeyDown）或 pending 作废：全路径执行。
     * OnKeyDown 是键交付点，允许写宿主。 */
    processKey(ctx, wParam, pfEaten);
    return S_OK;
}

STDMETHODIMP TypeliteTSF::OnTestKeyUp(ITfContext *, WPARAM, LPARAM,
                                      BOOL *pfEaten) {
    test_key_pending_ = FALSE; /* 键抬起：pending 作废（Test/Key 未配对） */
    *pfEaten = FALSE;          /* 键抬起一律直通（引擎不消费 release） */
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

STDMETHODIMP TypeliteTSF::OnCompositionTerminated(TfEditCookie ec,
                                                  ITfComposition *comp) {
    __try {
        return OnCompositionTerminatedImpl(ec, comp);
    } __except (tlseh::crash_filter(GetExceptionInformation(),
                                  "OnCompositionTerminated")) {
        crash_cleanup("OnCompositionTerminated");
        return E_FAIL;
    }
}

STDMETHODIMP TypeliteTSF::OnCompositionTerminatedImpl(TfEditCookie,
                                                      ITfComposition *comp) {
    /* 正常关闭路径（EndSession 先清指针再 EndComposition）到达时
     * isCurrentComposition 为假，直接忽略；真外部终止（应用清场）：
     * 隐藏候选窗 + 引擎同步清码 */
    if (isCurrentComposition(comp)) {
        candwin_.hide();
        finalizeComposition();
        resetEngine(NULL);
        TLOG("OnCompositionTerminated: external abort, cleared");
    }
    return S_OK;
}

/* ---------- 按键处理与渲染 ---------- */

/* T-030e H1：锚点成员写入（AnchorSession 调用） */
void TypeliteTSF::setAnchorRect(const RECT &rc) {
    anchor_rect_ = rc;
    anchor_valid_ = TRUE;
}

/* 审查 M3 五步契约第 2/3 步：薄壳 except 分支调用。自身容忍再崩
 * （嵌套 __try）；函数内不得有 C++ 对象（C2712）。 */
void TypeliteTSF::crash_cleanup(const char *where) {
    TLOG("crash_cleanup at %s", where);
    __try {
        candwin_.hide();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    __try {
        if (composition_ != NULL && last_ctx_ != NULL)
            endComposition(last_ctx_, TRUE);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    finalizeComposition();
    server_dead_ = true; /* 后续按键一律直通，直到重新 Activate */
}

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

    if (server_dead_) {
        /* T-030e C2：dead 模式全直通（Activate/Deactivate 重置） */
        TLOG("server-dead: direct pass key=%u", (unsigned)key);
        return;
    }

    memset(resp, 0, sizeof(*resp));
    if (!ipc_.request_key(key, mods, resp)) {
        /* 管道故障：直通（不卡应用铁律）；连续 3 次进 dead 模式
         *（审查：3 次阈值合理）——超时收紧后 3 键总开销 <1s */
        if (++fail_streak_ >= 3) {
            server_dead_ = true;
            TLOG("ipc fail streak=%d -> server-dead", fail_streak_);
        } else {
            TLOG("ipc fail (%d/3) key=%u", fail_streak_, (unsigned)key);
        }
        return;
    }
    fail_streak_ = 0;
    *eaten = resp->eaten ? TRUE : FALSE;
}

void TypeliteTSF::processKey(ITfContext *ctx, WPARAM vk, BOOL *pfEaten) {
    /* 全路径（怪癖应用只发 OnKeyDown / pending 作废时）：查询+执行。
     * OnKeyDown 是键交付点，允许写宿主。 */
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

/* 候选窗鼠标事件回路：数字选词/翻页 → 引擎键（同一渲染路径）。
 * 薄壳保护（T-030e A1）：本链在 OnKeyDown 壳外（从 WndProc 来）；
 * __try 体仅 POD 局部（C2712）。 */
void TypeliteTSF::mouseKeyTrampoline(uint32_t key, void *user) {
    TypeliteTSF *self = (TypeliteTSF *)user;
    if (self->last_ctx_ == NULL)
        return;
    __try {
        TLProtoResponse resp;
        BOOL eaten = FALSE;
        self->sendEngineKey(self->last_ctx_, key, 0, &eaten, &resp);
        if (eaten)
            self->applyResult(self->last_ctx_, resp, 0);
    } __except (tlseh::crash_filter(GetExceptionInformation(),
                                  "mouseKeyTrampoline")) {
        self->crash_cleanup("mouseKeyTrampoline");
    }
}

/* T-030c：候选刷新（位置随插入点，防溢出翻转由 CandWindow 负责） */
void TypeliteTSF::updateCandidates(ITfContext *ctx, const TLResult &r) {
    if (no_cand_) /* T-030e D1：排查轴 1（TL_TSF_NOCAND=1）禁用候选窗 */
        return;
    if (r.candidate_count <= 0) {
        candwin_.hide();
        return;
    }
    RECT anchor;
    if (getCaretRect(ctx, &anchor)) {
        candwin_.update(r, anchor);
    } else {
        /* 取不到光标（个别宿主）：屏幕左下角兑底，宁显示不消失 */
        RECT fallback = {0, 0, 0, 0};
        candwin_.update(r, fallback);
    }
}

void TypeliteTSF::applyResult(ITfContext *ctx, const TLProtoResponse &resp,
                              uint32_t vk) {
    if (no_composition_) {
        /* T-030e D1（审查 M4）：排查轴 2——跳过全部 EditSession，
         * 键被吞但不上屏；用于把闪退二分到「组合串链 vs 候选窗」 */
        TLOG("applyResult: NOCOMPOSITION mode, vk=%u (no-op)",
             (unsigned)vk);
        return;
    }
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
