/*
 * config.cpp —— 配置加载（JSON，容错）
 */
#include "config.h"
#include "json.h"

#include <cstdio>
#include <utility>

namespace tl {

namespace {

std::string read_file(const std::string &path)
{
    std::FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp)
        return {};
    std::string data;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0)
        data.append(buf, n);
    std::fclose(fp);
    return data;
}

double clampd(double v, double lo, double hi, double fallback)
{
    if (!(v >= lo && v <= hi)) /* NaN 亦落入 */
        return fallback;
    return v;
}

} // namespace

void Config::load(const std::string &user_dir)
{
    /* 统一语义：文件缺失/损坏/字段异常 → 全默认值（不保留旧值，
     * 配置文件即唯一事实源；引擎永不因它而挂） */
    Config fresh;

    const std::string text = read_file(user_dir + "/config.json");
    if (!text.empty()) {
        JValue root;
        if (json_parse(text, root) && root.type == JValue::OBJ) {
            if (const JValue *v = root.find("user_lambda"); v && v->type == JValue::NUM)
                fresh.user_lambda = clampd(v->number, 0.0, 5.0, fresh.user_lambda);
            if (const JValue *v = root.find("select_semicolon"); v && v->type == JValue::BOOL)
                fresh.select_semicolon = v->boolean;
            if (const JValue *v = root.find("commit_on_punct"); v && v->type == JValue::BOOL)
                fresh.commit_on_punct = v->boolean;
            if (const JValue *v = root.find("max_raw"); v && v->type == JValue::NUM)
                fresh.max_raw = static_cast<size_t>(
                    clampd(v->number, 1, 64, static_cast<double>(fresh.max_raw)));
            if (const JValue *v = root.find("wubi_prefix_n"); v && v->type == JValue::NUM)
                fresh.wubi_prefix_n = static_cast<int>(
                    clampd(v->number, 0, 10, static_cast<double>(fresh.wubi_prefix_n)));
            if (const JValue *v = root.find("pinyin_prefix_n"); v && v->type == JValue::NUM)
                fresh.pinyin_prefix_n = static_cast<int>(
                    clampd(v->number, 0, 10, static_cast<double>(fresh.pinyin_prefix_n)));
        }
    }

    *this = fresh;
}

} // namespace tl
