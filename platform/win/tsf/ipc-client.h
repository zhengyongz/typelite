/*
 * TypeLite TSF —— 管道 IPC 客户端（T-030b）
 *
 * 每个文本服务实例持有一条持久连接（server 侧多实例串行化引擎）。
 * 三条铁律（D-021 方案承诺）：
 *   1. 失败即直通：任何管道故障都返回 false，按键直通应用，绝不卡输入
 *   2. 超时保护：读写均 overlapped + 限时（server 崩溃/卡死时自动断链）
 *   3. 断线重连：下次请求自动 connect（必要时按需拉起 server）
 *
 * server 按需拉起：连接失败时 CreateProcess 同目录 typelite-server.exe
 *（CREATE_NO_WINDOW；独立生命周期不随宿主退出）。server 自身单实例
 * 互斥，重复拉起无害（第二个实例直接退出）。
 */
#ifndef TYPELITE_TSF_IPC_CLIENT_H
#define TYPELITE_TSF_IPC_CLIENT_H

#include <windows.h>

#include <stdint.h>

#include "../proto.h"

namespace typelite {

class IpcClient {
public:
    IpcClient();
    ~IpcClient();

    IpcClient(const IpcClient &) = delete;
    IpcClient &operator=(const IpcClient &) = delete;

    /* 发送按键请求；返回 false = 管道故障（调用方应直通该键）。
     * out 仅在返回 true 且 status==TL_ST_OK 时有效。 */
    bool request_key(uint32_t key, uint32_t mods, TLProtoResponse *out);

    /* 存活探测（重连诊断用，非按键路径） */
    bool ping();

private:
    bool ensure_connected();
    bool send_request(uint32_t cmd, uint32_t key, uint32_t mods,
                      TLProtoResponse *out);

    HANDLE pipe_; /* INVALID_HANDLE_VALUE = 未连接 */
    HANDLE event_; /* overlapped 同步事件（构造时创建，复用） */
    bool spawn_tried_; /* 本次进程生命周期内已尝试拉起过 server */
};

} /* namespace typelite */

#endif /* TYPELITE_TSF_IPC_CLIENT_H */
