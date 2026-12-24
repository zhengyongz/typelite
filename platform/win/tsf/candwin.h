/*
 * TypeLite TSF —— 自绘候选窗（T-030c，D-021：普通 Win32 窗口 MVP）
 * ============================================================================
 *
 * 窗口形态：WS_POPUP 无边框 + WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
 * WS_EX_NOACTIVATE（永不抢焦点——输入法窗口铁律）。
 *
 * 渲染：GDI 双缓冲（内存 DC 一次绘制 + BitBlip），横排布局：
 *   [① 词文 W:注释] [② 词文] ... 共 TL_MAX_CANDIDATES 格；
 *   高亮格描边（当前空格将上屏项）；无注释候选只画词文。
 *
 * 定位：primary monitor 附近 + 光标位置锚定（TSF 侧 GetTextExt 取
 * 组合串首字符矩阵，调用 updatePlacement）；屏幕右/下缘自动翻转。
 *
 * 交互（WM 消息 → 折算回引擎键）：
 *   左键点词格  → 模拟数字键 1..9 选第 N 候选
 *   滚轮上/下   → TLK_PAGE_UP / TLK_PAGE_DOWN
 *   其余消息不动焦点
 *
 * 线程约定（T-030e H3b 修正）：TSF 回调不保证同线程（按键在宿主 UI
 * 线程、焦点事件来自 TSF 线程、组合串终止可能来自编辑线程）——所有
 * 状态经 lock_（CRITICAL_SECTION）保护；回调宿主（emitKey →
 * mouseKeyTrampoline）在锁外执行，防递归死锁。
 * 消息由宿主消息泵派发（我们只 CreateWindow，不跑独立泵）。
 */
#ifndef TYPELITE_TSF_CANDWIN_H
#define TYPELITE_TSF_CANDWIN_H

#include <windows.h>

#include <cstdint>

#include "typelite/im.h" /* TLResult（引擎 ABI——平台层允许依赖） */

namespace typelite {

class CandWindow {
public:
    CandWindow();
    ~CandWindow();

    CandWindow(const CandWindow &) = delete;
    CandWindow &operator=(const CandWindow &) = delete;

    /* 用 TLResult 刷新内容并显示（count==0 则隐藏）。
     * anchor 光标锚点（屏幕坐标，caret 的左下角）。 */
    void update(const TLResult &r, const RECT &anchor);

    void hide();
    bool visible();

    /* 鼠标折算结果：由 WndProc 分发时调用 —— 指针即"本窗口产生了一次
     * 用户交互，请把 key 当作键事件送引擎"。 */
    void setKeySink(void (*sink)(uint32_t key, void *user), void *user) {
        sink_ = sink;
        sink_user_ = user;
    }

    /* 窗口过程（注册需要 public；内部已按 GWLP_USERDATA 寻址） */
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);

private:
    static CandWindow *self(HWND h);

    void ensureWindow();
    int hitTest(POINT pt) const; /* -1..8：第 N 格（0 起），-1 无（锁内） */
    void emitKey(uint32_t key) const; /* 锁外回调（H3b：防递归死锁） */

    HWND hwnd_;
    bool shown_;
    int cand_count_;
    RECT cells_[10];       /* 每格客户区矩形（命中测试/绘制共用） */
    RECT win_rect_;        /* 本轮实际窗口矩形 */
    RECT anchor_;          /* 本轮锚点（防溢出翻转要用） */

    /* 派发回调（宿主 = TypeliteTSF：把键走正常按键路径） */
    void (*sink_)(uint32_t, void *);
    void *sink_user_;

    mutable CRITICAL_SECTION lock_; /* H3b：TSF 回调跨线程，全状态加锁 */
};

} /* namespace typelite */

#endif /* TYPELITE_TSF_CANDWIN_H */
