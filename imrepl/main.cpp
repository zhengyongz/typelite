/*
 * imrepl —— TypeLite 引擎终端驱动器（T-010，raw 交互 + 管道演示双模式）
 *
 * 交互模式（TTY）：termios 原始模式逐键喂 tl_key()，实时显示
 *   [模式] 编码区  候选列表（高亮项反显）；上屏文本即时打印。
 *
 * 管道模式（无 TTY，自动降级）：按字符模拟按键序列，逐步打印
 *   键入→模式/候选→上屏，供脚本化验证与 CI 演示（无 ANSI 转义）。
 *
 * 键映射：字母/符号直传；空格→TLK_SPACE；退格/回车/ESC 映射控制键；
 *         方向键（ESC 序列）→ TLK_UP/DOWN/LEFT/RIGHT。
 * 退出（交互）：Ctrl+D / Ctrl+C（termios 由 atexit 恢复）。
 *
 * 仅 POSIX（Linux/macOS 开发主力机）；Windows 侧不构建本目标。
 * 用法：imrepl [user_dir] [data_dir]   （默认 data_dir=<工作目录>/dict）
 */
#include <typelite/im.h>

#include <cstdio>
#include <cstring>
#include <string>

#include <termios.h>
#include <unistd.h>

static struct termios g_orig;
static bool g_raw = false;
static bool g_interactive = false;

static void restore_tty(void)
{
    if (g_raw) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_orig);
        g_raw = false;
    }
}

static const char *mode_name(TLMode m)
{
    switch (m) {
    case TL_MODE_WUBI:   return "五笔";
    case TL_MODE_PINYIN: return "拼音";
    case TL_MODE_LOOKUP: return "反查";
    default:             return "空闲";
    }
}

/* 交互渲染：状态行 \r 刷新，上屏另起一行 */
static void render_interactive(const TLResult &r, const char *committed)
{
    if (committed[0]) {
        std::printf("\r\033[K%s\n", committed);
    }
    std::fputs("\r\033[K", stdout);
    std::printf("[%s] %s ", mode_name(r.mode), r.preedit);
    for (int i = 0; i < r.candidate_count; ++i) {
        if (i == r.highlighted)
            std::printf("\033[7m%d.%s\033[27m ", i + 1, r.candidates[i].text);
        else
            std::printf("%d.%s ", i + 1, r.candidates[i].text);
    }
    if (r.allow_direct_commit)
        std::fputs("⏎", stdout);
    std::fflush(stdout);
}

/* 管道渲染：纯文本逐步打印 */
static void render_pipe(const TLResult &r, uint32_t key)
{
    std::printf("key=%-4s ", key < 0x100 && key >= 0x20
                              ? std::string(1, static_cast<char>(key)).c_str()
                              : "(ctl)");
    std::printf("mode=%s preedit='%s'", mode_name(r.mode), r.preedit);
    for (int i = 0; i < r.candidate_count; ++i)
        std::printf("%s%d.%s[%s]", i == 0 ? "  cand:" : " ", i + 1,
                    r.candidates[i].text, r.candidates[i].comment);
    if (r.allow_direct_commit)
        std::fputs("  ⏎", stdout);
    if (r.action == TLA_COMMIT || r.action == TLA_COMMIT_CLEAR ||
        r.action == TLA_COMMIT_PASS)
        std::printf("  ==> 上屏「%s」%s", r.commit_text,
                    r.action == TLA_COMMIT_PASS ? "(+本键转发)" : "");
    std::putchar('\n');
}

/* 处理一个"逻辑键"，返回 false 表示应退出 */
static bool pump(TLService *svc, uint32_t key, TLResult *r, std::string &line)
{
    const bool handled = tl_key(svc, key, 0, r);
    if (g_interactive) {
        if (!handled) {
            if (key >= 0x21 && key <= 0x7E) {
                std::printf("\r\033[K");
                if (r->action == TLA_COMMIT_PASS) /* 上屏且转发 */
                    std::printf("%s", r->commit_text);
                std::printf("%c\n", static_cast<char>(key));
                render_interactive(*r, "");
                return true;
            }
            render_interactive(*r, "");
            return true;
        }
        if (r->action == TLA_COMMIT || r->action == TLA_COMMIT_CLEAR ||
            r->action == TLA_COMMIT_PASS)
            render_interactive(*r, r->commit_text);
        else
            render_interactive(*r, "");
        return true;
    }
    /* 管道模式：直通键也打印（体现"转发给应用"） */
    render_pipe(*r, key);
    (void)handled;
    (void)line;
    return true;}

int main(int argc, char **argv)
{
    std::string user_dir = argc > 1 ? argv[1] : ".";
    std::string data_dir;

    if (argc > 2) {
        data_dir = argv[2];
    } else {
        char cwd[512];
        if (getcwd(cwd, sizeof(cwd)))
            data_dir = std::string(cwd) + "/dict";
        else
            data_dir = "dict";
    }

    TLService *svc = tl_open(user_dir.c_str(), data_dir.c_str());
    if (!svc) {
        std::fprintf(stderr, "tl_open(\"%s\", \"%s\") failed\n",
                     user_dir.c_str(), data_dir.c_str());
        return 1;
    }

    g_interactive = isatty(STDIN_FILENO) != 0;
    if (g_interactive) {
        std::atexit(restore_tty);
        if (tcgetattr(STDIN_FILENO, &g_orig) == 0) {
            struct termios raw = g_orig;
            raw.c_lflag &= static_cast<tcflag_t>(~(ECHO | ICANON)); /* 保留 ISIG */
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
            g_raw = true;
        }
        std::fprintf(stderr,
                     "TypeLite imrepl —— Ctrl+D/Ctrl+C 退出；字母输入，"
                     "空格上屏，z 反查\n");
    } else {
        std::fprintf(stderr, "(管道演示模式：逐字符模拟按键)\n");
    }

    TLResult r;
    std::string line;
    tl_key(svc, TLK_NONE, 0, &r);
    pump(svc, TLK_NONE, &r, line); /* 首帧渲染 */

    for (;;) {
        int c = getchar();
        if (c == EOF || c == 0x04) /* Ctrl+D */
            break;

        uint32_t key = TLK_NONE;
        if (c == 0x1B) { /* ESC 序列：方向键 */
            int c2 = getchar();
            int c3 = (c2 == '[') ? getchar() : -1;
            if (c2 == '[' && c3 == 'A') key = TLK_UP;
            else if (c2 == '[' && c3 == 'B') key = TLK_DOWN;
            else if (c2 == '[' && c3 == 'C') key = TLK_RIGHT;
            else if (c2 == '[' && c3 == 'D') key = TLK_LEFT;
            else key = TLK_ESCAPE;
        } else if (c == 0x7F || c == 0x08) {
            key = TLK_BACKSPACE;
        } else if (c == '\n' || c == '\r') {
            key = TLK_ENTER;
        } else if (c == ' ') {
            key = TLK_SPACE;
        } else if (c >= 0x21 && c <= 0x7E) {
            key = static_cast<uint32_t>(c);
        } else if (c == 0x03) { /* Ctrl+C */
            break;
        } else {
            continue; /* 其余控制字符忽略 */
        }
        if (!pump(svc, key, &r, line))
            break;
    }

    if (g_interactive)
        std::printf("\n");
    tl_close(svc);
    return 0;
}
