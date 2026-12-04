/*
 * config.h —— 配置系统（T-009）
 *
 * 默认值内建，用户文件 user/config.json 覆盖；文件缺失/损坏/字段异常
 * 一律回到默认值（tl_reload 亦同）。键位与取值范围见 docs/userdata.md。
 */
#ifndef TYPELITE_CONFIG_H
#define TYPELITE_CONFIG_H

#include <cstddef>
#include <string>

namespace tl {

struct Config {
    double user_lambda = 0.5;       /* 混输评分的用户词频加成系数（mixed-input §4） */
    bool   select_semicolon = true; /* ; 与 ' 选二三候选（QQ五笔习惯） */
    bool   commit_on_punct = true;  /* 标点顶首选（TLA_COMMIT_PASS） */
    size_t max_raw = 32;            /* 编码串长度上限（拼音延长后） */
    int    wubi_prefix_n = 5;       /* tier3 五笔前缀候选数 */
    int    pinyin_prefix_n = 6;     /* tier3 拼音前缀候选数 */

    /* 从 user_dir/config.json 读取并覆盖（带取值钳制）；任何异常保持现值 */
    void load(const std::string &user_dir);
};

} // namespace tl

#endif /* TYPELITE_CONFIG_H */
