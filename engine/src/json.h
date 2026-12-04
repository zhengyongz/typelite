/*
 * json.h —— 迷你 JSON（内部用，零第三方依赖）
 *
 * 只服务于引擎自己的两个文件（user/dict.json、user/config.json），
 * 支持完整 JSON 语法（对象/数组/字符串/数字/bool/null，含 \uXXXX 与
 * 代理对），不需要流式与 Schema。解析失败整体返回 false。
 */
#ifndef TYPELITE_JSON_H
#define TYPELITE_JSON_H

#include <string>
#include <utility>
#include <vector>

namespace tl {

struct JValue {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ };
    Type type = NUL;

    bool        boolean = false;
    double      number = 0.0;
    std::string str;
    std::vector<JValue> arr;
    std::vector<std::pair<std::string, JValue>> obj; /* 保序键值 */

    const JValue *find(const char *key) const; /* OBJ 内按键取值，无则 nullptr */
    const JValue *at(size_t i) const;          /* ARR 越界安全 */
};

bool json_parse(const std::string &text, JValue &out);
std::string json_dump(const JValue &v); /* 紧凑输出 */

} // namespace tl

#endif /* TYPELITE_JSON_H */
