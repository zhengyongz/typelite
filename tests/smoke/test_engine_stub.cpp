/*
 * test_engine_stub.cpp —— C ABI 契约用例（ABI v2.1，引擎实装后依然有效）
 *
 * 覆盖：参数校验、全路径覆写（含失败路径）、NULL 安全、返回值单一信号源。
 * 本文件使用空表模式（tl_open(".",".")，无 dict 文件）——契约与数据无关。
 */
#include <typelite/im.h>

#include <cstdio>
#include <cstring>

static int g_fail = 0;

#define CHECK(cond)                                                           \
    do {                                                                       \
        if (!(cond)) {                                                         \
            ++g_fail;                                                          \
            fprintf(stderr, "  ✗ FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
        }                                                                      \
    } while (0)

static bool valid_action(TLAction a)
{
    return a == TLA_NOTHING || a == TLA_COMMIT || a == TLA_COMMIT_CLEAR ||
           a == TLA_COMMIT_PASS;
}

static bool valid_mode(TLMode m)
{
    return m == TL_MODE_NONE || m == TL_MODE_WUBI || m == TL_MODE_PINYIN ||
           m == TL_MODE_LOOKUP;
}

int run_engine_stub_tests(void)
{
    puts("[engine] C ABI 契约（空表模式）");

    /* tl_open 拒绝非法参数（user_dir 与 data_dir 缺一不可） */
    CHECK(tl_open(nullptr, nullptr) == nullptr);
    CHECK(tl_open("", "") == nullptr);
    CHECK(tl_open(".", nullptr) == nullptr);
    CHECK(tl_open(nullptr, ".") == nullptr);

    /* 正常开/关（空表模式：目录有效但无数据文件 → 可运行） */
    TLService *svc = tl_open(".", ".");
    CHECK(svc != nullptr);

    /* 契约 A：任何路径全量覆写 —— 脏数据进入 */
    TLResult r;
    memset(&r, 0xAB, sizeof(r));
    const bool handled = tl_key(svc, 'w', 0, &r);
    CHECK(valid_action(r.action)); /* 无论 true/false，action 必为合法枚举 */
    CHECK(valid_mode(r.mode));
    CHECK(r.candidate_count >= 0 && r.candidate_count <= TL_MAX_CANDIDATES);
    CHECK(r.highlighted >= 0 && r.highlighted < TL_MAX_CANDIDATES);
    CHECK(r.commit_text[0] == '\0'); /* 空表：无上屏 */
    /* 空表模式引擎完全让路（inert）：字母直通，out 仍为确定值 */
    CHECK(handled == false);
    CHECK(r.action == TLA_NOTHING);

    /* 契约 B：svc==NULL 失败路径同样全量覆写 */
    memset(&r, 0xAB, sizeof(r));
    CHECK(tl_key(nullptr, 'a', 0, &r) == false);
    CHECK(r.action == TLA_NOTHING);
    CHECK(r.mode == TL_MODE_NONE);
    CHECK(r.candidate_count == 0);
    CHECK(r.commit_text[0] == '\0');
    CHECK(r.preedit[0] == '\0');
    for (int i = 0; i < TL_MAX_CANDIDATES; ++i) {
        CHECK(r.candidates[i].text[0] == '\0');
        CHECK(r.candidates[i].comment[0] == '\0');
    }

    /* 契约 C：out==NULL 安全 */
    CHECK(tl_key(svc, 'a', 0, nullptr) == false);
    CHECK(tl_key(nullptr, 'a', 0, nullptr) == false);

    /* 修饰键组合直通（L2 收敛：直通只由返回值表达） */
    memset(&r, 0xAB, sizeof(r));
    CHECK(tl_key(svc, 'a', TLM_SHIFT, &r) == false);
    CHECK(tl_key(svc, 'a', TLM_CTRL, &r) == false);

    /* 空表模式行为：空闲时控制键直通 */
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == false);
    CHECK(tl_key(svc, TLK_BACKSPACE, 0, &r) == false);
    CHECK(tl_key(svc, TLK_ESCAPE, 0, &r) == false);
    CHECK(tl_key(svc, TLK_ENTER, 0, &r) == false);

    /* NULL 安全 */
    tl_close(nullptr); /* 不得崩溃 */
    CHECK(tl_reload(nullptr) == false);

    tl_close(svc);
    return g_fail;
}
