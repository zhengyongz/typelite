/*
 * service.cpp —— C ABI 落地（ABI v2.2）
 *
 * 装配：DictStore（数据）+ UserDict（用户词典）+ Config（配置）
 *       + Mixer（混输状态机，规格 docs/mixed-input.md）。
 * 平台层只面对本文件的入口；全部输入逻辑在 engine 内。
 */
#include "config.h"
#include "dict_store.h"
#include "mixer.h"
#include "user_dict.h"

#include <cstring>

#include <typelite/im.h>

namespace {

/* 把 UTF-8 文本切成单字（仅支持 3 字节 CJK 区，与码表数据范围一致） */
bool split_cjk_chars(const char *text, std::vector<std::string> &out)
{
    out.clear();
    if (!text)
        return false;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(text);
    const size_t len = std::strlen(text);
    size_t i = 0;
    while (i < len) {
        if (p[i] < 0x80) /* ASCII（含英文/符号词）暂不参与自造词取码 */
            return false;
        size_t cl = 0;
        if ((p[i] & 0xE0) == 0xC0)
            cl = 2;
        else if ((p[i] & 0xF0) == 0xE0)
            cl = 3;
        else if ((p[i] & 0xF8) == 0xF0)
            cl = 4;
        if (cl == 0 || i + cl > len)
            return false;
        for (size_t k = 1; k < cl; ++k)
            if ((p[i + k] & 0xC0) != 0x80)
                return false;
        out.push_back(std::string(text + i, cl));
        i += cl;
    }
    return !out.empty();
}

/* 五笔词组取码（dict/README.md 四档规则），基于单字全码派生。
 * 全码 = 表内最长码（含末笔识别码位：两根字 3 位如 好=vbg、
 * 三根以上 4 位）——2026-12-15 修正：原 size!=4 断言把两根简码字
 * （好/家/妈/冇/乜…）全拒了，自造词「我们」「唔好」等无法创建；
 * 词组取码取的是全码前 1~2 位，与全码本身位数无关。 */
bool derive_wubi_code(const tl::DictStore &d, const std::vector<std::string> &chars,
                      std::string &code)
{
    const size_t n = chars.size();
    if (n < 2)
        return false;
    std::vector<std::string> full(n);
    for (size_t i = 0; i < n; ++i) {
        if (!d.char_full_code(chars[i], full[i]) || full[i].size() < 2)
            return false; /* 该字无全码（或仅 1 位：数据不全）：不硬造 */
    }
    if (n == 2)
        code = full[0].substr(0, 2) + full[1].substr(0, 2);
    else if (n == 3)
        code = full[0].substr(0, 1) + full[1].substr(0, 1) + full[2].substr(0, 2);
    else
        code = full[0].substr(0, 1) + full[1].substr(0, 1) + full[2].substr(0, 1) +
               full[n - 1].substr(0, 1);
    return code.size() == 4;
}

/* 拼音串派生：逐字取最高频拼音拼接；任一字无拼音则返回空（仅五笔路径可用） */
bool derive_pinyin(const tl::DictStore &d, const std::vector<std::string> &chars,
                   std::string &out)
{
    out.clear();
    for (const std::string &ch : chars) {
        std::string py;
        if (!d.pinyin_of(ch, py))
            return false;
        out += py;
    }
    return !out.empty();
}

} /* namespace */

struct TLService {
    tl::DictStore dict;
    tl::UserDict  user;
    tl::Config    cfg;
    tl::Mixer     mixer;
    char user_dir[512];
    char data_dir[512];

    TLService() : dict(), user(), cfg(), mixer(&dict, &user, &cfg) {}

    void load_all()
    {
        dict.load(data_dir);
        cfg.load(user_dir);
        user.load(user_dir);
        user.register_into(dict); /* 自造词注入 */
    }
};

extern "C" {

TLService *tl_open(const char *user_dir, const char *data_dir)
{
    if (!user_dir || !user_dir[0] || !data_dir || !data_dir[0])
        return nullptr;

    TLService *svc = new TLService();
    strncpy(svc->user_dir, user_dir, sizeof(svc->user_dir) - 1);
    svc->user_dir[sizeof(svc->user_dir) - 1] = '\0';
    strncpy(svc->data_dir, data_dir, sizeof(svc->data_dir) - 1);
    svc->data_dir[sizeof(svc->data_dir) - 1] = '\0';

    /* 数据文件缺失 → 空表模式（可运行、无候选）：冒烟/CI 不依赖大数据；
     * imrepl 与真实使用必须传 dict/ 所在目录。 */
    svc->load_all();
    return svc;
}

void tl_close(TLService *svc)
{
    if (svc)
        svc->user.save(); /* 学习词典落盘 */
    delete svc;
}

bool tl_key(TLService *svc, uint32_t key, uint32_t mods, TLResult *out)
{
    if (!out)
        return false;

    /* 覆写契约（ABI v2 第 6 条）：任何返回路径全量覆写。 */
    memset(out, 0, sizeof(*out));
    out->action = TLA_NOTHING;
    out->mode = TL_MODE_NONE;

    if (!svc)
        return false;

    return svc->mixer.key(key, mods, out);
}

bool tl_reload(TLService *svc)
{
    if (!svc)
        return false;
    svc->load_all(); /* 码表 + 配置 + 用户词典一起热生效 */
    return true;
}

/* ===== 用户词典管理（ABI v2.2 新增） ===== */

bool tl_user_add(TLService *svc, const char *text)
{
    if (!svc || !text || !text[0])
        return false;

    std::vector<std::string> chars;
    if (!split_cjk_chars(text, chars))
        return false;

    tl::CustomWord w;
    w.text = text;
    if (!derive_wubi_code(svc->dict, chars, w.code))
        return false; /* 字不在码表（无全码）：不硬造编码 */
    derive_pinyin(svc->dict, chars, w.pinyin); /* 拼音可选 */

    if (!svc->user.add_custom(w))
        return false;
    svc->user.register_into(svc->dict); /* 立即可查 */
    return true;
}

bool tl_user_delete(TLService *svc, const char *text)
{
    if (!svc || !text)
        return false;
    if (!svc->user.remove_custom(text))
        return false;
    /* 数据索引重建以清除注入（约 0.5s，手动操作可接受） */
    svc->dict.load(svc->data_dir);
    svc->user.register_into(svc->dict);
    return true;
}

bool tl_user_block(TLService *svc, const char *text)
{
    if (!svc || !text)
        return false;
    return svc->user.block(text);
}

} /* extern "C" */
