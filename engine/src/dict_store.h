/*
 * dict_store.h —— 数据层加载与查询（T-002/T-003 数据的消费方）
 *
 * 设计要点：
 * - 四个 TSV/音节文件按 dict/README.md 契约加载；文件缺失 → 空表模式
 *   （可运行、无候选），冒烟/CI 不依赖大数据文件。
 * - 五笔单字与词组合并一张 code 索引（真实输入法单字词组同列候选）。
 * - 频度归一（dict/README.md「频度语义」）：freq_norm = log10(w)/log10(w_max)，
 *   表内 top-1 = 1.0；两表各自归一后天然同量纲（锚点规则）。
 * - std::map 有序：前缀查询走 lower_bound 范围扫描。
 */
#ifndef TYPELITE_DICT_STORE_H
#define TYPELITE_DICT_STORE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace tl {

struct Entry {
    std::string text;
    uint32_t    weight = 0;  // 原始 weight（TSV 存值）
    float       norm = 0.0F; // log10 归一 [0,1]
};

class DictStore {
public:
    /* 加载 data_dir 下四文件；不抛异常，缺文件 → 对应空表。 */
    void load(const std::string &data_dir);

    /* ---- 五笔（单字+词组合并索引） ---- */
    const std::vector<Entry> *wubi_exact(const std::string &code) const;
    bool wubi_has_prefix(const std::string &prefix) const;
    void wubi_prefix(const std::string &prefix, size_t limit,
                     std::vector<Entry> &out) const; /* 按 weight 降序，限量 */
    bool char_full_code(const std::string &text, std::string &code) const;

    /* ---- 拼音（key = 无空格音节串） ---- */
    const std::vector<Entry> *pinyin_exact(const std::string &code) const;
    bool pinyin_has_prefix(const std::string &prefix) const;
    void pinyin_prefix(const std::string &prefix, size_t limit,
                       std::vector<Entry> &out) const;
    bool pinyin_of(const std::string &ch, std::string &out) const; /* 单字→最高频拼音 */

    /* ---- 用户自造词注入（load 会重建索引，注入需重调；幂等） ---- */
    void add_override(const std::string &code, const std::string &text);    /* 五笔 */
    void pinyin_override(const std::string &code, const std::string &text); /* 拼音 */

    /* ---- 音节 ---- */
    bool segmentable(const std::string &s) const;          /* 整串可完全切分 */
    bool segment(const std::string &s,                     /* 一个可行切分 */
                 std::vector<std::string> &out) const;

    bool empty() const { return wubi_.empty() && pinyin_.empty(); }

private:
    static void load_table(const std::string &path,
                           std::map<std::string, std::vector<Entry>> &m);
    static void load_syllables(const std::string &path,
                               std::map<std::string, bool> &m);
    static void normalize(std::map<std::string, std::vector<Entry>> &m);
    static void collect_prefix(const std::map<std::string, std::vector<Entry>> &m,
                               const std::string &prefix, size_t limit,
                               std::vector<Entry> &out);

    std::map<std::string, std::vector<Entry>> wubi_;   // code -> 词条
    std::map<std::string, std::vector<Entry>> pinyin_; // 拼音串 -> 词条
    std::map<std::string, std::string> char_code_;     // 单字 -> 最长码（反查注释）
    std::map<std::string, std::string> pinyin_of_;     // 单字 -> 最高频拼音（自造词派生）
    std::map<std::string, bool> syllables_;
};

} // namespace tl

#endif /* TYPELITE_DICT_STORE_H */
