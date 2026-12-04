/*
 * TypeLite 引擎公共接口（C ABI）—— v2 草案
 * ============================================================
 * 这是三个平台接入层（Windows TSF / macOS IMKit / Linux Fcitx5）
 * 与引擎之间的【唯一】边界。全部输入逻辑在引擎内部完成；
 * 平台层只做三件事：
 *
 *   1. 捕获按键            -> tl_key()
 *   2. 按 TLResult 渲染     -> 候选窗 / 编码区
 *   3. 按 TLAction 上屏     -> 应用程序
 *
 * 跨语言说明：C ABI 使 ObjC / Swift / C++ / COM 各接入层无需 C++ 编译
 * 环境即可调用；所有返回数据写入调用方提供的 TLResult 结构体（定长
 * 内嵌缓冲），跨边界不产生需要 free 的指针——三平台接入层零内存管理负担。
 *
 * v1 -> v2 修订（2026-12-04，依据 2026-12-03 只读审查 R-103/106/108~114
 * 与附录 A.3，一次改完避免接入层引用中间版本）：
 *   1. 候选改为 TLCandidate 结构体数组（带来源/匹配类型，混输渲染必需）
 *   2. TLResult 增加 mode（五笔/拼音/反查判定）与 allow_direct_commit
 *   3. tl_open 增加 data_dir 参数（码表数据目录入口）
 *   4. 空格统一传 TLK_SPACE；0x20 保留不可传
 *   5. 明确 UTF-8 字符边界截断契约
 *   6. tl_key 任何路径（含失败路径）全量覆写 out，兑现 v1 承诺
 *   7. 删除 TLA_PASS_THROUGH：直通语义只由返回值 false 表达（单一信号源）
 *   8. comment 固定格式约定（平台层必须按格式解析，不得猜测）
 *   9. z 键引导拼音反查语义写进契约（详见 docs/mixed-input.md）
 *
 * v2 → v2.1（2026-12-04）：新增 TLA_COMMIT_PASS（标点顶首选：上屏
 * 且本键转发）——真实码表导入后实现阶段 1 时发现的必要动作。
 *
 * v2.1 → v2.2（2026-12-04，T-008 落地）：新增用户词典管理三入口
 * tl_user_add / tl_user_delete / tl_user_block（纯追加，不改已有
 * 结构与函数）。用户数据文件规格见 docs/userdata.md。
 */
#ifndef TYPELITE_IM_H
#define TYPELITE_IM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ===== 按键编码 =====
 * key 取值 0x21~0x7E：可打印 ASCII 字符（a~z、数字、符号）。
 * 其它值必须为下列控制键之一。原始系统键由平台层翻译为本表再传入。
 *
 * 空格约定：空格必须传 TLK_SPACE，0x20 为保留值不可作为 key 传入
 * （平台层需在空格到达引擎前完成到 TLK_SPACE 的转换）。 */
enum {
    TLK_NONE = 0,
    TLK_BACKSPACE = 0x10000, /* 退格 */
    TLK_ESCAPE,              /* 取消当前输入 */
    TLK_SPACE,               /* 空格：选首选/上屏 */
    TLK_ENTER,               /* 回车：编码原样上屏 */
    TLK_TAB,
    TLK_UP, TLK_DOWN, TLK_LEFT, TLK_RIGHT, /* 候选翻选 */
    TLK_PAGE_UP, TLK_PAGE_DOWN,            /* 候选翻页 */
    TLK_HOME, TLK_END
};

/* 修饰键掩码（可组合） */
enum {
    TLM_SHIFT = 1u << 0,
    TLM_CTRL  = 1u << 1,
    TLM_ALT   = 1u << 2
};

/* 引擎对一次按键的动作指令（告诉平台层接下来做什么）。
 * 注意 v2 起没有 TLA_PASS_THROUGH：引擎不处理该键仅由 tl_key 的
 * 返回值 false 表达，action 不再承载该语义。
 * v2.1 新增 TLA_COMMIT_PASS：标点/符号顶首选场景——上屏 commit_text
 * 【且本键同时原样转发】给应用程序。 */
typedef enum {
    TLA_NOTHING = 0,   /* 不上屏：仅按 TLResult 更新编码区/候选窗显示 */
    TLA_COMMIT,        /* 上屏 commit_text，编码区保留（连续上屏场景） */
    TLA_COMMIT_CLEAR,  /* 上屏 commit_text 并清空编码区（完成一次输入） */
    TLA_COMMIT_PASS    /* 上屏 commit_text 且本键原样转发应用（标点顶首选） */
} TLAction;

/* 当前输入模式（混输判定结果，编码区显示与候选分组的依据）。
 * 判定算法与状态机规格：docs/mixed-input.md。 */
typedef enum {
    TL_MODE_NONE = 0,  /* 空闲：无编码串 */
    TL_MODE_WUBI,      /* 编码串判定为五笔 */
    TL_MODE_PINYIN,    /* 编码串判定为拼音（混输自动降级或长串拼音） */
    TL_MODE_LOOKUP     /* z 引导的拼音反查（候选注释附五笔码） */
} TLMode;

/* 候选来源标记：平台层据此分组/分色渲染（混输必须）。 */
typedef enum {
    TLC_SRC_WUBI = 0,  /* 来自五笔码表 */
    TLC_SRC_PINYIN,    /* 来自拼音词表 */
    TLC_SRC_BOTH       /* 同一词两条路径都命中（如"你好"= wqvb 与 nihao） */
} TLCandidateSource;

/* 候选匹配类型：决定该候选能否参与"空格直上屏"。 */
typedef enum {
    TLC_MATCH_EXACT = 0, /* 精确命中：单字全码/词组四码/拼音整词 */
    TLC_MATCH_PREFIX     /* 前缀命中：简码、拼音未切完（需选词确认） */
} TLCandidateMatch;

#define TL_MAX_CANDIDATES 10

/* 单个候选。
 * comment 固定格式（平台层必须按前缀解析，不得自行猜测）：
 *   "W:wqvb"     —— 五笔全码
 *   "W简:wg"     —— 五笔简码（一/二/三级简码）
 *   "P:zhon guo" —— 拼音串（音节间以单空格分隔）
 *   "W:wdt"      —— 反查模式（TL_MODE_LOOKUP）下附目标字的五笔全码 */
typedef struct {
    char text[32];             /* 候选词正文，UTF-8 */
    char comment[32];          /* 注释，固定格式如上 */
    TLCandidateSource source;  /* 来源 */
    TLCandidateMatch  match;   /* 匹配类型 */
} TLCandidate;

/* 一次按键的完整输出。
 * 覆写契约：只要 out != NULL，tl_key 在【任何返回路径】（包括
 * svc == NULL、返回 false 的路径）返回时都将其全量覆写为确定值，
 * 含各字符串的 NUL 结尾——平台层无需 memset，也不需关心残留状态。
 * out == NULL 时返回 false，不做任何事。
 *
 * UTF-8 契约：所有字符串恒为合法 UTF-8。放不下时在【字符边界】截断
 * （不得截出半个多字节字符），且截断后仍保证 NUL 结尾。
 * 容量参考（UTF-8 汉字 3 字节）：commit_text[64] 最多 21 字、
 * candidates[i].text[32] 最多 10 字、comment 同理。连续上屏拼接的
 * 长度上限由此决定，超长由引擎分段。 */
typedef struct {
    /* 待上屏文本，action == TLA_COMMIT* 时有效 */
    char commit_text[64];

    /* 编码区显示串：原始编码（如 "wqvb"）或拼音切分展示（如 "zhon guo"） */
    char preedit[64];

    /* 当前混输判定模式（编码区模式指示灯） */
    TLMode mode;

    /* 候选列表。未启用候选时 candidate_count == 0。 */
    TLCandidate candidates[TL_MAX_CANDIDATES];
    int   candidate_count;
    int   highlighted;        /* 当前高亮（空格将选择的候选）下标 */

    /* 简码/整词可否空格直上屏（QQ五笔手感：四码唯一、一级简码直上） */
    bool allow_direct_commit;

    TLAction action;
} TLResult;

typedef struct TLService TLService;

/*
 * 启动引擎。两个目录参数都必须已存在（安装器/平台层负责创建），
 * 任一为 NULL 或空串则失败返回 NULL：
 *
 *   user_dir —— 用户数据目录：配置、用户词典（可写）
 *   data_dir —— 系统数据目录：dict/ 四个码表/音节文件所在（只读）
 *
 * 每个平台接入层进程持有一个 TLService 实例即可。
 */
TLService *tl_open(const char *user_dir, const char *data_dir);

/* 关闭引擎：持久化用户词典、释放资源。NULL 安全。 */
void tl_close(TLService *svc);

/*
 * 处理一次按键（引擎的全部逻辑入口）。
 * 返回值（单一信号源）：
 *   true  = 引擎已消费该键（action 为 NOTHING 时也已更新显示状态）；
 *   false = 该键与引擎无关，平台层应原样转发给应用程序
 *           （此时 out 仍被全量覆写为"无动作"确定值，见覆写契约）。
 *
 * z 键语义（详见 docs/mixed-input.md）：编码串以 'z' 开头且其后为
 * 合法拼音时，引擎进入 TL_MODE_LOOKUP 反查：按拼音出候选，候选
 * comment 附该字/词的五笔码。"忘码时最自然的动作"，三平台一致转发。
 */
bool tl_key(TLService *svc, uint32_t key, uint32_t mods, TLResult *out);

/* 重载配置与词典（用户修改配置/码表/词典文件后热生效）。 */
bool tl_reload(TLService *svc);

/* ===== 用户词典管理（v2.2 新增；文件规格 docs/userdata.md） ===== */

/*
 * 自造词入库：五笔码按取码四档规则从各字全码派生（任一字无全码则失败，
 * 不硬造）；拼音串由各字最高频拼音拼接（可选，缺失则仅五笔路径可查）。
 * 立即可查、立即落盘；重复添加幂等成功。text 为纯 CJK 2 字及以上。
 */
bool tl_user_add(TLService *svc, const char *text);

/* 删除自造词（仅用户自造词，不动基础码表）。存在并删除返回 true。 */
bool tl_user_delete(TLService *svc, const char *text);

/*
 * 屏蔽候选词：该词不再出现在任何候选中（基础码表词条亦适用），
 * 同时从学习表移除。解除屏蔽：编辑 user/dict.json 的 blocked 数组
 * 后 tl_reload。
 */
bool tl_user_block(TLService *svc, const char *text);

#ifdef __cplusplus
}
#endif

#endif /* TYPELITE_IM_H */
