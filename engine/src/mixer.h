/*
 * mixer.h —— 混输裁决器（docs/mixed-input.md 规格的实现）
 *
 * 双路径并行 + 优先级裁决：
 *   len 1~4  五笔主导（tier1 五笔精确 / tier2 拼音整词 / tier3 前缀）
 *   len >= 5 拼音接管（第 5 字母触发降级，上限 cfg->max_raw）
 *   z 开头   双轨：可作拼音则拼音，否则反查（候选注释附五笔码）
 *
 * tier 排序（mixed-input.md §4）：层间严格优先；层内 score = norm ×
 * (1 + λ·user_freq)——T-008 已接入用户词典，学习词在层内升序；
 * λ 与各上限由 Config（T-009）提供，用户文件可覆盖。
 */
#ifndef TYPELITE_MIXER_H
#define TYPELITE_MIXER_H

#include "config.h"
#include "dict_store.h"
#include "user_dict.h"

#include <string>
#include <vector>

#include <typelite/im.h>

namespace tl {

class Mixer {
public:
    Mixer(const DictStore *dict, UserDict *user, const Config *cfg)
        : dict_(dict), user_(user), cfg_(cfg) {}

    /* 处理一次按键。false = 直通原样转发；out 一律由 service 层先行覆写。 */
    bool key(uint32_t key, uint32_t mods, TLResult *out);

    const std::string &raw() const { return raw_; }

private:
    struct Cand {
        std::string text;
        std::string comment;
        TLCandidateSource source = TLC_SRC_WUBI;
        TLCandidateMatch  match = TLC_MATCH_EXACT;
        float score = 0.0F;
    };

    void rebuild(TLResult *out); /* 由 raw_ 重算 mode/候选/preedit */
    bool commit_candidate(int idx, TLResult *out, TLAction action);
    void build_wubi_pinyin(TLResult *out); /* len<=4：五笔主导双路合并 */
    void build_pinyin_only(TLResult *out); /* len>=5 或五笔不成立 */
    void build_lookup(TLResult *out);      /* z 前缀反查 */
    void push(const Cand &c, std::vector<Cand> &out) const;
    void apply_user(std::vector<Cand> &tier) const; /* 学习加成 + 层内排序 */

    const DictStore *dict_;
    UserDict *user_;           /* 非常量：commit 时 learn */
    const Config *cfg_;
    std::string raw_;       /* 编码串（LOOKUP 含 z 前缀） */
    int highlight_ = 0;     /* 当前高亮候选下标 */
};

} // namespace tl

#endif /* TYPELITE_MIXER_H */
