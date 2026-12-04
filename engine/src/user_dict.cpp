/*
 * user_dict.cpp —— 用户词典实现（JSON 存储，见 docs/userdata.md）
 */
#include "user_dict.h"
#include "dict_store.h"
#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

bool write_atomic(const std::string &path, const std::string &data)
{
    const std::string tmp = path + ".tmp";
    std::FILE *fp = std::fopen(tmp.c_str(), "wb");
    if (!fp)
        return false;
    const size_t n = std::fwrite(data.data(), 1, data.size(), fp);
    const int flushed = std::fflush(fp);
    std::fclose(fp);
    if (n != data.size() || flushed != 0)
        return false;
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        /* Windows/MSVC 的 rename 不能覆盖已存在文件：删旧再改名
         * （POSIX 下走不到这里，保持原子替换语义） */
        if (std::remove(path.c_str()) != 0)
            return false;
        if (std::rename(tmp.c_str(), path.c_str()) != 0)
            return false;
    }
    return true;
}

JValue jstr(const std::string &s)
{
    JValue v;
    v.type = JValue::STR;
    v.str = s;
    return v;
}

JValue jnum(double d)
{
    JValue v;
    v.type = JValue::NUM;
    v.number = d;
    return v;
}

} // namespace

void UserDict::load(const std::string &dir)
{
    dir_ = dir;
    learn_.clear();
    custom_.clear();
    blocked_.clear();
    cmax_ = 0;
    dirty_ = 0;

    const std::string text = read_file(dir + "/dict.json");
    if (text.empty())
        return; /* 无文件 → 空（首次使用） */

    JValue root;
    if (!json_parse(text, root) || root.type != JValue::OBJ)
        return; /* 损坏 → 空表（宁丢词库不挂输入法） */

    if (const JValue *v = root.find("learn"); v && v->type == JValue::OBJ) {
        for (const auto &kv : v->obj) {
            if (kv.second.type != JValue::NUM)
                continue;
            const double d = kv.second.number;
            if (!(d >= 1.0 && d < 4.0e9))
                continue;
            learn_[kv.first] = static_cast<uint32_t>(d);
        }
    }
    if (const JValue *v = root.find("custom"); v && v->type == JValue::ARR) {
        for (size_t i = 0; i < v->arr.size(); ++i) {
            const JValue *e = v->arr[i].at(0) ? &v->arr[i] : nullptr;
            if (!e || e->type != JValue::OBJ)
                continue;
            const JValue *t = e->find("text");
            const JValue *c = e->find("code");
            const JValue *p = e->find("pinyin");
            if (!t || t->type != JValue::STR || t->str.empty())
                continue;
            CustomWord w;
            w.text = t->str;
            if (c && c->type == JValue::STR)
                w.code = c->str;
            if (p && p->type == JValue::STR)
                w.pinyin = p->str;
            if (!w.code.empty())
                custom_.push_back(std::move(w));
        }
    }
    if (const JValue *v = root.find("blocked"); v && v->type == JValue::ARR) {
        for (const JValue &e : v->arr)
            if (e.type == JValue::STR && !e.str.empty())
                blocked_[e.str] = true;
    }

    for (const auto &kv : learn_)
        cmax_ = kv.second > cmax_ ? kv.second : cmax_;
}

void UserDict::save(bool force)
{
    if (dir_.empty() || (dirty_ == 0 && !force))
        return;

    JValue root;
    root.type = JValue::OBJ;
    JValue learn_obj;
    learn_obj.type = JValue::OBJ;
    for (const auto &kv : learn_)
        learn_obj.obj.emplace_back(kv.first, jnum(static_cast<double>(kv.second)));
    root.obj.emplace_back("version", jnum(1));
    root.obj.emplace_back("learn", std::move(learn_obj));

    JValue custom_arr;
    custom_arr.type = JValue::ARR;
    for (const CustomWord &w : custom_) {
        JValue o;
        o.type = JValue::OBJ;
        o.obj.emplace_back("text", jstr(w.text));
        o.obj.emplace_back("code", jstr(w.code));
        o.obj.emplace_back("pinyin", jstr(w.pinyin));
        custom_arr.arr.push_back(std::move(o));
    }
    root.obj.emplace_back("custom", std::move(custom_arr));

    JValue blocked_arr;
    blocked_arr.type = JValue::ARR;
    for (const auto &kv : blocked_)
        blocked_arr.arr.push_back(jstr(kv.first));
    root.obj.emplace_back("blocked", std::move(blocked_arr));

    if (write_atomic(dir_ + "/dict.json", json_dump(root)))
        dirty_ = 0;
}

bool UserDict::learn(const std::string &text)
{
    if (text.empty() || blocked_.count(text))
        return false;

    uint32_t &c = learn_[text];
    ++c;
    if (c > cmax_)
        cmax_ = c;

    /* 容量淘汰：超限时丢计数最小的条目 */
    if (learn_.size() > kMaxLearn) {
        auto victim = learn_.begin();
        for (auto it = learn_.begin(); it != learn_.end(); ++it)
            if (it->second < victim->second)
                victim = it;
        learn_.erase(victim);
        cmax_ = 0;
        for (const auto &kv : learn_)
            cmax_ = kv.second > cmax_ ? kv.second : cmax_;
    }

    if (++dirty_ >= kFlushEvery)
        save();
    return true;
}

double UserDict::freq_norm(const std::string &text) const
{
    auto it = learn_.find(text);
    if (it == learn_.end() || cmax_ == 0)
        return 0.0;
    const double c = static_cast<double>(it->second);
    return std::log10(1.0 + c) / std::log10(1.0 + static_cast<double>(cmax_));
}

bool UserDict::add_custom(const CustomWord &w)
{
    if (w.text.empty() || w.code.empty())
        return false;
    for (const CustomWord &e : custom_)
        if (e.text == w.text) {
            /* 幂等：已存在 → 视为成功 */
            return true;
        }
    custom_.push_back(w);
    ++dirty_;
    save();
    return true;
}

bool UserDict::remove_custom(const std::string &text)
{
    for (auto it = custom_.begin(); it != custom_.end(); ++it) {
        if (it->text == text) {
            custom_.erase(it);
            ++dirty_;
            save();
            return true;
        }
    }
    return false;
}

const CustomWord *UserDict::find_custom(const std::string &text) const
{
    for (const CustomWord &e : custom_)
        if (e.text == text)
            return &e;
    return nullptr;
}

bool UserDict::block(const std::string &text)
{
    if (text.empty())
        return false;
    blocked_[text] = true;
    learn_.erase(text); /* 屏蔽词不入学习表 */
    if (cmax_ == 0)
        for (const auto &kv : learn_)
            cmax_ = kv.second > cmax_ ? kv.second : cmax_;
    ++dirty_;
    save();
    return true;
}

bool UserDict::is_blocked(const std::string &text) const
{
    return blocked_.count(text) != 0;
}

void UserDict::register_into(DictStore &dict) const
{
    for (const CustomWord &w : custom_) {
        dict.add_override(w.code, w.text);
        if (!w.pinyin.empty())
            dict.pinyin_override(w.pinyin, w.text);
    }
}

} // namespace tl
