/*
 * tsf-probe —— TypeLite Windows IPC 探针（阶段 3 T-030a）
 * ============================================================================
 *
 * 三种模式：
 *   tsf-probe          断言模式：连接（必要时拉起）typelite-server，
 *                      回放三路径按键序列并逐项断言（与 Linux 端
 *                      tl-sendkey 真机验证过的语义对齐）。
 *   tsf-probe --ping   存活探测：PING 一发即出，不动引擎状态。
 *   tsf-probe -i       交互模式：逐行读编码串逐键喂引擎，打印 TLResult
 *                      （真机手动验证 / 复现问题时用）。
 *
 * server 生命周期：本进程拉起的 server 在退出前优雅关停（SHUTDOWN，
 * 引擎会持久化用户词典）；已存在的 server 只复用不关停。
 *
 * 退出码：0 = 全过；1 = 失败；2 = 用法错误。
 * ctest（CI windows-latest）跑断言模式，即 server + IPC + 引擎的
 * 端到端无头冒烟。
 */

#include <windows.h>

#include <stdio.h>
#include <string.h>

#include <string> /* std::wstring */

#include "typelite/im.h"
#include "proto.h"

/* 三路径与 Linux 端一致（T-020a 真机验收口径）：
 *   1. wqvb  + 空格 → 上屏「你好」（五笔全码路径）
 *   2. nihao + 空格 → 上屏「你好」（拼音路径）
 *   3. zni          → 反查模式：候选带 "W:" 五笔码注释 */
static const char YOU_HAO[] = "\xE4\xBD\xA0\xE5\xA5\xBD"; /* 你好 UTF-8 */

static HANDLE g_pipe = INVALID_HANDLE_VALUE;
static bool g_own_server = false;
static HANDLE g_server_proc = NULL;
static int g_failures = 0;

/* ================= 管道客户端 ================= */

static bool read_exact(HANDLE h, void *buf, DWORD size) {
    BYTE *p = (BYTE *)buf;
    DWORD off = 0;
    while (off < size) {
        DWORD got = 0;
        if (!ReadFile(h, p + off, size - off, &got, NULL) || got == 0)
            return false;
        off += got;
    }
    return true;
}

static bool write_exact(HANDLE h, const void *buf, DWORD size) {
    const BYTE *p = (const BYTE *)buf;
    DWORD off = 0;
    while (off < size) {
        DWORD put = 0;
        if (!WriteFile(h, p + off, size - off, &put, NULL) || put == 0)
            return false;
        off += put;
    }
    return true;
}

static bool connect_pipe(void) {
    g_pipe = CreateFileW(TL_PIPE_NAME_W, GENERIC_READ | GENERIC_WRITE, 0,
                         NULL, OPEN_EXISTING, 0, NULL);
    return g_pipe != INVALID_HANDLE_VALUE;
}

static bool spawn_server(void) {
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;

    std::wstring path(exe, n);
    size_t pos = path.find_last_of(L'\\');
    if (pos == std::wstring::npos) return false;
    path = path.substr(0, pos + 1) + L"typelite-server.exe";

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    if (!CreateProcessW(path.c_str(), NULL, NULL, NULL, FALSE,
                        CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    g_server_proc = pi.hProcess;
    g_own_server = true;

    /* 等待管道就绪：server 拉起到 tl_open 完成（词典冷启 ~0.5s 量级） */
    for (int i = 0; i < 100; ++i) {
        if (connect_pipe()) return true;
        if (WaitForSingleObject(g_server_proc, 100) == WAIT_OBJECT_0)
            return false; /* server 起来又立刻死了 */
    }
    return false;
}

static bool ensure_connected(void) {
    if (g_pipe != INVALID_HANDLE_VALUE) return true;
    if (connect_pipe()) return true; /* 已有 server：复用 */
    return spawn_server();
}

static bool send_req(uint32_t cmd, uint32_t key, uint32_t mods,
                     TLProtoResponse *out) {
    TLProtoRequest req;
    memset(&req, 0, sizeof(req));
    req.magic = TL_PROTO_REQ_MAGIC;
    req.version = TL_PROTO_VERSION;
    req.cmd = cmd;
    req.key = key;
    req.mods = mods;

    if (!write_exact(g_pipe, &req, (DWORD)sizeof(req))) return false;

    TLProtoResponse resp;
    memset(&resp, 0, sizeof(resp));
    if (!read_exact(g_pipe, &resp, (DWORD)sizeof(resp))) return false;
    if (resp.magic != TL_PROTO_RESP_MAGIC ||
        resp.version != TL_PROTO_VERSION)
        return false;

    *out = resp;
    return true;
}

static void shutdown_owned_server(void) {
    if (!g_own_server || g_server_proc == NULL) return;
    TLProtoResponse resp;
    if (!send_req(TL_CMD_SHUTDOWN, 0, 0, &resp)) {
        fprintf(stderr, "tsf-probe: shutdown request lost (will kill)\n");
    }
    if (WaitForSingleObject(g_server_proc, 3000) != WAIT_OBJECT_0) {
        TerminateProcess(g_server_proc, 1);
        WaitForSingleObject(g_server_proc, 3000);
    }
    CloseHandle(g_server_proc);
    g_server_proc = NULL;
}

/* ================= 断言与输出 ================= */

static void dump_result(const TLProtoResponse *r) {
    printf("    status=%u eaten=%u action=%d mode=%d cands=%d hi=%d "
           "direct=%d\n    preedit='%s' commit='%s'\n",
           (unsigned)r->status, (unsigned)r->eaten, (int)r->result.action,
           (int)r->result.mode, r->result.candidate_count,
           r->result.highlighted, (int)r->result.allow_direct_commit,
           r->result.preedit, r->result.commit_text);
}

static void check(bool ok, const char *what, const TLProtoResponse *ctx) {
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        g_failures++;
        if (ctx != NULL) dump_result(ctx);
    }
}

static bool press_key(uint32_t key, TLProtoResponse *out) {
    return send_req(TL_CMD_KEY, key, 0, out);
}

static bool type_string(const char *s, TLProtoResponse *out) {
    TLProtoResponse r;
    memset(&r, 0, sizeof(r));
    for (const char *p = s; *p != '\0'; ++p) {
        if (!send_req(TL_CMD_KEY, (uint32_t)(unsigned char)*p, 0, &r))
            return false;
    }
    *out = r;
    return true;
}

static int run_assertions(void) {
    TLProtoResponse r;
    memset(&r, 0, sizeof(r));

    /* -- 路径 1：五笔全码 wqvb + 空格 → 「你好」 -- */
    check(press_key(TLK_ESCAPE, &r), "reset: escape", NULL);
    check(type_string("wqvb", &r), "type 'wqvb'", &r);
    check(r.status == TL_ST_OK && r.eaten == 1, "wqvb: eaten", &r);
    check(r.result.mode == TL_MODE_WUBI, "wqvb: mode == WUBI", &r);
    check(r.result.candidate_count > 0, "wqvb: has candidates", &r);
    check(press_key(TLK_SPACE, &r), "space after wqvb", &r);
    check(r.status == TL_ST_OK && r.eaten == 1, "space: eaten", &r);
    check(r.result.action == TLA_COMMIT_CLEAR,
          "space: action == COMMIT_CLEAR", &r);
    check(strcmp(r.result.commit_text, YOU_HAO) == 0,
          "space: commit == 'ni hao'", &r);
    check(r.result.candidate_count == 0 && r.result.preedit[0] == '\0',
          "space: state cleared", &r);

    /* -- 路径 2：拼音 nihao + 空格 → 「你好」 -- */
    check(press_key(TLK_ESCAPE, &r), "reset: escape", NULL);
    check(type_string("nihao", &r), "type 'nihao'", &r);
    check(r.result.mode == TL_MODE_PINYIN, "nihao: mode == PINYIN", &r);
    check(press_key(TLK_SPACE, &r), "space after nihao", &r);
    check(r.result.action == TLA_COMMIT_CLEAR,
          "space: action == COMMIT_CLEAR", &r);
    check(strcmp(r.result.commit_text, YOU_HAO) == 0,
          "space: commit == 'ni hao'", &r);

    /* -- 路径 3：z 反查 zni → LOOKUP 模式 + 五笔码注释 -- */
    check(press_key(TLK_ESCAPE, &r), "reset: escape", NULL);
    check(type_string("zni", &r), "type 'zni'", &r);
    check(r.result.mode == TL_MODE_LOOKUP, "zni: mode == LOOKUP", &r);
    check(r.result.candidate_count > 0, "zni: has candidates", &r);
    check(r.result.candidate_count > 0 &&
              strncmp(r.result.candidates[0].comment, "W:", 2) == 0,
          "zni: cand[0] comment starts with 'W:'", &r);

    /* -- 协议回归：RELOAD 应答 OK -- */
    check(send_req(TL_CMD_RELOAD, 0, 0, &r) && r.status == TL_ST_OK,
          "reload: status OK", &r);

    printf("\n%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

/* ================= ping / 交互 ================= */

static int run_ping(void) {
    TLProtoResponse r;
    if (send_req(TL_CMD_PING, 0, 0, &r) && r.status == TL_ST_OK) {
        printf("alive (proto v%u)\n", (unsigned)r.version);
        return 0;
    }
    fprintf(stderr, "no response\n");
    return 1;
}

static int run_interactive(void) {
    char line[256];
    TLProtoResponse r;

    printf("interactive mode: type raw code + Enter; empty line quits.\n"
           "  after each string: space = select, digits 1-9 = pick, "
           "BKSP/ESC supported below\n");
    while (printf("> "), fgets(line, sizeof(line), stdin) != NULL &&
           line[0] != '\n') {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (len == 0) break;

        press_key(TLK_ESCAPE, &r); /* 复位再重打，观察确定行为 */
        if (!type_string(line, &r)) {
            fprintf(stderr, "(pipe broken)\n");
            return 1;
        }
        printf("  after '%s':\n", line);
        dump_result(&r);
        if (r.result.candidate_count > 0) {
            for (int i = 0; i < r.result.candidate_count; ++i) {
                printf("    %d %s  %s\n", i + 1,
                       r.result.candidates[i].text,
                       r.result.candidates[i].comment);
            }
        }
        /* 顺手演示空格上屏 */
        if (press_key(TLK_SPACE, &r)) {
            printf("  + space => commit '%s' (action %d)\n",
                   r.result.commit_text, (int)r.result.action);
        }
    }
    return 0;
}

/* ================= shutdown（卸载场景优雅停 server，T-030d） ================ */

static int run_shutdown(void) {
    /* 只关停已存在的 server：不拉起（连接失败即无实例在跑） */
    if (!connect_pipe()) {
        printf("no running typelite-server found\n");
        return 0; /* 幂等：卸载脚本容忍无实例 */
    }
    TLProtoResponse r;
    if (!send_req(TL_CMD_SHUTDOWN, 0, 0, &r) || r.status != TL_ST_BYE) {
        fprintf(stderr, "tsf-probe: shutdown request failed\n");
        return 1;
    }
    printf("typelite-server stopped (user dict persisted)\n");
    return 0;
}

/* ================= 入口 ================= */

int main(int argc, char **argv) {
    bool interactive = false, ping = false, shutdown = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-i") == 0) {
            interactive = true;
        } else if (strcmp(argv[i], "--ping") == 0) {
            ping = true;
        } else if (strcmp(argv[i], "--shutdown") == 0) {
            shutdown = true;
        } else {
            fprintf(stderr, "usage: tsf-probe [-i | --ping | --shutdown]\n");
            return 2;
        }
    }

    SetConsoleOutputCP(CP_UTF8); /* UTF-8 候选直印（重定向场景无影响） */

    /* --shutdown：只连接已有 server（绝不拉起新实例） */
    if (shutdown) {
        return run_shutdown();
    }

    if (!ensure_connected()) {
        fprintf(stderr,
                "tsf-probe: cannot reach or launch typelite-server\n");
        shutdown_owned_server();
        return 1;
    }

    int rc;
    if (ping) {
        rc = run_ping();
    } else if (interactive) {
        rc = run_interactive();
    } else {
        rc = run_assertions();
    }

    shutdown_owned_server();
    return rc;
}
