/*
 * TypeLite TSF —— 文本服务主类（T-030b）
 * ============================================================================
 *
 * 接口集（Weasel 通读后的 MVP 裁剪）：
 *   ITfTextInputProcessor     生命周期（Activate/Deactivate）
 *   ITfThreadMgrEventSink     文档焦点切换（OnSetFocus → 切走清码，对齐
 *                             Linux 端 focus_out 清码语义）
 *   ITfKeyEventSink           按键路由（OnTestKeyDown 即执行 + pending
 *                             去重——Weasel 验证模式，兼容 QQ2012 只发
 *                             OnKeyDown、Word 多次 OnTestKeyDown 怪癖）
 *   ITfCompositionSink        外部终止组合串（应用清场 → 引擎清码）
 *
 * 按键流（T-030e H2b 按审查修订）：
 *   OnTestKeyDown → 仅查询：翻译 → IPC → 快照 eaten/TLResult
 *                   （无副作用——不写宿主，符合 TSF 规范）
 *   OnKeyDown     → 配对消费 Test 快照 → 此时才 applyResult
 *                   （真正写宿主点）；怪癖应用只发 OnKeyDown 则走
 *                   processKey 全路径
 *   pending 配对：Test 与 Key 的 vk 必须一致才消费，插入其它键作废
 *
 * 渲染规则（TLResult.action 驱动；组合串 = 内嵌编码区）：
 *   NOTHING            preedit 非空 → 更新组合串；空 → 结束组合串
 *   COMMIT             SetText(commit)（组合串 range 替换）→ 再更新 preedit
 *   COMMIT_CLEAR       SetText(commit) → EndComposition
 *   COMMIT_PASS        SetText(commit + 本键标点字符) → EndComposition
 *
 * 防崩（T-030e A1）：高危 TSF 回调套 SEH 薄壳（五步契约见 tsf-seh.h）
 * ——捕获后清场 + 标记 server-dead + eaten=FALSE，绝不拖崩宿主。
 *
 * 状态不变量：composition_ 非空 ⇔ 引擎 preedit 非空（正常路径）；
 * 管道任何故障 → 该键直通，不渲染（不卡应用铁律）；连续 3 次故障 →
 * server-dead 全直通，直到重新 Activate（审查 C2）。
 */
#ifndef TYPELITE_TSF_MAIN_H
#define TYPELITE_TSF_MAIN_H

#include <msctf.h>

#include "../proto.h"
#include "candwin.h"
#include "ipc-client.h"
#include "tsf-seh.h"

class TypeliteTSF : public ITfTextInputProcessor,
                    public ITfThreadMgrEventSink,
                    public ITfKeyEventSink,
                    public ITfCompositionSink {
public:
    TypeliteTSF();
    virtual ~TypeliteTSF();

    /* IUnknown */
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv);
    STDMETHODIMP_(ULONG) AddRef();
    STDMETHODIMP_(ULONG) Release();

    /* ITfTextInputProcessor */
    STDMETHODIMP Activate(ITfThreadMgr *ptm, TfClientId tid);
    STDMETHODIMP Deactivate();

    /* ITfThreadMgrEventSink */
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *);
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *);
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *focus, ITfDocumentMgr *prev);
    STDMETHODIMP OnPushContext(ITfContext *);
    STDMETHODIMP OnPopContext(ITfContext *);

    /* ITfKeyEventSink */
    STDMETHODIMP OnSetFocus(BOOL fForeground);
    STDMETHODIMP OnTestKeyDown(ITfContext *ctx, WPARAM wParam, LPARAM lParam,
                               BOOL *pfEaten);
    STDMETHODIMP OnKeyDown(ITfContext *ctx, WPARAM wParam, LPARAM lParam,
                           BOOL *pfEaten);
    STDMETHODIMP OnTestKeyUp(ITfContext *ctx, WPARAM wParam, LPARAM lParam,
                             BOOL *pfEaten);
    STDMETHODIMP OnKeyUp(ITfContext *ctx, WPARAM wParam, LPARAM lParam,
                         BOOL *pfEaten);
    STDMETHODIMP OnPreservedKey(ITfContext *ctx, REFGUID rguid,
                                BOOL *pfEaten);

    /* ITfCompositionSink */
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite,
                                         ITfComposition *pComposition);

    /* ---------- 组合串操作（tsf-composition.cpp） ---------- */
    BOOL startComposition(ITfContext *ctx);
    BOOL endComposition(ITfContext *ctx, BOOL clear);
    BOOL updatePreeditText(ITfContext *ctx, const wchar_t *text, LONG len);
    BOOL insertText(ITfContext *ctx, const wchar_t *text, LONG len);
    void abortComposition(ITfContext *ctx); /* 清码 + 清组合串 */
    BOOL getCaretRect(ITfContext *ctx, RECT *out); /* 插入点屏幕矩形（T-030c）
                                                   * 返回值=是否有可用锚点
                                                   * （本轮或上轮） */

    /* 内部访问（EditSession 类用） */
    void setComposition(ITfComposition *comp);
    void setAnchorRect(const RECT &rc); /* T-030e H1：AnchorSession 写入 */
    ITfComposition *composition() const { return composition_; }
    BOOL isComposing() const { return composition_ != NULL; }
    BOOL isCurrentComposition(ITfComposition *comp) const;
    void finalizeComposition(); /* 仅清指针（EndComposition 内部用） */
    ITfThreadMgr *threadMgr() const { return thread_mgr_; }
    TfClientId clientId() const { return client_id_; }

private:
    /* 真实实现（SEH 薄壳内部，T-030e A1） */
    STDMETHODIMP ActivateImpl(ITfThreadMgr *ptm, TfClientId tid);
    STDMETHODIMP DeactivateImpl();
    STDMETHODIMP OnSetFocusDocImpl(ITfDocumentMgr *focus,
                                   ITfDocumentMgr *prev);
    STDMETHODIMP OnSetFocusBoolImpl(BOOL fForeground);
    STDMETHODIMP OnTestKeyDownImpl(ITfContext *ctx, WPARAM wParam,
                                   LPARAM lParam, BOOL *pfEaten);
    STDMETHODIMP OnKeyDownImpl(ITfContext *ctx, WPARAM wParam, LPARAM lParam,
                               BOOL *pfEaten);
    STDMETHODIMP OnCompositionTerminatedImpl(TfEditCookie ecWrite,
                                             ITfComposition *pComposition);

    /* 审查 M3 五步契约的第 2/3 步：清场 + 标记 dead（薄壳 except 分支） */
    void crash_cleanup(const char *where);

    void processKey(ITfContext *ctx, WPARAM vk, BOOL *pfEaten);
    /* TL 域键（鼠标回路复用）：数字选词、翻页等 */
    void sendEngineKey(ITfContext *ctx, uint32_t key, uint32_t mods,
                       BOOL *eaten, TLProtoResponse *resp);
    void applyResult(ITfContext *ctx, const TLProtoResponse &resp,
                     uint32_t vk);
    void updateCandidates(ITfContext *ctx, const TLResult &r); /* T-030c */
    static void mouseKeyTrampoline(uint32_t key, void *user);
    BOOL initKeyEventSink();
    void uninitKeyEventSink();
    BOOL initThreadMgrEventSink();
    void uninitThreadMgrEventSink();
    void resetEngine(ITfContext *ctx); /* ESC 清码（引擎+组合串） */

    LONG ref_count_;
    ITfThreadMgr *thread_mgr_;
    TfClientId client_id_;
    DWORD tm_sink_cookie_;
    DWORD key_sink_cookie_;
    ITfComposition *composition_;

    typelite::IpcClient ipc_;
    typelite::CandWindow candwin_; /* T-030c 自绘候选窗 */
    ITfContext *last_ctx_;    /* 最近按键 context（鼠标回路复用） */

    /* ---- T-030e 按审查新增状态 ---- */
    BOOL test_key_pending_; /* Test 已查询，等 OnKeyDown 消费 */
    BOOL last_eaten_;       /* pending 期间 OnKeyDown 回的 eaten */
    TLProtoResponse last_resp_;
    uint32_t pending_vk_;   /* Test 键的原始 VK（配对校验，H2b） */
    uint32_t pending_key_;  /* Test 键的引擎 ABI 码（applyResult 标点还原） */
    RECT anchor_rect_;      /* 锚点成员化（H1：异步 session 安全） */
    BOOL anchor_valid_;
    int fail_streak_;       /* IPC 连续失败计数（C2，3 次→dead） */
    bool server_dead_;      /* dead 模式全直通，直到重新 Activate（C2） */
    bool no_cand_;          /* TL_TSF_NOCAND=1：候选窗禁用（排查轴 1） */
    bool no_composition_;   /* TL_TSF_NOCOMPOSITION=1：跳过全部
                             * EditSession（排查轴 2，审查 M4） */
};

/* COM 服务器基础设施（tsf-main.cpp 内） */
HMODULE tl_tsf_module_handle(void);
void tl_tsf_object_count_add(LONG delta);

/* 注册/注销（tsf-register.cpp；被 DllRegisterServer 调用） */
HRESULT tl_tsf_register_server(void);
HRESULT tl_tsf_unregister_server(void);

#endif /* TYPELITE_TSF_MAIN_H */
