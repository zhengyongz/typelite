/*
 * user_dict.h —— 用户词典（T-008）
 *
 * 存储 user/dict.json：上屏学习（learn）、自造词（custom）、屏蔽词（blocked）。
 * - learn：commit 时 count+1，评分公式 score × (1+λ·freq_norm) 生效（§4）
 * - custom：由 ABI tl_user_add 注入，五笔码按取码规则派生、拼音按单字拼接
 * - blocked：候选出现即过滤（tl_user_block）
 *
 * 持久化策略：改动计数满 kFlushEvery 自动落盘 + tl_close 落盘；
 * 文件写入 tmp 后 rename（原子替换）。只读使用不产生文件。
 */
#ifndef TYPELITE_USER_DICT_H
#define TYPELITE_USER_DICT_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace tl {

class DictStore;

struct CustomWord {
    std::string text;
    std::string code;    /* 五笔码（派生） */
    std::string pinyin;  /* 拼音串（可为空 = 无拼音路径） */
};

class UserDict {
public:
    void load(const std::string &dir); /* 读 dict.json，目录记住待 save */
    void save(bool force = false);     /* 有变更才写（force 用于显式保存） */

    /* 上屏学习：count+1；被屏蔽词不学。返回是否入账 */
    bool learn(const std::string &text);
    /* 归一化用户词频 [0,1]（log10(1+c)/log10(1+cmax)），未学过 = 0 */
    double freq_norm(const std::string &text) const;

    bool add_custom(const CustomWord &w);      /* 幂等：已存在返回 true */
    bool remove_custom(const std::string &text); /* 存在并删除返回 true */
    const CustomWord *find_custom(const std::string &text) const;

    bool block(const std::string &text);
    bool is_blocked(const std::string &text) const;

    /* 把自造词注入数据索引（dict 重建/新增后调用；幂等） */
    void register_into(DictStore &dict) const;

    static constexpr size_t kMaxLearn = 4096;   /* 学习表容量（超限淘汰低频） */
    static constexpr size_t kFlushEvery = 32;   /* 每 N 次写入自动落盘 */

private:
    std::string dir_;
    std::map<std::string, uint32_t> learn_;
    std::vector<CustomWord> custom_;
    std::map<std::string, bool> blocked_;
    uint32_t cmax_ = 0;   /* learn 计数最大值（归一分母） */
    size_t dirty_ = 0;
};

} // namespace tl

#endif /* TYPELITE_USER_DICT_H */
