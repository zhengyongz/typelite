/*
 * service.cpp —— C ABI 落地（ABI v2.1）
 *
 * 装配：DictStore（数据）+ Mixer（混输状态机，规格 docs/mixed-input.md）。
 * 平台层只面对本文件的三个入口；全部输入逻辑在 engine 内。
 */
#include "dict_store.h"
#include "mixer.h"

#include <cstring>

#include <typelite/im.h>

struct TLService {
    tl::DictStore dict;
    tl::Mixer     mixer;
    char user_dir[512];
    char data_dir[512];

    TLService() : dict(), mixer(&dict) {}
};

extern "C" {

TLService *tl_open(const char *user_dir, const char *data_dir)
{
    if (!user_dir || !user_dir[0] || !data_dir || !data_dir[0])
        return nullptr;

    TLService *svc = new TLService();
    strncpy(svc->user_dir, user_dir, sizeof(svc->user_dir) - 1);
    svc->user_dir[sizeof(svc->user_dir) - 1] = '\0';
    strncpy(svc->data_dir, data_dir, sizeof(svc->data_dir) - 1);
    svc->data_dir[sizeof(svc->data_dir) - 1] = '\0';

    /* 数据文件缺失 → 空表模式（可运行、无候选）：冒烟/CI 不依赖大数据；
     * imrepl 与真实使用必须传 dict/ 所在目录。 */
    svc->dict.load(svc->data_dir);
    return svc;
}

void tl_close(TLService *svc)
{
    delete svc;
}

bool tl_key(TLService *svc, uint32_t key, uint32_t mods, TLResult *out)
{
    if (!out)
        return false;

    /* 覆写契约（ABI v2 第 6 条）：任何返回路径全量覆写。 */
    memset(out, 0, sizeof(*out));
    out->action = TLA_NOTHING;
    out->mode = TL_MODE_NONE;

    if (!svc)
        return false;

    return svc->mixer.key(key, mods, out);
}

bool tl_reload(TLService *svc)
{
    if (!svc)
        return false;
    svc->dict.load(svc->data_dir);
    return true;
}

} /* extern "C" */
