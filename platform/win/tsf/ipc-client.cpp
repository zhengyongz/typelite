#include "ipc-client.h"

#include <stdio.h>

namespace typelite {

/* 读写超时：正常往返亚毫秒级；server 冷启拉词典 ~0.5s。
 * 按键路径给 300ms（覆盖按需拉起后的首键等待），超时即断链直通。 */
static const DWORD kIoTimeoutMs = 300;
/* 拉起 server 后等待管道就绪的轮询参数 */
static const int kSpawnWaitRounds = 30; /* ×50ms = 1.5s 上限 */
static const DWORD kSpawnWaitStep = 50;

/* 本 DLL 数据段内锚点：GetModuleHandleEx 定位模块用（数据指针 cast
 * 到 LPCWSTR 无警告；函数指针 cast 会触发 C4191） */
static volatile DWORD g_module_anchor = 0;

IpcClient::IpcClient() : pipe_(INVALID_HANDLE_VALUE), spawn_tried_(false) {
    event_ = CreateEventW(NULL, FALSE, FALSE, NULL); /* auto-reset */
}

IpcClient::~IpcClient() {
    if (pipe_ != INVALID_HANDLE_VALUE) {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
    }
    if (event_ != NULL) {
        CloseHandle(event_);
        event_ = NULL;
    }
}

bool IpcClient::ensure_connected() {
    if (pipe_ != INVALID_HANDLE_VALUE)
        return true;

    pipe_ = CreateFileW(TL_PIPE_NAME_W, GENERIC_READ | GENERIC_WRITE, 0,
                        NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (pipe_ != INVALID_HANDLE_VALUE)
        return true;

    /* 连不上：按需拉起 server（每进程生命周期只试一次，防频繁 spawn） */
    if (spawn_tried_)
        return false;
    spawn_tried_ = true;

    /* DLL 在宿主进程里，找的是 server：DLL 同目录（T-030d 部署布局） */
    wchar_t dll_path[MAX_PATH];
    HMODULE hmod = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&g_module_anchor, &hmod))
        return false;
    DWORD n = GetModuleFileNameW(hmod, dll_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return false;

    wchar_t server_path[MAX_PATH];
    wcscpy_s(server_path, MAX_PATH, dll_path);
    /* 截到最后一个 '\' 换成 typelite-server.exe */
    wchar_t *slash = wcsrchr(server_path, L'\\');
    if (slash == NULL)
        return false;
    wcscpy_s(slash + 1, MAX_PATH - (size_t)(slash + 1 - server_path),
             L"typelite-server.exe");

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    /* CREATE_NO_WINDOW：无窗口；server 独立生命周期（不挂 Job） */
    if (!CreateProcessW(server_path, NULL, NULL, NULL, FALSE,
                        CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess); /* 不持有句柄：server 常驻，随需自杀于卸载 */

    for (int i = 0; i < kSpawnWaitRounds; ++i) {
        pipe_ = CreateFileW(TL_PIPE_NAME_W, GENERIC_READ | GENERIC_WRITE, 0,
                            NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (pipe_ != INVALID_HANDLE_VALUE)
            return true;
        Sleep(kSpawnWaitStep);
    }
    return false;
}

bool IpcClient::send_request(uint32_t cmd, uint32_t key, uint32_t mods,
                             TLProtoResponse *out) {
    if (!ensure_connected())
        return false;

    TLProtoRequest req;
    memset(&req, 0, sizeof(req));
    req.magic = TL_PROTO_REQ_MAGIC;
    req.version = TL_PROTO_VERSION;
    req.cmd = cmd;
    req.key = key;
    req.mods = mods;

    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = event_;

    DWORD done = 0;
    if (!WriteFile(pipe_, &req, sizeof(req), &done, &ov) &&
        GetLastError() != ERROR_IO_PENDING) {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }
    if (WaitForSingleObject(event_, kIoTimeoutMs) != WAIT_OBJECT_0) {
        CancelIoEx(pipe_, NULL); /* 丢弃未完成的请求，断链保平安 */
        WaitForSingleObject(event_, kIoTimeoutMs);
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }
    if (!GetOverlappedResult(pipe_, &ov, &done, FALSE) ||
        done != sizeof(req)) {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }

    memset(&ov, 0, sizeof(ov));
    ov.hEvent = event_;
    TLProtoResponse resp;
    memset(&resp, 0, sizeof(resp));

    if (!ReadFile(pipe_, &resp, sizeof(resp), &done, &ov) &&
        GetLastError() != ERROR_IO_PENDING) {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }
    if (WaitForSingleObject(event_, kIoTimeoutMs) != WAIT_OBJECT_0) {
        CancelIoEx(pipe_, NULL);
        WaitForSingleObject(event_, kIoTimeoutMs);
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }
    if (!GetOverlappedResult(pipe_, &ov, &done, FALSE) ||
        done != sizeof(resp)) {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }

    if (resp.magic != TL_PROTO_RESP_MAGIC ||
        resp.version != TL_PROTO_VERSION) {
        CloseHandle(pipe_); /* 版本错配：老 server 还活着，断链防错读 */
        pipe_ = INVALID_HANDLE_VALUE;
        return false;
    }

    *out = resp;
    return true;
}

bool IpcClient::request_key(uint32_t key, uint32_t mods,
                            TLProtoResponse *out) {
    if (!send_request(TL_CMD_KEY, key, mods, out))
        return false;
    return out->status == TL_ST_OK; /* 引擎错误按直通处理 */
}

bool IpcClient::ping() {
    TLProtoResponse resp;
    if (!send_request(TL_CMD_PING, 0, 0, &resp))
        return false;
    return resp.status == TL_ST_OK;
}

} /* namespace typelite */
