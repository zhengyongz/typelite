/*
 * json.cpp —— 迷你 JSON 实现（递归下降，深度上限 24 防恶意嵌套）
 */
#include "json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tl {

const JValue *JValue::find(const char *key) const
{
    if (type != OBJ)
        return nullptr;
    for (const auto &kv : obj)
        if (kv.first == key)
            return &kv.second;
    return nullptr;
}

const JValue *JValue::at(size_t i) const
{
    if (type != ARR || i >= arr.size())
        return nullptr;
    return &arr[i];
}

namespace {

struct Parser {
    const char *p;
    const char *end;
    int depth = 0;

    bool fail(const char * /*why*/) { return false; }

    void skip_ws()
    {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            ++p;
    }

    bool parse_value(JValue &out)
    {
        if (++depth > 24)
            return fail("depth");
        skip_ws();
        if (p >= end)
            return fail("eof");
        bool ok = false;
        if (*p == '{')
            ok = parse_object(out);
        else if (*p == '[')
            ok = parse_array(out);
        else if (*p == '"') {
            out.type = JValue::STR;
            ok = parse_string(out.str);
        } else if (*p == 't' || *p == 'f') {
            ok = parse_bool(out);
        } else if (*p == 'n') {
            ok = parse_null(out);
        } else {
            ok = parse_number(out);
        }
        --depth;
        return ok;
    }

    bool parse_object(JValue &out)
    {
        out.type = JValue::OBJ;
        ++p; /* '{' */
        skip_ws();
        if (p < end && *p == '}') {
            ++p;
            return true;
        }
        for (;;) {
            skip_ws();
            if (p >= end || *p != '"')
                return fail("key");
            std::string key;
            if (!parse_string(key))
                return fail("key-str");
            skip_ws();
            if (p >= end || *p != ':')
                return fail("colon");
            ++p;
            JValue v;
            if (!parse_value(v))
                return false;
            out.obj.emplace_back(std::move(key), std::move(v));
            skip_ws();
            if (p < end && *p == ',') {
                ++p;
                continue;
            }
            if (p < end && *p == '}') {
                ++p;
                return true;
            }
            return fail("obj-end");
        }
    }

    bool parse_array(JValue &out)
    {
        out.type = JValue::ARR;
        ++p; /* '[' */
        skip_ws();
        if (p < end && *p == ']') {
            ++p;
            return true;
        }
        for (;;) {
            JValue v;
            if (!parse_value(v))
                return false;
            out.arr.push_back(std::move(v));
            skip_ws();
            if (p < end && *p == ',') {
                ++p;
                continue;
            }
            if (p < end && *p == ']') {
                ++p;
                return true;
            }
            return fail("arr-end");
        }
    }

    bool parse_string(std::string &out)
    {
        out.clear();
        ++p; /* '"' */
        while (p < end) {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c == '"') {
                ++p;
                return true;
            }
            if (c == '\\') {
                ++p;
                if (p >= end)
                    return fail("esc-eof");
                char e = *p++;
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp;
                    if (!parse_hex4(cp))
                        return fail("u");
                    /* 代理对 */
                    if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 &&
                        p[0] == '\\' && p[1] == 'u') {
                        p += 2;
                        uint32_t lo;
                        if (!parse_hex4(lo) || lo < 0xDC00 || lo > 0xDFFF)
                            return fail("surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8_encode(cp, out);
                    break;
                }
                default:
                    return fail("esc");
                }
                continue;
            }
            if (c < 0x20)
                return fail("ctrl"); /* 裸控制字符非法 */
            out.push_back(static_cast<char>(c));
            ++p;
        }
        return fail("str-eof");
    }

    bool parse_hex4(uint32_t &out)
    {
        if (end - p < 4)
            return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= static_cast<uint32_t>(c - 'A' + 10);
            else
                return false;
        }
        out = v;
        return true;
    }

    static void utf8_encode(uint32_t cp, std::string &out)
    {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_bool(JValue &out)
    {
        if (end - p >= 4 && std::strncmp(p, "true", 4) == 0) {
            out.type = JValue::BOOL;
            out.boolean = true;
            p += 4;
            return true;
        }
        if (end - p >= 5 && std::strncmp(p, "false", 5) == 0) {
            out.type = JValue::BOOL;
            out.boolean = false;
            p += 5;
            return true;
        }
        return fail("bool");
    }

    bool parse_null(JValue &out)
    {
        if (end - p >= 4 && std::strncmp(p, "null", 4) == 0) {
            out.type = JValue::NUL;
            p += 4;
            return true;
        }
        return fail("null");
    }

    bool parse_number(JValue &out)
    {
        char *endp = nullptr;
        const double v = std::strtod(p, &endp);
        if (endp == p || endp > end)
            return fail("num");
        out.type = JValue::NUM;
        out.number = v;
        p = endp;
        return true;
    }
};

void dump_string(const std::string &s, std::string &out)
{
    out.push_back('"');
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out.push_back(ch);
            }
        }
    }
    out.push_back('"');
}

void dump_value(const JValue &v, std::string &out)
{
    char buf[48];
    switch (v.type) {
    case JValue::NUL: out += "null"; break;
    case JValue::BOOL: out += v.boolean ? "true" : "false"; break;
    case JValue::NUM:
        if (std::floor(v.number) == v.number &&
            v.number > -9.0e15 && v.number < 9.0e15) {
            std::snprintf(buf, sizeof(buf), "%lld",
                          static_cast<long long>(v.number));
        } else {
            std::snprintf(buf, sizeof(buf), "%.17g", v.number);
        }
        out += buf;
        break;
    case JValue::STR: dump_string(v.str, out); break;
    case JValue::ARR:
        out.push_back('[');
        for (size_t i = 0; i < v.arr.size(); ++i) {
            if (i)
                out.push_back(',');
            dump_value(v.arr[i], out);
        }
        out.push_back(']');
        break;
    case JValue::OBJ:
        out.push_back('{');
        for (size_t i = 0; i < v.obj.size(); ++i) {
            if (i)
                out.push_back(',');
            dump_string(v.obj[i].first, out);
            out.push_back(':');
            dump_value(v.obj[i].second, out);
        }
        out.push_back('}');
        break;
    }
}

} // namespace

bool json_parse(const std::string &text, JValue &out)
{
    Parser ps{text.c_str(), text.c_str() + text.size(), 0};
    if (text.empty())
        return false;
    if (!ps.parse_value(out))
        return false;
    ps.skip_ws();
    return ps.p == ps.end; /* 尾部不允许垃圾 */
}

std::string json_dump(const JValue &v)
{
    std::string out;
    dump_value(v, out);
    return out;
}

} // namespace tl
