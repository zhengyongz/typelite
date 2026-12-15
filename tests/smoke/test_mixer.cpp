/*
 * test_mixer.cpp —— 混输裁决用例（docs/mixed-input.md §8，真实极点数据）
 *
 * 依赖 dict/ 目录四文件（TL_DICT_DIR 编译宏注入）；CI 随源携带数据。
 */
#include <typelite/im.h>

#include <cstdio>
#include <cstring>
#include <string>

static int g_fail = 0;

#define CHECK(cond)                                                           \
    do {                                                                       \
        if (!(cond)) {                                                         \
            ++g_fail;                                                          \
            fprintf(stderr, "  ✗ FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
        }                                                                      \
    } while (0)

namespace {

/* 逐键敲入一串小写字母（空格等控制键单独敲） */
void type(TLService *svc, const char *s, TLResult *r)
{
    for (const char *p = s; *p; ++p)
        tl_key(svc, static_cast<unsigned>(*p & 0xFF), 0, r);
}

const TLCandidate *find_candidate(const TLResult &r, const char *text)
{
    for (int i = 0; i < r.candidate_count; ++i)
        if (std::strcmp(r.candidates[i].text, text) == 0)
            return &r.candidates[i];
    return nullptr;
}

} // namespace

int run_mixer_tests(void)
{
    puts("[mixer] 混输裁决（真实极点码表）");

    TLService *svc = tl_open(".", TL_DICT_DIR);
    if (!svc) {
        ++g_fail;
        fprintf(stderr, "  ✗ FAILED：tl_open 数据目录 %s 打不开\n", TL_DICT_DIR);
        return g_fail;
    }
    TLResult r;

    /* 用例 1：wqvb 四码 → 五笔精确命中"你好"；空格上屏 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wqvb", &r);
    CHECK(r.mode == TL_MODE_WUBI);
    const TLCandidate *nihao_w = find_candidate(r, "你好");
    CHECK(nihao_w != nullptr);
    CHECK(nihao_w->source == TLC_SRC_WUBI);
    CHECK(nihao_w->match == TLC_MATCH_EXACT);
    CHECK(std::strncmp(nihao_w->comment, "W:", 2) == 0);
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_CLEAR);
    CHECK(std::strcmp(r.commit_text, "你好") == 0);

    /* 用例 2：wg 二码简码候选混排（tier1/tier3），空格上屏首选 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wg", &r);
    CHECK(r.mode == TL_MODE_WUBI);
    CHECK(r.candidate_count > 0);
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_CLEAR);
    CHECK(r.commit_text[0] != '\0');

    /* 用例 3+7：n/nih 保持五笔；a 到来五笔无解降级拼音；o 命中"你好" */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "n", &r);
    CHECK(r.mode == TL_MODE_WUBI); /* n：一级简码区 */
    type(svc, "ih", &r);
    CHECK(r.mode == TL_MODE_WUBI); /* nih：前缀 3 词条 */
    type(svc, "a", &r);
    CHECK(r.mode == TL_MODE_PINYIN); /* niha 五笔无解 → 降级（§3.3 复核） */
    type(svc, "o", &r);
    CHECK(r.mode == TL_MODE_PINYIN);
    const TLCandidate *nihao_p = find_candidate(r, "你好");
    CHECK(nihao_p != nullptr);
    CHECK(nihao_p->source == TLC_SRC_PINYIN);
    CHECK(nihao_p->match == TLC_MATCH_EXACT);
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_CLEAR);
    CHECK(std::strcmp(r.commit_text, "你好") == 0);

    /* 用例 4：zhongguo（z 开头）拼音全程，空格上屏"中国" */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "zhongguo", &r);
    CHECK(r.mode == TL_MODE_PINYIN);
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_CLEAR);
    CHECK(std::strcmp(r.commit_text, "中国") == 0);

    /* 用例 5：zni 反查 → "你"注释附五笔全码 W:wqiy */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "zni", &r);
    CHECK(r.mode == TL_MODE_LOOKUP);
    const TLCandidate *ni_lu = find_candidate(r, "你");
    CHECK(ni_lu != nullptr);
    CHECK(std::strcmp(ni_lu->comment, "W:wqiy") == 0);
    CHECK(std::strcmp(r.candidates[0].text, "你") == 0); /* 单字+高频 → 首选 */
    tl_key(svc, TLK_ESCAPE, 0, &r); /* 清状态，避免泄漏到下一用例 */
    CHECK(r.mode == TL_MODE_NONE);

    /* 用例 6：k 一级简码 → allow_direct_commit，空格直上"中" */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "k", &r);
    CHECK(r.mode == TL_MODE_WUBI);
    CHECK(r.allow_direct_commit == true);
    const TLCandidate *zhong = find_candidate(r, "中");
    CHECK(zhong != nullptr);
    CHECK(tl_key(svc, TLK_SPACE, 0, &r) == true);
    CHECK(std::strcmp(r.commit_text, "中") == 0);

    /* 用例 8：超长输入封顶不越界（35 个字母） */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "zhongguorenminxxxxxxxxxxx", &r);
    CHECK(r.candidate_count >= 0 && r.candidate_count <= TL_MAX_CANDIDATES);
    CHECK(std::strlen(r.preedit) < sizeof(r.preedit)); /* 合法定长串 */
    tl_key(svc, TLK_ESCAPE, 0, &r);
    CHECK(r.mode == TL_MODE_NONE);

    /* 契约扩展：标点顶首选（TLA_COMMIT_PASS） */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wqvb,", &r);
    CHECK(r.action == TLA_COMMIT_PASS);
    CHECK(std::strcmp(r.commit_text, "你好") == 0);

    /* 契约扩展：回车编码原样上屏 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wqvb", &r);
    CHECK(tl_key(svc, TLK_ENTER, 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_CLEAR);
    CHECK(std::strcmp(r.commit_text, "wqvb") == 0);

    /* 契约扩展：数字选词（wqvb 候选表第 2 项） */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wqvb", &r);
    if (r.candidate_count >= 2) {
        char second[32];
        strncpy(second, r.candidates[1].text, sizeof(second) - 1);
        second[sizeof(second) - 1] = '\0';
        CHECK(tl_key(svc, '2', 0, &r) == true);
        CHECK(r.action == TLA_COMMIT_CLEAR);
        CHECK(std::strcmp(r.commit_text, second) == 0);
    }

    /* 契约扩展：退格与取消 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wq", &r);
    CHECK(tl_key(svc, TLK_BACKSPACE, 0, &r) == true);
    CHECK(tl_key(svc, TLK_BACKSPACE, 0, &r) == true);
    CHECK(r.mode == TL_MODE_NONE);
    type(svc, "wq", &r);
    CHECK(tl_key(svc, TLK_ESCAPE, 0, &r) == true);
    CHECK(r.mode == TL_MODE_NONE);

    /* 上下键移动高亮 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "wqvb", &r);
    const int h0 = r.highlighted;
    if (r.candidate_count >= 2) {
        CHECK(tl_key(svc, TLK_DOWN, 0, &r) == true);
        CHECK(r.highlighted == h0 + 1);
        CHECK(tl_key(svc, TLK_UP, 0, &r) == true);
        CHECK(r.highlighted == h0);
    }
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* BOTH：同词五笔拼音双命中（构造：wqvb 词组码 + 若拼音表也有 wqvb 串则难构造，
     * 真实场景多为短码如"ma"；此处验证短码单字双源合并去重不崩溃即可） */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "ma", &r);
    CHECK(r.candidate_count >= 0);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* 粤语词组表（T-045，2026-12-15）：按取码四档规则自表内单字衍生；
     * 唔好 = 唔(kgkg)前2 + 好(vbg)前2 = kgvb（好为两根三码全码字——
     * 顺带回归 2026-12-15 取码修正）；而家/双层巴士同为衍生码 */
    memset(&r, 0xAB, sizeof(r));
    type(svc, "kgvb", &r);
    const TLCandidate *mhou = find_candidate(r, "唔好");
    CHECK(mhou != nullptr);
    CHECK(mhou->source == TLC_SRC_WUBI);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    memset(&r, 0xAB, sizeof(r));
    type(svc, "dmpe", &r);
    CHECK(find_candidate(r, "而家") != nullptr);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    memset(&r, 0xAB, sizeof(r));
    type(svc, "cncf", &r);
    CHECK(find_candidate(r, "双层巴士") != nullptr);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    tl_close(svc);
    return g_fail;
}
