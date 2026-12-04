/*
 * service.cpp —— 引擎主流程存放根（阶段 0 骨架存根，ABI v2）
 *
 * 阶段 1 将在此组织各模块的调用时序（规格：docs/mixed-input.md）：
 *   tl_key -> [编码串维护] -> 五笔查表 + 拼音切分/匹配（双路径并行）
 *           -> 混输裁决（完整五笔匹配优先，第 5 字母判拼音延长）
 *           -> 用户词典调整词序 -> 上屏决策（TLAction / allow_direct_commit）
 *
 * 当前存根行为：任何按键都返回 false（直通应用），out 全量覆写，
 * 使骨架在三个平台上均可安全空转，且严格满足 v2 覆写契约。
 */
#include <typelite/im.h>

#include <cstring>

struct TLService {
    char user_dir[512];
    char data_dir[512];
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
    return svc;
}

void tl_close(TLService *svc)
{
    delete svc;
}

bool tl_key(TLService *svc, uint32_t key, uint32_t mods, TLResult *out)
{
    (void)key; /* 存根未消费，阶段 1 接入混输状态机 */
    (void)mods;

    if (!out)
        return false;

    /* 覆写契约（ABI v2 第 6 条）：任何返回路径全量覆写，
     * 包括 svc == NULL 的失败路径 —— memset 提前到参数校验之前。 */
    memset(out, 0, sizeof(*out));
    out->action = TLA_NOTHING;
    out->mode   = TL_MODE_NONE;

    if (!svc)
        return false;

    (void)svc; /* 存根：一切按键直通（返回值单一信号源，R-114） */
    return false;
}

bool tl_reload(TLService *svc)
{
    return svc != nullptr;
}

} /* extern "C" */
