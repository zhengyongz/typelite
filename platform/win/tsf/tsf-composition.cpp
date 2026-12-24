/*
 * TypeLite TSF —— 组合串（内嵌编码区）与上屏的 EditSession 实现（T-030b）
 * ============================================================================
 *
 * TSF 铁律：文档编辑必须经 ITfEditSession（RequestEditSession 调度）。
 * 本文件四个 session：
 *   StartSession   建组合串（InsertTextAtSelection QUERYONLY 取插入点 →
 *                  ContextComposition::StartComposition）
 *   InsertSession  上屏：SetText(commit) 替换组合串 range（编码区原地变
 *                  结果文本）→ Collapse END → SetSelection
 *   UpdateSession  更新编码区：SetText(preedit) → 光标收尾
 *   EndSession     结束：SetText(L"") 清编码 → 先清当前指针（防
 *                  EndComposition 同步回调 OnCompositionTerminated 被误判
 *                  为外部终止，Weasel 同款坑规避）→ EndComposition
 *
 * 顺序与快照：session 文本在构造时拷贝快照；同 context 的
 * RequestEditSession 保序执行（同步/异步均不乱序）——渲染终态正确。
 * session 是 COM 对象（ref=1 起步；异步时由 TSF 持引用，执行完自删）。
 */
#include "tsf-main.h"

#include <utility> /* std::move */

#include <string>

/* llvm-mingw 头缺此宏（真 SDK 在 msctf.h）；公开稳定常量 */
#ifndef TF_ES_SYNCHRONOUS
#define TF_ES_SYNCHRONOUS ((DWORD)0x1)
#endif

namespace {

/* ---------- session 基类：IUnknown + 引用持有 ---------- */

class SessionBase : public ITfEditSession {
public:
    /* IUnknown */
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) {
        if (ppv == NULL)
            return E_INVALIDARG;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_ITfEditSession)) {
            *ppv = (ITfEditSession *)this;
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

protected:
    SessionBase(TypeliteTSF *tsf, ITfContext *ctx)
        : ref_count_(1), tsf_(tsf), ctx_(ctx) {
        tsf_->AddRef();
        ctx_->AddRef();
    }
    virtual ~SessionBase() {
        if (ctx_ != NULL)
            ctx_->Release();
        if (tsf_ != NULL)
            tsf_->Release();
    }

    LONG ref_count_;
    TypeliteTSF *tsf_; /* AddRef 持有：异步执行可能晚于 Deactivate */
    ITfContext *ctx_;  /* 同上 */
};

/* ---------- 通用小工具 ---------- */

void setSelectionToEnd(TfEditCookie ec, ITfContext *ctx,
                       ITfRange *range) {
    range->Collapse(ec, TF_ANCHOR_END);
    TF_SELECTION sel;
    sel.range = range;
    sel.style.ase = TF_AE_NONE;
    sel.style.fInterimChar = FALSE;
    ctx->SetSelection(ec, 1, &sel);
}

/* ---------- Start：创建组合串 ---------- */

class StartSession : public SessionBase {
public:
    StartSession(TypeliteTSF *tsf, ITfContext *ctx)
        : SessionBase(tsf, ctx) {}

    STDMETHODIMP DoEditSession(TfEditCookie ec) {
        ITfInsertAtSelection *ias = NULL;
        if (FAILED(ctx_->QueryInterface(IID_ITfInsertAtSelection,
                                        (void **)&ias)))
            return E_FAIL;
        ITfRange *range = NULL;
        HRESULT hr = ias->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, NULL, 0,
                                                 &range);
        ias->Release();
        if (FAILED(hr) || range == NULL)
            return E_FAIL;

        ITfContextComposition *cc = NULL;
        if (FAILED(ctx_->QueryInterface(IID_ITfContextComposition,
                                        (void **)&cc))) {
            range->Release();
            return E_FAIL;
        }
        ITfComposition *comp = NULL;
        hr = cc->StartComposition(ec, range, (ITfCompositionSink *)tsf_,
                                  &comp);
        cc->Release();
        if (SUCCEEDED(hr) && comp != NULL) {
            tsf_->setComposition(comp);
            setSelectionToEnd(ec, ctx_, range);
            comp->Release(); /* tsf_ 已 AddRef 持有 */
        }
        range->Release();
        return SUCCEEDED(hr) ? S_OK : E_FAIL;
    }
};

/* ---------- Insert：上屏（组合串 range 原地替换为结果文本） ---------- */

class InsertSession : public SessionBase {
public:
    InsertSession(TypeliteTSF *tsf, ITfContext *ctx, std::wstring text)
        : SessionBase(tsf, ctx), text_(std::move(text)) {}

    STDMETHODIMP DoEditSession(TfEditCookie ec) {
        ITfComposition *comp = tsf_->composition();
        /* 无组合串的罕见路径（首个动作即上屏）：直接选区插入
         *（flags=0 普通插入，不依赖罕见常量） */
        if (comp == NULL) {
            ITfInsertAtSelection *ias = NULL;
            if (FAILED(ctx_->QueryInterface(IID_ITfInsertAtSelection,
                                            (void **)&ias)))
                return E_FAIL;
            HRESULT hr = ias->InsertTextAtSelection(
                ec, 0, text_.c_str(), (LONG)text_.size(), NULL);
            ias->Release();
            return hr;
        }

        ITfRange *range = NULL;
        if (FAILED(comp->GetRange(&range)))
            return E_FAIL;
        HRESULT hr = range->SetText(ec, 0, text_.c_str(),
                                    (LONG)text_.size());
        if (SUCCEEDED(hr))
            setSelectionToEnd(ec, ctx_, range);
        range->Release();
        return SUCCEEDED(hr) ? S_OK : E_FAIL;
    }

private:
    std::wstring text_;
};

/* ---------- Update：更新编码区文本 ---------- */

class UpdateSession : public SessionBase {
public:
    UpdateSession(TypeliteTSF *tsf, ITfContext *ctx, std::wstring text)
        : SessionBase(tsf, ctx), text_(std::move(text)) {}

    STDMETHODIMP DoEditSession(TfEditCookie ec) {
        ITfComposition *comp = tsf_->composition();
        if (comp == NULL)
            return E_FAIL;
        ITfRange *range = NULL;
        if (FAILED(comp->GetRange(&range)))
            return E_FAIL;
        HRESULT hr = range->SetText(ec, 0, text_.c_str(),
                                    (LONG)text_.size());
        if (SUCCEEDED(hr))
            setSelectionToEnd(ec, ctx_, range);
        range->Release();
        return SUCCEEDED(hr) ? S_OK : E_FAIL;
    }

private:
    std::wstring text_;
};

/* ---------- End：结束组合串 ---------- */

class EndSession : public SessionBase {
public:
    EndSession(TypeliteTSF *tsf, ITfContext *ctx, ITfComposition *comp,
               BOOL clear)
        : SessionBase(tsf, ctx), comp_(comp), clear_(clear) {
        if (comp_ != NULL)
            comp_->AddRef(); /* 快照持有：执行时组合串可能已被换掉 */
    }
    virtual ~EndSession() {
        if (comp_ != NULL)
            comp_->Release();
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) {
        if (comp_ == NULL)
            return S_OK;
        if (clear_) {
            ITfRange *range = NULL;
            if (SUCCEEDED(comp_->GetRange(&range))) {
                range->SetText(ec, 0, L"", 0);
                range->Release();
            }
        }
        /* 先摘当前指针再 EndComposition：其可能同步回调
         * OnCompositionTerminated，避免被误判为外部终止（Weasel 坑） */
        if (tsf_->isCurrentComposition(comp_))
            tsf_->finalizeComposition();
        comp_->EndComposition(ec);
        return S_OK;
    }

private:
    ITfComposition *comp_;
    BOOL clear_;
};

/* ---------- Anchor：取插入点屏幕矩形（候选窗定位，T-030c） ----------
 * T-030e H1 修正（审查 🔴）：原实现把调用方栈上局部变量的地址交给
 * ASYNCDONTCARE 的 EditSession——session 延后执行时写已销毁的栈内存
 * （野指针写，宿主闪退的确定性根因）。现改为写 TypeliteTSF 成员
 * anchor_rect_（生命周期与对象一致），并优先同步执行（返回值语义
 * = 本轮是否拿到有效锚点）；宿主锁被占时退异步、本轮沿用旧值。 */

class AnchorSession : public SessionBase {
public:
    AnchorSession(TypeliteTSF *tsf, ITfContext *ctx)
        : SessionBase(tsf, ctx) {}

    STDMETHODIMP DoEditSession(TfEditCookie ec) {
        ITfContextView *view = NULL;
        if (FAILED(ctx_->GetActiveView(&view)))
            return E_FAIL;
        TF_SELECTION sel;
        ULONG n = 0;
        RECT rc;
        BOOL clipped = FALSE;
        HRESULT hr = E_FAIL;
        if (SUCCEEDED(ctx_->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel,
                                         &n)) &&
            n == 1) {
            hr = view->GetTextExt(ec, sel.range, &rc, &clipped);
            sel.range->Release();
            if (SUCCEEDED(hr) && (rc.left != 0 || rc.top != 0)) {
                /* GetTextExt 返回客户坐标 → 转屏幕（候选窗是顶级窗） */
                HWND host = NULL;
                if (SUCCEEDED(view->GetWnd(&host)) && host != NULL) {
                    POINT pt = {rc.left, rc.top};
                    POINT pt2 = {rc.right, rc.bottom};
                    MapWindowPoints(host, NULL, &pt, 1);
                    MapWindowPoints(host, NULL, &pt2, 1);
                    rc.left = pt.x;
                    rc.top = pt.y;
                    rc.right = pt2.x;
                    rc.bottom = pt2.y;
                }
                tsf_->setAnchorRect(rc); /* 写成员：异步也安全（H1） */
                return S_OK;
            } else {
                hr = E_FAIL;
            }
        }
        view->Release();
        return SUCCEEDED(hr) ? S_OK : E_FAIL;
    }
};

} /* namespace */

/* ================ TypeliteTSF 组合串门面（头文件声明） ================
 * T-030e H2a（审查 🔴）：五处 RequestEditSession 的返回值原全部丢弃
 * ——受理失败（TF_E_SYNCHRONOUS/E_FAIL 等）完全静默，"键被吃了
 * 但什么都没上屏"的直接实现层。现全部检查并落日志；门面返回 BOOL。 */

BOOL TypeliteTSF::startComposition(ITfContext *ctx) {
    if (composition_ != NULL || ctx == NULL)
        return TRUE;
    StartSession *s = new StartSession(this, ctx);
    HRESULT hr;
    ctx->RequestEditSession(client_id_, s,
                            TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    s->Release();
    if (FAILED(hr)) {
        TLOG("startComposition: RequestEditSession failed 0x%08lX",
             (unsigned long)hr);
        return FALSE;
    }
    return TRUE;
}

BOOL TypeliteTSF::endComposition(ITfContext *ctx, BOOL clear) {
    if (ctx == NULL)
        return FALSE;
    EndSession *s = new EndSession(this, ctx, composition_, clear);
    HRESULT hr;
    ctx->RequestEditSession(client_id_, s,
                            TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    s->Release();
    if (FAILED(hr)) {
        TLOG("endComposition: RequestEditSession failed 0x%08lX",
             (unsigned long)hr);
        return FALSE;
    }
    return TRUE;
}

BOOL TypeliteTSF::getCaretRect(ITfContext *ctx, RECT *out) {
    /* H1：锚点写成员（anchor_rect_），返回值 = 是否有可用锚点（本轮
     * 同步成功或上轮有效值）；不再把栈地址交给 session。 */
    if (ctx != NULL) {
        AnchorSession *s = new AnchorSession(this, ctx);
        HRESULT hr;
        ctx->RequestEditSession(client_id_, s, TF_ES_SYNCHRONOUS | TF_ES_READ,
                                 &hr);
        if (FAILED(hr)) {
            /* 宿主编辑锁被占：退异步（写成员安全），本轮沿用旧锚点 */
            ctx->RequestEditSession(client_id_, s,
                                    TF_ES_ASYNCDONTCARE | TF_ES_READ, &hr);
        }
        s->Release();
        if (FAILED(hr))
            TLOG("getCaretRect: RequestEditSession failed 0x%08lX",
                 (unsigned long)hr);
    }
    if (out != NULL)
        *out = anchor_rect_;
    return anchor_valid_;
}

BOOL TypeliteTSF::updatePreeditText(ITfContext *ctx, const wchar_t *text,
                                    LONG len) {
    if (ctx == NULL || text == NULL || len <= 0)
        return FALSE;
    /* len 是 wchar 数；wstring 构造按长度截断（不依赖 NUL） */
    UpdateSession *s =
        new UpdateSession(this, ctx, std::wstring(text, (size_t)len));
    HRESULT hr;
    ctx->RequestEditSession(client_id_, s,
                            TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    s->Release();
    if (FAILED(hr)) {
        TLOG("updatePreeditText: RequestEditSession failed 0x%08lX",
             (unsigned long)hr);
        return FALSE;
    }
    return TRUE;
}

BOOL TypeliteTSF::insertText(ITfContext *ctx, const wchar_t *text,
                              LONG len) {
    if (ctx == NULL || text == NULL || len <= 0)
        return FALSE;
    InsertSession *s =
        new InsertSession(this, ctx, std::wstring(text, (size_t)len));
    HRESULT hr;
    ctx->RequestEditSession(client_id_, s,
                            TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    s->Release();
    if (FAILED(hr)) {
        TLOG("insertText: RequestEditSession failed 0x%08lX",
             (unsigned long)hr);
        return FALSE;
    }
    return TRUE;
}

void TypeliteTSF::abortComposition(ITfContext *ctx) {
    if (ctx == NULL)
        return;
    candwin_.hide(); /* T-030c：清场同步收候选窗 */
    resetEngine(ctx);
    if (composition_ != NULL)
        endComposition(ctx, TRUE);
}

void TypeliteTSF::setComposition(ITfComposition *comp) {
    if (composition_ != NULL)
        composition_->Release();
    composition_ = comp;
    if (composition_ != NULL)
        composition_->AddRef();
}

BOOL TypeliteTSF::isCurrentComposition(ITfComposition *comp) const {
    return composition_ != NULL && composition_ == comp;
}

void TypeliteTSF::finalizeComposition() {
    if (composition_ != NULL) {
        composition_->Release();
        composition_ = NULL;
    }
}
