/*
 * test_engine_stub.cpp —— 阶段 0：接口契约与存根行为（ABI v2）
 * 这些用例在阶段 1 引擎实装后继续有效（契约不随实现变化）。
 *
 * 本文件覆盖审查 R-108 指出的用例缺口：
 * tl_key 在【任何调用路径】之后 out 都必须是确定值（含 svc==NULL）。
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

int run_engine_stub_tests(void)
{
    puts("[engine-stub] 生命周期与输出契约（ABI v2）");

    /* tl_open 拒绝非法参数（user_dir 与 data_dir 缺一不可，R-106） */
    CHECK(tl_open(nullptr, nullptr) == nullptr);
    CHECK(tl_open("", "") == nullptr);
    CHECK(tl_open(".", nullptr) == nullptr);
    CHECK(tl_open(nullptr, ".") == nullptr);

    /* 正常开/关 */
    TLService *svc = tl_open(".", ".");
    CHECK(svc != nullptr);

    /* 契约 A：TLResult 由引擎全量覆写 —— 以脏数据进入验证 */
    TLResult r;
    memset(&r, 0xAB, sizeof(r));
    CHECK(tl_key(svc, 'w', 0, &r) == false); /* 存根：一切按键直通 */
    CHECK(r.action == TLA_NOTHING);
    CHECK(r.mode == TL_MODE_NONE);
    CHECK(r.candidate_count == 0);
    CHECK(r.allow_direct_commit == false);
    CHECK(r.commit_text[0] == '\0');
    CHECK(r.preedit[0] == '\0');

    /* 契约 B（R-108）：svc==NULL 的失败路径同样全量覆写 out */
    memset(&r, 0xAB, sizeof(r));
    CHECK(tl_key(nullptr, 'a', 0, &r) == false);
    CHECK(r.action == TLA_NOTHING);
    CHECK(r.candidate_count == 0);
    CHECK(r.commit_text[0] == '\0');
    CHECK(r.preedit[0] == '\0');
    for (int i = 0; i < TL_MAX_CANDIDATES; ++i) {
        CHECK(r.candidates[i].text[0] == '\0');
        CHECK(r.candidates[i].comment[0] == '\0');
    }

    /* 契约 C：out==NULL 安全（不覆写任何内存，直接返回 false） */
    CHECK(tl_key(svc, 'a', 0, nullptr) == false);
    CHECK(tl_key(nullptr, 'a', 0, nullptr) == false);

    /* NULL 安全 */
    tl_close(nullptr); /* 不得崩溃 */
    CHECK(tl_reload(nullptr) == false);

    tl_close(svc);
    return g_fail;
}
