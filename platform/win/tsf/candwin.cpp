#include "candwin.h"

#include <objbase.h>
#include <windowsx.h> /* GET_X_LPARAM / GET_WHEEL_DELTA_WPARAM */

#include "typelite/im.h"

namespace typelite {

/* ---------- 视觉常量（px，96 DPI 基准） ---------- */
static const int kCellHPad = 10;   /* 格内左右留白 */
static const int kCellVPad = 7;    /* 格内上下留白 */
static const int kCellGap = 4;     /* 格间距 */
static const int kWinVPad = 5;     /* 窗口上下留白 */
static const int kWinHPad = 5;     /* 窗口左右留白 */
static const int kIndexGap = 6;    /* 序号与词文间距 */
static const int kCommentGap = 6;  /* 词文与注释间距 */

/* ---------- 窗口类 ---------- */
static const wchar_t kClassName[] = L"TypeLiteCandidateWnd";
static bool class_registered = false;

/* 本 DLL 数据段内锚点：GetModuleHandleEx 定位 DLL 自身模块用（T-030e
 * H3a：原 GetModuleHandleW(NULL) 拿到的是宿主 EXE——窗口类注册在
 * 宿主名下，DLL 卸载后 WndProc 指向已释放代码段 = 崩溃源） */
static volatile DWORD g_module_anchor_candwin = 0;

static void registerClass(HINSTANCE inst) {
    if (class_registered)
        return;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = CandWindow::wndProc; /* 静态入口；self() 取 this */
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL; /* 自绘全覆盖 */
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
    class_registered = true;
}

/* ---------- 构造/析构 ---------- */

CandWindow::CandWindow()
    : hwnd_(NULL), shown_(false), cand_count_(0), sink_(NULL),
      sink_user_(NULL) {
    memset(cells_, 0, sizeof(cells_));
    memset(&win_rect_, 0, sizeof(win_rect_));
    memset(&anchor_, 0, sizeof(anchor_));
    InitializeCriticalSection(&lock_);
}

CandWindow::~CandWindow() {
    hide();
    /* 析构时无并发消息可到（同线程），锁外销毁安全；先清 USERDATA
     * 防 WndProc 尾巴期拿到悬空 this */
    if (hwnd_ != NULL) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
        hwnd_ = NULL;
    }
    DeleteCriticalSection(&lock_);
}

/* WndProc 是静态成员——GWLP_USERDATA 挂 this（CreateWindow 后立刻
 * 绑定；绑定前的少量消息走 DefWindowProc）。 */
CandWindow *CandWindow::self(HWND h) {
    return (CandWindow *)GetWindowLongPtrW(h, GWLP_USERDATA);
}

LRESULT CALLBACK CandWindow::wndProc(HWND h, UINT msg, WPARAM wp,
                                     LPARAM lp) {
    CandWindow *w = self(h);
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        /* 正常路径 update() 已整体自绘并 UpdateWindow；此处仅确证
         * 无效区域，避免系统残留 */
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (w != NULL) {
            POINT pt;
            pt.x = GET_X_LPARAM(lp);
            pt.y = GET_Y_LPARAM(lp);
            int n = w->hitTest(pt);
            if (n >= 0 && n < 9) { /* 数字选词：模拟数字键 1..9 */
                w->emitKey((uint32_t)('1' + n));
            }
        }
        return 0; /* 点空白处吞掉：不透传、不抢焦 */
    case WM_MOUSEWHEEL:
        if (w != NULL) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (delta > 0)
                w->emitKey(TLK_PAGE_UP);
            else if (delta < 0)
                w->emitKey(TLK_PAGE_DOWN);
        }
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursor(NULL, IDC_ARROW));
        return TRUE;
    default:
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void CandWindow::ensureWindow() {
    if (hwnd_ != NULL)
        return;
    /* T-030e H3a：取 DLL 自身模块（原 GetModuleHandleW(NULL) 是宿主
     * EXE；窗口类必须注册在 DLL 名下，DllCanUnloadNow 后类与
     * WndProc 同生命周期） */
    HMODULE hmod = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&g_module_anchor_candwin, &hmod))
        return;
    HINSTANCE inst = (HINSTANCE)hmod;
    registerClass(inst);
    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClassName,
        L"TypeLite", WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT, 100, 40, NULL,
        NULL, inst, NULL);
    if (hwnd_ != NULL)
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, (LONG_PTR)this);
}

int CandWindow::hitTest(POINT pt) const {
    /* H3b：消息泵线程与 TSF 回调线程可能交错 update()——锁内取快照；
     * 锁释放后 emitKey 在锁外（防递归死锁） */
    EnterCriticalSection(&lock_);
    int hit = -1;
    for (int i = 0; i < cand_count_ && i < 10; ++i) {
        if (PtInRect(&cells_[i], pt)) {
            hit = i;
            break;
        }
    }
    LeaveCriticalSection(&lock_);
    return hit;
}

void CandWindow::emitKey(uint32_t key) const {
    /* H3b：锁外回调宿主（mouseKeyTrampoline 会再进按键路径→可能再
     * 调 update()/hide()，持锁回调 = 递归死锁） */
    if (sink_ != NULL)
        sink_(key, sink_user_);
}

/* ---------- 绘制辅助 ---------- */

/* UTF-8 → UTF-16（引擎 ABI 契约） */
static int toWide(const char *s, wchar_t *out, int cch) {
    if (s == NULL || s[0] == '\0') {
        if (cch > 0)
            out[0] = L'\0';
        return 0;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cch);
    return (n > 0) ? n - 1 : 0;
}

/* 字体资源（每轮建/销；省事且无泄漏——将来高频可缓存全局） */
struct PaintFont {
    HFONT text;    /* 词文 */
    HFONT comment; /* 注释 */
    HFONT stock;   /* 进入时的 stock 字体（还原用） */
};

static void paintFontInit(HDC dc, PaintFont *pf) {
    pf->stock = (HFONT)SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -16;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, LF_FACESIZE, L"Microsoft YaHei UI");
    pf->text = CreateFontIndirectW(&lf);
    lf.lfHeight = -12;
    pf->comment = CreateFontIndirectW(&lf);
    SelectObject(dc, pf->text);
}

static void paintFontFree(HDC dc, PaintFont *pf) {
    SelectObject(dc, pf->comment); /* 先摘两个自建字体（若被选中的是 text，换走）*/
    SelectObject(dc, pf->stock);
    DeleteObject(pf->text);
    DeleteObject(pf->comment);
}

/* ---------- 显示主流程 ---------- */

void CandWindow::update(const TLResult &r, const RECT &anchor) {
    if (r.candidate_count <= 0) {
        hide();
        return;
    }
    /* H3b：TSF 回调跨线程可达本函数，全程持锁；锁内无宿主回调 */
    EnterCriticalSection(&lock_);
    ensureWindow();
    if (hwnd_ == NULL) {
        LeaveCriticalSection(&lock_);
        return;
    }

    cand_count_ = r.candidate_count > 10 ? 10 : r.candidate_count;
    anchor_ = anchor;

    /* --- 测量（内存 DC）：格宽与行高 --- */
    HDC screen = GetDC(hwnd_);
    HDC meas = CreateCompatibleDC(screen);
    PaintFont pf;
    paintFontInit(meas, &pf);

    wchar_t text[40], comment[40];
    int x = kWinHPad;
    int rowH = 16;
    for (int i = 0; i < cand_count_; ++i) {
        const TLCandidate &c = r.candidates[i];
        const int tlen = toWide(c.text, text, 40);
        const int clen = c.comment[0] != '\0' ? toWide(c.comment, comment, 40)
                                              : 0;

        wchar_t idx[2] = {(wchar_t)(L'1' + i), 0};
        SIZE szIdx, szText, szCmt = {0, 0};
        GetTextExtentPoint32W(meas, idx, 1, &szIdx);
        GetTextExtentPoint32W(meas, text, tlen, &szText);
        if (clen > 0) {
            SelectObject(meas, pf.comment);
            GetTextExtentPoint32W(meas, comment, clen, &szCmt);
            SelectObject(meas, pf.text);
        }
        if (szText.cy > rowH)
            rowH = szText.cy;

        const int cellW = kCellHPad * 2 + szIdx.cx + kIndexGap + szText.cx +
                          (clen > 0 ? kCommentGap + szCmt.cx : 0);
        cells_[i].left = x;
        cells_[i].top = kWinVPad;
        cells_[i].right = x + cellW;
        cells_[i].bottom = kWinVPad + rowH + kCellVPad * 2;
        x = cells_[i].right + kCellGap;
    }
    const int totalW = x - kCellGap + kWinHPad;
    const int totalH = rowH + kCellVPad * 2 + kWinVPad * 2;
    paintFontFree(meas, &pf);
    DeleteDC(meas);

    /* --- 定位：锚点下方优先，工作区防溢出翻转 --- */
    HMONITOR mon = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    const RECT &wa = mi.rcWork; /* 工作区：避开任务栏 */

    int px = anchor.left;
    int py = anchor.bottom + 2;
    if (px < wa.left)
        px = wa.left;
    if (px + totalW > wa.right)
        px = wa.right - totalW; /* 右溢出 → 左收 */
    if (py + totalH > wa.bottom)
        py = anchor.top - totalH - 2; /* 下溢出 → 翻到锚点上方 */
    if (py < wa.top)
        py = wa.top;

    win_rect_ = {px, py, px + totalW, py + totalH};
    SetWindowPos(hwnd_, HWND_TOPMOST, px, py, totalW, totalH,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    shown_ = true;

    /* --- 绘制（双缓冲：内存位图一次成型 → BitBlt） --- */
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, totalW, totalH);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    RECT full = {0, 0, totalW, totalH};
    FillRect(mem, &full, (HBRUSH)GetStockObject(WHITE_BRUSH));

    paintFontInit(mem, &pf);
    SetBkMode(mem, TRANSPARENT);

    for (int i = 0; i < cand_count_; ++i) {
        const TLCandidate &c = r.candidates[i];
        const int tlen = toWide(c.text, text, 40);
        const int clen = c.comment[0] != '\0' ? toWide(c.comment, comment, 40)
                                              : 0;
        RECT cell = cells_[i]; /* 客户坐标系：测量与命中测试一致 */

        /* 高亮格：浅绿底（当前空格将上屏项） */
        if (i == r.highlighted) {
            RECT hl = cell;
            InflateRect(&hl, 2, 2);
            HBRUSH bg = CreateSolidBrush(RGB(230, 240, 230));
            FillRect(mem, &hl, bg);
            DeleteObject(bg);
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(90, 130, 100));
            HGDIOBJ oldPen = SelectObject(mem, pen);
            Rectangle(mem, cell.left, cell.top, cell.right, cell.bottom);
            SelectObject(mem, oldPen);
            DeleteObject(pen);
        } else {
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(200, 202, 200));
            HGDIOBJ oldPen = SelectObject(mem, pen);
            Rectangle(mem, cell.left, cell.top, cell.right, cell.bottom);
            SelectObject(mem, oldPen);
            DeleteObject(pen);
        }

        int tx = cell.left + kCellHPad;
        int ty = cell.top + kCellVPad;
        wchar_t idx[2] = {(wchar_t)(L'1' + i), 0};
        SIZE szIdx;
        GetTextExtentPoint32W(mem, idx, 1, &szIdx);

        SelectObject(mem, pf.comment);
        SetTextColor(mem, RGB(110, 120, 110));
        TextOutW(mem, tx, ty + 2, idx, 1);
        tx += szIdx.cx + kIndexGap;

        SelectObject(mem, pf.text);
        SetTextColor(mem, RGB(24, 24, 24));
        TextOutW(mem, tx, ty, text, tlen);

        if (clen > 0) {
            SIZE szText, szCmt;
            GetTextExtentPoint32W(mem, text, tlen, &szText);
            GetTextExtentPoint32W(mem, comment, clen, &szCmt);
            tx += szText.cx + kCommentGap;
            SelectObject(mem, pf.comment);
            SetTextColor(mem, RGB(150, 150, 150));
            TextOutW(mem, tx, ty + 4, comment, clen);
        }
    }
    paintFontFree(mem, &pf);

    BitBlt(screen, 0, 0, totalW, totalH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd_, screen);
    LeaveCriticalSection(&lock_);
}

void CandWindow::hide() {
    EnterCriticalSection(&lock_);
    if (hwnd_ != NULL && shown_) {
        ShowWindow(hwnd_, SW_HIDE);
        shown_ = false;
    }
    cand_count_ = 0;
    LeaveCriticalSection(&lock_);
}

bool CandWindow::visible() {
    EnterCriticalSection(&lock_);
    bool v = hwnd_ != NULL && shown_;
    LeaveCriticalSection(&lock_);
    return v;
}

} /* namespace typelite */
