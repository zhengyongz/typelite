/*
 * mixer.cpp —— 混输裁决实现（规格：docs/mixed-input.md）
 *
 * "A fifth letter is refused unless mixed input found that the table
 *  cannot answer the code in hand, so `nihao` can be finished while a
 *  fluent wubi typist sees no change."  —— msime-engine
 * 本实现取其变体：第 5 字母直接触发拼音降级（D-011 拍板，混输优先）。
 */
#include "mixer.h"

#include <algorithm>
#include <cstring>

namespace tl {

/* ---------- 候选收集 ---------- */

void Mixer::push(const Cand &c, std::vector<Cand> &out) const
{
    /* 屏蔽词过滤（T-008 删词/屏蔽） */
    if (user_->is_blocked(c.text))
        return;
    /* 同 text 去重：保留先入者（tier 更高者先收集） */
    for (const Cand &e : out)
        if (e.text == c.text)
            return;
    out.push_back(c);
}

void Mixer::apply_user(std::vector<Cand> &tier) const
{
    /* 学习加成（mixed-input §4）：score × (1 + λ·user_freq)，层内降序 */
    const float lambda = static_cast<float>(cfg_->user_lambda);
    for (Cand &c : tier)
        c.score *= static_cast<float>(1.0 +
                     static_cast<double>(lambda) * user_->freq_norm(c.text));
    std::stable_sort(tier.begin(), tier.end(),
                     [](const Cand &a, const Cand &b) { return a.score > b.score; });
}

void Mixer::build_wubi_pinyin(TLResult *out)
{
    /* len 1~4 且五笔前缀成立：五笔主导，双路合并 */

    /* tier 1：五笔精确 */
    std::vector<Cand> t1, t2, t3;
    const std::vector<Entry> *we = dict_->wubi_exact(raw_);
    const bool has_exact = we != nullptr;
    if (we) {
        const bool short_code = raw_.size() < 4; /* 简码标记（含一级简码） */
        for (const Entry &e : *we) {
            Cand c;
            c.text = e.text;
            c.comment = (short_code ? "W简:" : "W:") + raw_;
            c.source = TLC_SRC_WUBI;
            c.match = TLC_MATCH_EXACT;
            c.score = e.norm; /* 学习加成由 apply_user 统一乘入 */
            push(c, t1);
        }
    }

    /* tier 2：拼音整词精确（单字附五笔全码，与 PINYIN 模式口径一致） */
    const std::vector<Entry> *pe = dict_->pinyin_exact(raw_);
    if (pe) {
        for (const Entry &e : *pe) {
            Cand c;
            c.text = e.text;
            std::string code;
            if (e.text.size() == 3 && dict_->char_full_code(e.text, code))
                c.comment = "W:" + code;
            else
                c.comment = "P:" + raw_;
            c.source = TLC_SRC_PINYIN;
            c.match = TLC_MATCH_EXACT;
            c.score = e.norm;
            push(c, t2);
        }
    }

    /* tier 3：前缀（五笔 + 拼音，各限量；限额可配） */
    std::vector<Entry> wpre, ppre;
    dict_->wubi_prefix(raw_, static_cast<size_t>(cfg_->wubi_prefix_n), wpre);
    dict_->pinyin_prefix(raw_, static_cast<size_t>(cfg_->pinyin_prefix_n), ppre);
    for (const Entry &e : wpre) {
        Cand c;
        c.text = e.text;
        c.comment = "W:" + raw_ + "…";
        c.source = TLC_SRC_WUBI;
        c.match = TLC_MATCH_PREFIX;
        c.score = e.norm * 0.5F;
        push(c, t3);
    }
    for (const Entry &e : ppre) {
        Cand c;
        c.text = e.text;
        c.comment = "P:" + raw_ + "…";
        c.source = TLC_SRC_PINYIN;
        c.match = TLC_MATCH_PREFIX;
        c.score = e.norm * 0.5F;
        push(c, t3);
    }
    /* 各层内：学习加成 + score 降序 */
    apply_user(t1);
    apply_user(t2);
    apply_user(t3);

    /* 组装：tier1 → tier2 → tier3，BOTH 标记 */
    std::vector<Cand> all;
    all.reserve(t1.size() + t2.size() + t3.size());
    for (const Cand &c : t1)
        all.push_back(c);
    for (const Cand &c : t2) {
        Cand m = c;
        bool in_wubi = false;
        for (const Cand &w : t1)
            if (w.text == m.text)
                in_wubi = true;
        if (in_wubi) {
            /* 同词两路命中：升级为 BOTH，保留五笔 comment（五笔码更有用） */
            for (Cand &w : all)
                if (w.text == m.text)
                    w.source = TLC_SRC_BOTH;
        } else {
            all.push_back(m);
        }
    }
    for (const Cand &c : t3)
        push(c, all);

    /* 填充 */
    int n = 0;
    for (const Cand &c : all) {
        if (n >= TL_MAX_CANDIDATES)
            break;
        TLCandidate &dst = out->candidates[n];
        std::strncpy(dst.text, c.text.c_str(), sizeof(dst.text) - 1);
        dst.text[sizeof(dst.text) - 1] = '\0';
        std::strncpy(dst.comment, c.comment.c_str(), sizeof(dst.comment) - 1);
        dst.comment[sizeof(dst.comment) - 1] = '\0';
        dst.source = c.source;
        dst.match = c.match;
        ++n;
    }
    out->candidate_count = n;

    out->mode = TL_MODE_WUBI;
    /* 长码注释带空格切分展示（可整切时） */
    std::strncpy(out->preedit, raw_.c_str(), sizeof(out->preedit) - 1);
    out->preedit[sizeof(out->preedit) - 1] = '\0';

    /* tier0：空格直上屏提示（一级简码 / 四码有精确命中；不要求唯一——
     * 唯一与否只影响"自动上屏"，阶段 1 一律不自动上屏，见 mixed-input §6） */
    if (has_exact && !t1.empty() &&
        (raw_.size() == 1 || raw_.size() == 4))
        out->allow_direct_commit = true;
}

void Mixer::build_pinyin_only(TLResult *out)
{
    /* len >= 5 混输延长，或五笔不成立，或 z 开头且可作拼音解释 */
    out->mode = TL_MODE_PINYIN;

    std::vector<Cand> t_ex, t_pre;
    const std::vector<Entry> *pe = dict_->pinyin_exact(raw_);
    if (pe) {
        for (const Entry &e : *pe) {
            Cand c;
            c.text = e.text;
            /* 单字一律附五笔全码（拼音路径顺带学五笔，服务“忘码”场景） */
            std::string code;
            if (e.text.size() == 3 && dict_->char_full_code(e.text, code))
                c.comment = "W:" + code;
            else
                c.comment = "P:" + raw_;
            c.source = TLC_SRC_PINYIN;
            c.match = TLC_MATCH_EXACT;
            c.score = e.norm;
            push(c, t_ex);
        }
    }
    std::vector<Entry> ppre;
    dict_->pinyin_prefix(raw_, static_cast<size_t>(cfg_->pinyin_prefix_n), ppre);
    for (const Entry &e : ppre) {
        Cand c;
        c.text = e.text;
        std::string code;
        if (e.text.size() == 3 && dict_->char_full_code(e.text, code))
            c.comment = "W:" + code;
        else
            c.comment = "P:" + raw_ + "…";
        c.source = TLC_SRC_PINYIN;
        c.match = TLC_MATCH_PREFIX;
        c.score = e.norm * 0.5F;
        push(c, t_pre);
    }
    /* 层内：学习加成 + 降序；精确层在前（前缀层不越层） */
    apply_user(t_ex);
    apply_user(t_pre);
    std::vector<Cand> all;
    all.reserve(t_ex.size() + t_pre.size());
    for (const Cand &c : t_ex)
        all.push_back(c);
    for (const Cand &c : t_pre)
        all.push_back(c);

    int n = 0;
    for (const Cand &c : all) {
        if (n >= TL_MAX_CANDIDATES)
            break;
        TLCandidate &dst = out->candidates[n];
        std::strncpy(dst.text, c.text.c_str(), sizeof(dst.text) - 1);
        dst.text[sizeof(dst.text) - 1] = '\0';
        std::strncpy(dst.comment, c.comment.c_str(), sizeof(dst.comment) - 1);
        dst.comment[sizeof(dst.comment) - 1] = '\0';
        dst.source = c.source;
        dst.match = c.match;
        ++n;
    }
    out->candidate_count = n;

    /* preedit：可整切则音节间空格展示，否则原样 */
    std::vector<std::string> seg;
    std::string display;
    if (dict_->segment(raw_, seg)) {
        for (size_t i = 0; i < seg.size(); ++i) {
            if (i)
                display += ' ';
            display += seg[i];
        }
    } else {
        display = raw_;
    }
    std::strncpy(out->preedit, display.c_str(), sizeof(out->preedit) - 1);
    out->preedit[sizeof(out->preedit) - 1] = '\0';

    if (pe && all.size() == 1 && raw_.size() >= 5)
        out->allow_direct_commit = false; /* 拼音长串整词唯一也不自动上屏，
                                             统一由空格确认 */
}

void Mixer::build_lookup(TLResult *out)
{
    /* z 前缀反查：body 按拼音查单字/词，候选注释附五笔全码 */
    out->mode = TL_MODE_LOOKUP;
    const std::string body = raw_.substr(1);

    if (body.empty()) {
        std::snprintf(out->preedit, sizeof(out->preedit), "z");
        return;
    }

    std::vector<Cand> t_ex, t_pre;
    const std::vector<Entry> *pe = dict_->pinyin_exact(body);
    if (pe) {
        for (const Entry &e : *pe) {
            Cand c;
            c.text = e.text;
            /* 单字附五笔全码（W:）；词组反查阶段 1 不附码（backlog） */
            std::string code;
            if (e.text.size() == 3 && dict_->char_full_code(e.text, code))
                c.comment = "W:" + code;
            else
                c.comment = "P:" + body;
            c.source = TLC_SRC_PINYIN;
            c.match = TLC_MATCH_EXACT;
            c.score = e.norm;
            if (e.text.size() == 3) /* 反查以单字为主，词组垫后 */
                c.score += 1.0F;
            push(c, t_ex);
        }
    } else {
        /* 未输完整：前缀候选提示 */
        std::vector<Entry> ppre;
        dict_->pinyin_prefix(body, static_cast<size_t>(cfg_->pinyin_prefix_n), ppre);
        for (const Entry &e : ppre) {
            Cand c;
            c.text = e.text;
            std::string code;
            if (e.text.size() == 3 && dict_->char_full_code(e.text, code))
                c.comment = "W:" + code;
            else
                c.comment = "P:" + body + "…";
            c.source = TLC_SRC_PINYIN;
            c.match = TLC_MATCH_PREFIX;
            c.score = e.norm * 0.5F;
            if (e.text.size() == 3)
                c.score += 1.0F;
            push(c, t_pre);
        }
    }
    apply_user(t_ex);
    apply_user(t_pre);
    std::vector<Cand> all;
    all.reserve(t_ex.size() + t_pre.size());
    for (const Cand &c : t_ex)
        all.push_back(c);
    for (const Cand &c : t_pre)
        all.push_back(c);

    int n = 0;
    for (const Cand &c : all) {
        if (n >= TL_MAX_CANDIDATES)
            break;
        TLCandidate &dst = out->candidates[n];
        std::strncpy(dst.text, c.text.c_str(), sizeof(dst.text) - 1);
        dst.text[sizeof(dst.text) - 1] = '\0';
        std::strncpy(dst.comment, c.comment.c_str(), sizeof(dst.comment) - 1);
        dst.comment[sizeof(dst.comment) - 1] = '\0';
        dst.source = c.source;
        dst.match = c.match;
        ++n;
    }
    out->candidate_count = n;

    std::vector<std::string> seg;
    std::string display = "z";
    if (dict_->segment(body, seg)) {
        for (const std::string &s : seg) {
            display += ' ';
            display += s;
        }
    } else if (!body.empty()) {
        display += ' ';
        display += body;
    }
    std::strncpy(out->preedit, display.c_str(), sizeof(out->preedit) - 1);
    out->preedit[sizeof(out->preedit) - 1] = '\0';
}

/* ---------- 重建与按键 ---------- */

void Mixer::rebuild(TLResult *out)
{
    out->action = TLA_NOTHING;
    out->mode = TL_MODE_NONE;
    out->allow_direct_commit = false;

    if (raw_.empty()) {
        out->candidate_count = 0;
        out->highlighted = 0;
        out->preedit[0] = '\0';
        highlight_ = 0;
        return;
    }

    if (raw_[0] == 'z' && !dict_->pinyin_has_prefix(raw_) &&
        !dict_->segmentable(raw_)) {
        /* z 双轨（mixed-input.md §5）：z 开头且整串不能作拼音解释
         * （丢 z 后可查）→ 反查；否则 z 是拼音一部分，走正常拼音。 */
        build_lookup(out);
    } else if (raw_.size() <= 4 && dict_->wubi_has_prefix(raw_)) {
        build_wubi_pinyin(out);
    } else {
        build_pinyin_only(out);
    }

    /* 高亮钳制（候选数变化时保持可见） */
    if (out->candidate_count == 0)
        highlight_ = 0;
    else if (highlight_ >= out->candidate_count)
        highlight_ = out->candidate_count - 1;
    out->highlighted = highlight_;
}

bool Mixer::commit_candidate(int idx, TLResult *out, TLAction action)
{
    if (idx < 0 || idx >= out->candidate_count)
        return false;
    const TLCandidate &c = out->candidates[idx];
    std::strncpy(out->commit_text, c.text, sizeof(out->commit_text) - 1);
    out->commit_text[sizeof(out->commit_text) - 1] = '\0';
    out->action = action;
    user_->learn(c.text); /* 词频自学习（T-008；被屏蔽词不入账） */
    raw_.clear();
    highlight_ = 0;
    out->candidate_count = 0;
    out->highlighted = 0;
    out->preedit[0] = '\0';
    out->mode = TL_MODE_NONE;
    out->allow_direct_commit = false;
    return true;
}

bool Mixer::key(uint32_t key, uint32_t mods, TLResult *out)
{
    /* 修饰键组合一律直通（大写英文、快捷键等；中英切换属平台层职责） */
    if (mods & (TLM_SHIFT | TLM_CTRL | TLM_ALT))
        return false;

    /* 空表模式：数据未加载 → 引擎完全让路（打字不受阻，字母直通） */
    if (dict_->empty())
        return false;

    /* 字母：追加编码（超过上限吞掉；上限可配） */
    if (key >= 'a' && key <= 'z') {
        if (raw_.size() < cfg_->max_raw)
            raw_.push_back(static_cast<char>(key));
        rebuild(out);
        return true; /* even if swallowed at cap: 编码串封顶不越界 */
    }

    /* 数字选词：1~9 且候选存在 */
    if (key >= '1' && key <= '9') {
        if (out->candidate_count == 0 && raw_.empty())
            return false;
        rebuild(out); /* 确保 candidates 是当前 raw 的最新值 */
        const int idx = static_cast<int>(key - '1');
        if (idx < out->candidate_count) {
            commit_candidate(idx, out, TLA_COMMIT_CLEAR);
            return true;
        }
        return false; /* 无对应候选：数字直通 */
    }

    /* 空格：上屏当前高亮候选 */
    if (key == TLK_SPACE) {
        if (raw_.empty())
            return false; /* 空闲时空格直通应用（英文空格） */
        rebuild(out);
        if (out->candidate_count == 0) {
            /* 无候选（如纯 z）：清空编码不上屏，保持 NOTHING */
            raw_.clear();
            rebuild(out);
            return true;
        }
        commit_candidate(highlight_, out, TLA_COMMIT_CLEAR);
        return true;
    }

    /* 退格 */
    if (key == TLK_BACKSPACE) {
        if (raw_.empty())
            return false;
        raw_.pop_back();
        rebuild(out);
        return true;
    }

    /* 取消 */
    if (key == TLK_ESCAPE) {
        if (raw_.empty())
            return false;
        raw_.clear();
        rebuild(out);
        return true;
    }

    /* 回车：编码原样上屏 */
    if (key == TLK_ENTER) {
        if (raw_.empty())
            return false;
        std::strncpy(out->commit_text, raw_.c_str(), sizeof(out->commit_text) - 1);
        out->commit_text[sizeof(out->commit_text) - 1] = '\0';
        out->action = TLA_COMMIT_CLEAR;
        raw_.clear();
        highlight_ = 0;
        out->candidate_count = 0;
        out->preedit[0] = '\0';
        out->mode = TL_MODE_NONE;
        return true;
    }

    /* ; 与 ' 选二三候选（QQ五笔习惯；select_semicolon=false 时转标点规则） */
    if ((key == ';' || key == '\'') && cfg_->select_semicolon) {
        if (raw_.empty())
            return false;
        rebuild(out);
        const int idx = (key == ';') ? 1 : 2;
        if (idx < out->candidate_count) {
            commit_candidate(idx, out, TLA_COMMIT_CLEAR);
            return true;
        }
        return false;
    }

    /* 候选高亮移动 */
    if (key == TLK_UP || key == TLK_LEFT || key == TLK_DOWN || key == TLK_RIGHT) {
        if (raw_.empty() || out->candidate_count == 0) {
            rebuild(out);
            if (out->candidate_count == 0)
                return false;
        }
        rebuild(out);
        if (out->candidate_count == 0)
            return false;
        if (key == TLK_UP || key == TLK_LEFT)
            highlight_ = highlight_ > 0 ? highlight_ - 1 : 0;
        else
            highlight_ = highlight_ + 1 < out->candidate_count
                             ? highlight_ + 1
                             : out->candidate_count - 1;
        out->highlighted = highlight_;
        return true;
    }

    /* 翻页：阶段 1 候选仅一页（≤10），按键吞掉不打断输入 */
    if (key == TLK_PAGE_UP || key == TLK_PAGE_DOWN) {
        rebuild(out);
        return !raw_.empty();
    }

    /* 其余可打印 ASCII（标点/符号等）：
     * commit_on_punct=true 且编码区非空 → 顶首选上屏并转发本键；
     * commit_on_punct=false → 直通（编码区保留，可继续输码） */
    if (key >= 0x21 && key <= 0x7E) {
        if (raw_.empty() || !cfg_->commit_on_punct)
            return false;
        rebuild(out);
        if (out->candidate_count > 0) {
            commit_candidate(highlight_, out, TLA_COMMIT_PASS);
            return true; /* COMMIT_PASS：上屏 commit_text 且本键转发应用 */
        }
        /* 无候选（如纯 z 挂着）：清空直通，避免卡死输入 */
        raw_.clear();
        rebuild(out);
        return false;
    }

    return false;
}

} // namespace tl
