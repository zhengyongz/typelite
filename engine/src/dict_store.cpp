/*
 * dict_store.cpp —— 数据层实现
 */
#include "dict_store.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tl {

void DictStore::load(const std::string &data_dir)
{
    /* 重入安全：全量重建（tl_reload / tl_user_delete 复用本入口） */
    wubi_.clear();
    pinyin_.clear();
    char_code_.clear();
    pinyin_of_.clear();
    syllables_.clear();

    load_table(data_dir + "/wubi86.chars.tsv", wubi_);
    {
        /* 词组并入同一索引：同 code 合并排序由 normalize 统一处理。
         * 粤语词组表（T-045）同为 code<tab>text<tab>weight 格式，
         * 与基础词组同源合入（编码按取码四档规则自单字全码衍生，
         * 生成器 tools/make_cantonese.py）。 */
        std::map<std::string, std::vector<Entry>> words;
        load_table(data_dir + "/wubi86.words.tsv", words);
        load_table(data_dir + "/cantonese.words.tsv", words);
        for (auto &kv : words) {
            auto &dst = wubi_[kv.first];
            dst.insert(dst.end(), kv.second.begin(), kv.second.end());
        }
    }
    normalize(wubi_);

    /* 单字 → 最长码（反查注释）：normalize 后同码组内按 weight 排，
     * 全码通常是同字最长的那条。 */
    for (const auto &kv : wubi_) {
        const std::string &code = kv.first;
        if (code.size() > 4)
            continue; /* 防御：词组码恒 4、单字 1~4，不会有 >4 */
        for (const Entry &e : kv.second) {
            /* 仅单字（UTF-8 中文单字 3 字节；兼容区亦 3，扩展 B+ 为 4——
             * 本数据源为 GBK 范围，单字皆 3 字节） */
            if (e.text.size() != 3)
                continue;
            auto it = char_code_.find(e.text);
            if (it == char_code_.end() || it->second.size() < code.size())
                char_code_[e.text] = code;
        }
    }

    load_table(data_dir + "/pinyin.dict.tsv", pinyin_);
    normalize(pinyin_);

    /* 单字 → 最高频拼音（自造词拼音派生；多音字取 weight 最大者） */
    {
        std::map<std::string, uint32_t> best; /* text -> weight */
        for (const auto &kv : pinyin_) {
            for (const Entry &e : kv.second) {
                if (e.text.size() != 3)
                    continue;
                auto it = best.find(e.text);
                if (it == best.end() || e.weight > it->second) {
                    best[e.text] = e.weight;
                    pinyin_of_[e.text] = kv.first;
                }
            }
        }
    }

    load_syllables(data_dir + "/syllables.txt", syllables_);
}

void DictStore::load_table(const std::string &path,
                           std::map<std::string, std::vector<Entry>> &m)
{
    std::FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp)
        return; /* 缺文件 → 空表模式（冒烟/CI 容忍） */

    std::string line;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), fp)) {
        line.assign(buf);
        if (line.empty() || line[0] == '#')
            continue;
        /* 去行尾 */
        while (!line.empty() &&
               (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;

        /* 五笔表：编码\t字词\t频度；拼音表：词条\t拼音\t频度 */
        const size_t t1 = line.find('\t');
        if (t1 == std::string::npos)
            continue;
        const size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos)
            continue;

        std::string col0 = line.substr(0, t1);
        std::string col1 = line.substr(t1 + 1, t2 - t1 - 1);
        long w = std::strtol(line.c_str() + t2 + 1, nullptr, 10);
        if (w < 0)
            w = 0;

        /* 五笔 = (code, text)；拼音 = (text, code)。
         * 两种表都在本函数加载，按第一列是否全为码字母区分：
         * 五笔表第一列是编码（键域 a~y 共 25 键，z 不参与），拼音表第一列是中文。 */
        bool first_is_code =
            !col0.empty() && col0.size() <= 4 &&
            col0.find_first_not_of("abcdefghijklmnopqrstuvwxy") ==
                std::string::npos;
        if (col0.size() > 32 || col1.size() > 32)
            continue; /* 契约容量防御 */

        Entry e;
        if (first_is_code) { /* 五笔行：code\ttext */
            e.text = col1;
            m[col0].push_back(e);
            m[col0].back().weight = static_cast<uint32_t>(w);
        } else { /* 拼音行：text\tpinyin */
            e.text = col0;
            e.weight = static_cast<uint32_t>(w);
            m[col1].push_back(e);
        }
    }
    std::fclose(fp);
}

void DictStore::load_syllables(const std::string &path,
                               std::map<std::string, bool> &m)
{
    std::FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp)
        return;
    char buf[64];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string s(buf);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
            s.pop_back();
        if (s.empty() || s[0] == '#')
            continue;
        m[s] = true;
    }
    std::fclose(fp);
}

void DictStore::normalize(std::map<std::string, std::vector<Entry>> &m)
{
    uint32_t wmax = 0;
    for (const auto &kv : m)
        for (const Entry &e : kv.second)
            wmax = std::max(wmax, e.weight);
    const double base = std::log10(static_cast<double>(wmax > 0 ? wmax : 1));
    if (base <= 0.0)
        return;

    for (auto &kv : m) {
        auto &v = kv.second;
        for (Entry &e : v)
            e.norm = static_cast<float>(
                std::log10(static_cast<double>(e.weight > 0 ? e.weight : 1)) /
                base);
        std::stable_sort(v.begin(), v.end(),
                         [](const Entry &a, const Entry &b) {
                             return a.weight > b.weight;
                         });
        /* 同码去重（导入已去重，防御性保留） */
        v.erase(std::unique(v.begin(), v.end(),
                            [](const Entry &a, const Entry &b) {
                                return a.text == b.text;
                            }),
                v.end());
    }
}

const std::vector<Entry> *DictStore::wubi_exact(const std::string &code) const
{
    auto it = wubi_.find(code);
    return it == wubi_.end() ? nullptr : &it->second;
}

bool DictStore::wubi_has_prefix(const std::string &prefix) const
{
    if (prefix.empty())
        return false;
    auto it = wubi_.lower_bound(prefix);
    return it != wubi_.end() &&
           it->first.compare(0, prefix.size(), prefix) == 0;
}

void DictStore::collect_prefix(const std::map<std::string, std::vector<Entry>> &m,
                               const std::string &prefix, size_t limit,
                               std::vector<Entry> &out)
{
    if (prefix.empty() || limit == 0)
        return;
    std::vector<Entry> all;
    for (auto it = m.lower_bound(prefix); it != m.end(); ++it) {
        if (it->first.compare(0, prefix.size(), prefix) != 0)
            break;
        if (it->first == prefix)
            continue; /* 前缀层不含精确层词条 */
        all.insert(all.end(), it->second.begin(), it->second.end());
    }
    std::stable_sort(all.begin(), all.end(), [](const Entry &a, const Entry &b) {
        return a.weight > b.weight;
    });
    /* 前两层可能同码多字，前缀层跨码收集，限量截断 */
    if (all.size() > limit)
        all.resize(limit);
    out.insert(out.end(), all.begin(), all.end());
}

void DictStore::wubi_prefix(const std::string &prefix, size_t limit,
                            std::vector<Entry> &out) const
{
    collect_prefix(wubi_, prefix, limit, out);
}

bool DictStore::char_full_code(const std::string &text,
                               std::string &code) const
{
    auto it = char_code_.find(text);
    if (it == char_code_.end())
        return false;
    code = it->second;
    return true;
}

const std::vector<Entry> *DictStore::pinyin_exact(const std::string &code) const
{
    auto it = pinyin_.find(code);
    return it == pinyin_.end() ? nullptr : &it->second;
}

bool DictStore::pinyin_has_prefix(const std::string &prefix) const
{
    if (prefix.empty())
        return false;
    auto it = pinyin_.lower_bound(prefix);
    return it != pinyin_.end() &&
           it->first.compare(0, prefix.size(), prefix) == 0;
}

void DictStore::pinyin_prefix(const std::string &prefix, size_t limit,
                              std::vector<Entry> &out) const
{
    collect_prefix(pinyin_, prefix, limit, out);
}

bool DictStore::segmentable(const std::string &s) const
{
    std::vector<std::string> seg;
    return segment(s, seg);
}

bool DictStore::segment(const std::string &s, std::vector<std::string> &out) const
{
    out.clear();
    const size_t n = s.size();
    if (n == 0)
        return true;

    /* DP：ok[i] = s[0:i) 可切分；back[i] 记录使 s[j:i) 为音节的 j */
    std::vector<int> ok(n + 1, 0), back(n + 1, -1);
    ok[0] = 1;
    for (size_t i = 1; i <= n; ++i) {
        for (size_t j = i >= 6 ? i - 6 : 0; j < i; ++j) { /* 音节最长 6 */
            if (!ok[j])
                continue;
            if (syllables_.find(s.substr(j, i - j)) != syllables_.end()) {
                ok[i] = 1;
                back[i] = static_cast<int>(j);
                break; /* 取首个即可（贪心短音节在前） */
            }
        }
    }
    if (!ok[n])
        return false;

    /* 回溯生成切分（倒序收集再反转） */
    size_t i = n;
    while (i > 0) {
        size_t j = static_cast<size_t>(back[i]);
        out.push_back(s.substr(j, i - j));
        i = j;
    }
    std::reverse(out.begin(), out.end());
    return true;
}

bool DictStore::pinyin_of(const std::string &ch, std::string &out) const
{
    auto it = pinyin_of_.find(ch);
    if (it == pinyin_of_.end())
        return false;
    out = it->second;
    return true;
}

void DictStore::add_override(const std::string &code, const std::string &text)
{
    std::vector<Entry> &v = wubi_[code];
    for (const Entry &e : v)
        if (e.text == text)
            return; /* 幂等 */
    Entry e;
    e.text = text;
    e.weight = 4000000000u; /* 顶格：前缀收集排序时用户词优先 */
    e.norm = 1.5F;          /* 高于一切表内归一值（表内 top=1.0） */
    v.insert(v.begin(), e);
}

void DictStore::pinyin_override(const std::string &code, const std::string &text)
{
    std::vector<Entry> &v = pinyin_[code];
    for (const Entry &e : v)
        if (e.text == text)
            return; /* 幂等 */
    Entry e;
    e.text = text;
    e.weight = 4000000000u;
    e.norm = 1.5F;
    v.insert(v.begin(), e);
}

} // namespace tl
