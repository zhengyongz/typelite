/*
 * imrepl —— TypeLite 引擎终端驱动器（阶段 0 骨架版，ABI v2）
 *
 * 目标形态（阶段 1 完成，T-010）：
 *   raw 终端模式，逐键喂给 tl_key()，实时打印编码区、模式指示、
 *   候选列表（含来源/匹配类型）、上屏动作——等同于一个跑在终端里的
 *   "完整输入法"。
 *
 * 骨架版：按行读入做占位演示，验证构建链路与链接。
 * 退出键用 Ctrl+D（EOF）——不用 q（q 是五笔合法键，R-113）。
 */
#include <typelite/im.h>

#include <cstdio>

int main(int argc, char **argv)
{
    const char *user_dir = argc > 1 ? argv[1] : ".";
    const char *data_dir = argc > 2 ? argv[2] : ".";

    TLService *svc = tl_open(user_dir, data_dir);
    if (!svc) {
        fprintf(stderr, "tl_open(\"%s\", \"%s\") failed\n", user_dir, data_dir);
        return 1;
    }

    fprintf(stderr, "TypeLite imrepl (stub) — 引擎空转存根，Ctrl+D 退出\n");
    char line[256];
    while (fgets(line, sizeof(line), stdin)) {
        if (line[0] == '\n' || line[0] == '\0')
            continue;
        TLResult r;
        if (!tl_key(svc, static_cast<unsigned char>(line[0]), 0, &r)) {
            /* 返回值是单一信号源（R-114）：false = 直通原样转发 */
            printf("[pass-through] %c\n", line[0]);
        } else if (r.action == TLA_COMMIT || r.action == TLA_COMMIT_CLEAR) {
            printf("commit: %s\n", r.commit_text);
        } else {
            printf("[update] preedit=%s\n", r.preedit);
        }
    }

    tl_close(svc);
    return 0;
}
