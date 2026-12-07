/*
 * TypeLite Windows IPC 协议 v1 —— TSF DLL（客户端）与 typelite-server（引擎宿主）之间的 wire 契约。
 * ============================================================================
 *
 * 传输：命名管道 \\.\pipe\typelite-v1，字节流，一请求一响应（同步短往返）。
 * 连接：每个宿主应用进程持有一条持久连接；server 重启后客户端负责重连
 *       （连接建立即隐式含一次“引擎已就绪”，无需握手——首个请求即校验 magic）。
 * 串行：server 内部用全局锁串行化所有引擎调用（TLService 非线程安全，
 *       多应用并发按键必须排队进引擎）。
 *
 * 布局契约：请求/响应为定长 POD 直传（同一仓库、同一 CI、同一编译器
 * (MSVC x64) 的同源构建产物），sizeof 由本头文件的 static_assert 编译期
 * 锁定——任何改动 ABI（TLResult）或本协议时必须同步 bump
 * TL_PROTO_VERSION，让新旧二进制互连在 magic/version 校验处立即失败，
 * 而不是静默错读内存。
 *
 * 编码契约：TLResult 内所有字符串为 UTF-8（与引擎 ABI 一致）；
 * server 侧纯透传，UTF-8→UTF-16 转换只发生在 TSF DLL 渲染层。
 *
 * 版本历史：
 *   v1（2026-12-07，T-030a）：PING / KEY / RELOAD / SHUTDOWN 四命令。
 */
#ifndef TYPELITE_PROTO_H
#define TYPELITE_PROTO_H

#include <stdint.h>

#include "typelite/im.h" /* TLResult 及其全部枚举/常量 */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 管道名（A/W 两版，两侧共用同一份定义） ---- */
#define TL_PIPE_NAME_A "\\\\.\\pipe\\typelite-v1"
#define TL_PIPE_NAME_W L"\\\\.\\pipe\\typelite-v1"

/* ---- magic 与版本（magic 防错连，version 防错配） ---- */
#define TL_PROTO_REQ_MAGIC 0x544C5131u /* 'TLQ1' */
#define TL_PROTO_RESP_MAGIC 0x544C5231u /* 'TLR1' */
#define TL_PROTO_VERSION 1u

/* ---- 命令（请求 cmd 字段取值） ----
 * KEY 的 key/mods 直接就是 tl_key() 的入参（TLK_* / TLM_*，见 im.h）；
 * tl_key 返回值（eaten）由响应头 eaten 字段回传：0 = 该键与引擎无关，
 * 客户端应原样转发应用程序；其余引擎语义均由 TLResult 表达。 */
enum {
    TL_CMD_PING = 1,     /* 存活探测：响应 status=OK，result 无意义（全零） */
    TL_CMD_KEY = 2,      /* 按键：req.key/mods 生效，result 为引擎完整输出 */
    TL_CMD_RELOAD = 3,   /* tl_reload 热重载：status=OK 表示已生效 */
    TL_CMD_SHUTDOWN = 4  /* 优雅退出：响应 TL_ST_BYE 后 server 持锁 tl_close 并退出 */
};

/* ---- 响应状态 ---- */
enum {
    TL_ST_OK = 0,
    TL_ST_ERR = 1, /* 引擎层错误（服务失效 / 非法参数） */
    TL_ST_BYE = 2  /* SHUTDOWN 确认，连接随即由 server 关闭 */
};

/* 请求：恒 24 字节 */
typedef struct {
    uint32_t magic;    /* TL_PROTO_REQ_MAGIC */
    uint32_t version;  /* TL_PROTO_VERSION */
    uint32_t cmd;      /* TL_CMD_* */
    uint32_t key;      /* cmd=KEY 时：tl_key 入参（TLK_* 或可打印 ASCII） */
    uint32_t mods;     /* cmd=KEY 时：TLM_* 掩码组合 */
    uint32_t reserved; /* 恒 0：将来扩展（如会话 id）复用此位，不动 wire 大小 */
} TLProtoRequest;

/* 响应：16 字节头 + TLResult 本体 */
typedef struct {
    uint32_t magic;    /* TL_PROTO_RESP_MAGIC */
    uint32_t version;  /* TL_PROTO_VERSION */
    uint32_t status;   /* TL_ST_* */
    uint32_t eaten;    /* cmd=KEY：tl_key 返回值（1=引擎已消费，0=客户端应直通该键） */
    TLResult result;   /* cmd=KEY 时为引擎完整输出；其余命令全零 */
} TLProtoResponse;

#ifdef __cplusplus
} /* extern "C" */

/* ---- 布局锁定（编译期，改动即 fail build，防止 wire 静默漂移） ---- */
static_assert(sizeof(TLProtoRequest) == 24, "TL_PROTO wire: request size locked");
static_assert(sizeof(TLProtoResponse) == 16 + sizeof(TLResult),
              "TL_PROTO wire: response size locked");
/* TLResult 布局锁定：MSVC x64 下 868 字节（64+64+4+720+4+4+1+pad3+4）。
 * 若在别的编译器上失败，说明直传 wire 不可用，必须改为显式序列化
 * —— 不允许直接改数字了事。 */
static_assert(sizeof(TLResult) == 868, "TL_PROTO wire: TLResult layout locked");
#endif

#endif /* TYPELITE_PROTO_H */
