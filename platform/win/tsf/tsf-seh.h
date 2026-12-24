/*
 * TypeLite TSF —— SEH 防崩薄壳 + 崩溃现场 + 运行日志（T-030e A1/A2）
 * ============================================================================
 *
 * 设计依据：workbuddy 审查报告 M3 五步契约——
 *   1. 捕获异常先写崩溃信息（异常码 + 地址 + 模块 + 崩点 + minidump）
 *   2. 调用方主动清场（candwin hide + abortComposition，尽力而为）
 *   3. 调用方标记 server-dead（后续按键一律直通）
 *   4. 返回安全失败值（E_FAIL / *pfEaten=FALSE——CTF 对 sink 失败有
 *      标准容错，把键交还应用；不注销 TIP：HKLM 注册需管理员+重登，
 *      一次异常就废掉输入法不可接受）
 *   5. 绝不把异常抛回宿主（宿主闪退 = 不可接受的最严重缺陷）
 *
 * 薄壳 C2712 约束：__try 函数体内不得有需对象展开的 C++ 局部对象，
 * 也不得有可抛 C++ 异常的调用（__try 不捕获 C++ 异常）——薄壳函数
 * 只做 POD 透传，真实逻辑在 Impl 函数里。
 *
 * 运行日志（A2）：环境变量 TL_LOG=1 开启，落
 * %APPDATA%\TypeLite\log\tsf-<pid>.log；崩溃信息无条件写
 * %APPDATA%\TypeLite\crash\（minidump 保留最近 5 个，审查 M4）。
 */
#ifndef TYPELITE_TSF_SEH_H
#define TYPELITE_TSF_SEH_H

#include <windows.h>

namespace tlseh {

/* SEH filter：写崩溃文本 + minidump（崩点 where 标注），
 * 返回 EXCEPTION_EXECUTE_HANDLER（薄壳 __except 用）。
 * 幂等限流：同一进程对同一崩点只写一次 dump（防崩溃循环刷盘）。 */
int crash_filter(EXCEPTION_POINTERS *ep, const char *where);

/* 运行日志（TL_LOG=1 才真正落盘；含时间戳与 pid） */
void tlog(const char *fmt, ...);

/* 开关缓存（惰性 getenv，一次） */
bool logging_enabled();

} /* namespace tlseh */

/* 全 TSF 可用：tsf-main.h 统一 include 本头 */
#define TLOG(...)                       \
    do {                                \
        if (tlseh::logging_enabled())   \
            tlseh::tlog(__VA_ARGS__);  \
    } while (0)

#endif /* TYPELITE_TSF_SEH_H */
