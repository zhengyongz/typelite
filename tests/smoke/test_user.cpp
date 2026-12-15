/*
 * test_user.cpp —— 用户词典与配置（T-008/T-009，真实数据）
 *
 * 覆盖：上屏学习重排、自造词（五笔码+拼音派生）即时可查与持久化、
 * 删除重建、屏蔽、select_semicolon 配置开关。
 */
#include <typelite/im.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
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

int index_of(const TLResult &r, const char *text)
{
    for (int i = 0; i < r.candidate_count; ++i)
        if (std::strcmp(r.candidates[i].text, text) == 0)
            return i;
    return -1;
}

void write_file(const std::string &path, const std::string &data)
{
    std::FILE *fp = std::fopen(path.c_str(), "wb");
    if (fp) {
        std::fwrite(data.data(), 1, data.size(), fp);
        std::fclose(fp);
    }
}

} /* namespace */

int run_user_tests(void)
{
    puts("[user] 用户词典与配置");

    std::filesystem::remove_all("ut-user");
    std::filesystem::create_directories("ut-user");

    TLService *svc = tl_open("ut-user", TL_DICT_DIR);
    CHECK(svc != nullptr);
    TLResult r;

    /* 1) 上屏学习 → 层内重排：wqvb 候选 你好(20)/您好(10)；
     *    数字选中"您好"一次 → 学习加成使其反超为首选 */
    type(svc, "wqvb", &r);
    const int idx = index_of(r, "您好");
    CHECK(idx >= 1);
    CHECK(tl_key(svc, static_cast<unsigned>('1' + idx), 0, &r) == true);
    CHECK(std::strcmp(r.commit_text, "您好") == 0);
    type(svc, "wqvb", &r);
    CHECK(std::strcmp(r.candidates[0].text, "您好") == 0);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* 2) 自造词：顺蜜（基础词库不存在）→ 五笔码按四档规则派生 +
     *    拼音 shunmi 拼接；注入后拼音路径立即可查 */
    CHECK(tl_user_add(svc, "顺蜜") == true);
    type(svc, "shunmi", &r);
    const TLCandidate *xm = find_candidate(r, "顺蜜");
    CHECK(xm != nullptr);
    CHECK(xm->match == TLC_MATCH_EXACT);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* 2b) 自造词回归（2026-12-15 取码修正）：含两根三码全码字
     *    （好=vbg）的词在修正前被 size!=4 断言拒绝——「好嘢」必须可造 */
    CHECK(tl_user_add(svc, "好嘢") == true);
    CHECK(tl_user_delete(svc, "好嘢") == true);

    /* 3) 屏蔽：您好不再出现于任何候选 */
    CHECK(tl_user_block(svc, "您好") == true);
    type(svc, "wqvb", &r);
    CHECK(find_candidate(r, "您好") == nullptr);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* 4) 删除自造词：索引重建后消失（基础词库词条不受影响） */
    CHECK(tl_user_delete(svc, "顺蜜") == true);
    CHECK(tl_user_delete(svc, "顺蜜") == false); /* 再删不存在 */
    type(svc, "shunmi", &r);
    CHECK(find_candidate(r, "顺蜜") == nullptr);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    tl_close(svc); /* 学习/屏蔽落盘 */

    /* 5) 持久化：重开同一 user 目录，屏蔽仍在、自造词删除仍生效 */
    svc = tl_open("ut-user", TL_DICT_DIR);
    CHECK(svc != nullptr);
    type(svc, "wqvb", &r);
    CHECK(find_candidate(r, "您好") == nullptr);
    type(svc, "shunmi", &r);
    CHECK(find_candidate(r, "顺蜜") == nullptr); /* 删除持久化 */
    tl_close(svc);

    /* 6) 配置：select_semicolon=false → ';' 不再选二候选，转标点顶首选 */
    std::filesystem::remove_all("ut-cfg");
    std::filesystem::create_directories("ut-cfg");
    write_file("ut-cfg/config.json", "{\"select_semicolon\": false}");
    svc = tl_open("ut-cfg", TL_DICT_DIR);
    CHECK(svc != nullptr);
    type(svc, "wqvb", &r);
    CHECK(r.candidate_count >= 2);
    CHECK(tl_key(svc, ';', 0, &r) == true);
    CHECK(r.action == TLA_COMMIT_PASS); /* 走了标点规则而非选二候选 */
    CHECK(std::strcmp(r.commit_text, "你好") == 0);
    tl_key(svc, TLK_ESCAPE, 0, &r);

    /* 7) 配置容错：损坏 JSON → 回默认值（select_semicolon=true 复原） */
    write_file("ut-cfg/config.json", "{bad json");
    CHECK(tl_reload(svc) == true);
    type(svc, "wqvb", &r);
    CHECK(r.candidate_count >= 2);
    CHECK(tl_key(svc, ';', 0, &r) == true); /* 默认开；选二候选 */
    CHECK(r.action == TLA_COMMIT_CLEAR);
    tl_key(svc, TLK_ESCAPE, 0, &r);
    tl_close(svc);

    /* 清理 */
    std::error_code ec;
    std::filesystem::remove_all("ut-user", ec);
    std::filesystem::remove_all("ut-cfg", ec);
    return g_fail;
}
