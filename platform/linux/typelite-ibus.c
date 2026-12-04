/*
 * typelite-ibus.c —— TypeLite 的 ibus 引擎（阶段 2 · T-020）
 *
 * 架构角色：平台接入层"传声筒"。按键翻译成 TLK_* / ASCII 喂给引擎 C ABI，
 * TLResult 渲染成 ibus 的 preedit / lookup table / commit。
 * 全部输入逻辑在 engine/ 核心（docs/mixed-input.md），本文件零输入逻辑。
 *
 * 已知限制（阶段 2 v1，见 TASKS T-020b）：TLService 单实例共享全部
 * 输入上下文，focus_out 时清编码串防止跨应用串扰——临时组合会丢失。
 *
 * 安装（用户级）：
 *   ~/.local/libexec/typelite-ibus-engine            本可执行
 *   ~/.local/share/ibus/component/typelite.xml      注册（registry 只认 .xml）
 *   ~/.local/share/typelite/dict/ 下四个 TSV         码表（tools/install-user.sh 同步）
 * 用户数据（学习/配置）：~/.local/share/typelite/
 */
#include <ibus.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <typelite/im.h>

#define TL_USER_DIR_SUFFIX ".local/share/typelite"

/* ------------------------------------------------------------------ */
/* 调试装备（TL_IBUS_DEBUG 编译开关，默认 OFF，release 零开销）        */
/* 开启方式：cmake -DTL_BUILD_IBUS=ON -DTL_IBUS_DEBUG=ON              */
/* ①飞行记录仪：追加写 ~/.local/share/typelite/engine-debug.log    */
/*   （spawn/连接/tl_open/焦点事件/每键 in/out，上限 TL_DBG_LOG_MAX） */
/* ②崩溃信号（SIGSEGV 等）处理器：打印 backtrace 后退出              */
/* 排障史：T-020a 首键 SIGSEGV 靠它定位（D-020 引用计数悬空指针）      */
/* ------------------------------------------------------------------ */
#ifdef TL_IBUS_DEBUG

#include <stdarg.h>
#include <unistd.h>
#include <signal.h>
#include <execinfo.h>

#define TL_DBG_LOG_MAX 400
static FILE *g_tldbg;
static int g_tldbg_n;

static void tldbg(const char *fmt, ...) G_GNUC_PRINTF(1, 2);
static void tldbg(const char *fmt, ...)
{
    if (!g_tldbg || g_tldbg_n >= TL_DBG_LOG_MAX)
        return;
    va_list ap;
    va_start(ap, fmt);
    ++g_tldbg_n;
    vfprintf(g_tldbg, fmt, ap);
    fputc('\n', g_tldbg);
    fflush(g_tldbg);
    va_end(ap);
}

static void tl_crash_handler(int sig)
{
    void *bt[32];
    int n = backtrace(bt, 32);
    if (g_tldbg) {
        fprintf(g_tldbg, "!!! CRASH sig=%d backtrace:\n", sig);
        backtrace_symbols_fd(bt, n, fileno(g_tldbg));
        fflush(g_tldbg);
    }
    _exit(128 + sig);
}

static void tl_debug_boot(void)
{
    gchar *dir = g_build_filename(g_get_home_dir(), TL_USER_DIR_SUFFIX, NULL);
    gchar *file = g_build_filename(dir, "engine-debug.log", NULL);
    g_mkdir_with_parents(dir, 0700);
    g_tldbg = fopen(file, "a");
    if (g_tldbg) {
        GDateTime *now = g_date_time_new_now_local();
        gchar *ts = g_date_time_format(now, "%F %T");
        fprintf(g_tldbg, "---- spawn pid=%ld at %s ----\n", (long)getpid(), ts);
        fflush(g_tldbg);
        g_free(ts);
        g_date_time_unref(now);
    }
    g_free(dir);
    g_free(file);

    int sigs[] = {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL};
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i)
        signal(sigs[i], tl_crash_handler);
}

#else /* !TL_IBUS_DEBUG：release 全部编译剔除 */

#define tldbg(...) ((void)0)
static void tl_debug_boot(void) {}

#endif /* TL_IBUS_DEBUG */

/* ------------------------------------------------------------------ */
/* GObject 样板                                                       */
/* ------------------------------------------------------------------ */

typedef struct _TypeLiteEngine TypeLiteEngine;
typedef struct _TypeLiteEngineClass TypeLiteEngineClass;

struct _TypeLiteEngine {
    IBusEngine parent;
    TLService *svc;      /* NULL = inert（dict 缺失时全部直通） */
    TLResult last;       /* 最近一次输出快照（渲染用） */
    IBusLookupTable *table;
};

struct _TypeLiteEngineClass {
    IBusEngineClass parent;
};

#define TYPE_TYPELITE_ENGINE (typelite_engine_get_type())
#define TYPELITE_ENGINE(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST((obj), TYPE_TYPELITE_ENGINE, TypeLiteEngine))

static void typelite_engine_class_init(TypeLiteEngineClass *klass);
static void typelite_engine_init(TypeLiteEngine *self);

G_DEFINE_TYPE(TypeLiteEngine, typelite_engine, IBUS_TYPE_ENGINE)

/* ------------------------------------------------------------------ */
/* 渲染                                                                */
/* ------------------------------------------------------------------ */

static const gchar *mode_label(TLMode m)
{
    switch (m) {
    case TL_MODE_WUBI:   return "[五笔]";
    case TL_MODE_PINYIN: return "[拼音]";
    case TL_MODE_LOOKUP: return "[反查]";
    default:             return "";
    }
}

/* 按 last 快照刷新 preedit（含模式指示）与候选表 */
static void update_ui(IBusEngine *engine)
{
    TypeLiteEngine *self = TYPELITE_ENGINE(engine);
    const TLResult *r = &self->last;

    /* preedit：模式指示 + 编码串（均为 ASCII，字节数==字符数） */
    if (r->preedit[0]) {
        gchar buf[96];
        g_snprintf(buf, sizeof(buf), "%s %s", mode_label(r->mode), r->preedit);
        IBusText *t = ibus_text_new_from_string(buf);
        ibus_text_append_attribute(
            t, IBUS_ATTR_TYPE_UNDERLINE, IBUS_ATTR_UNDERLINE_SINGLE,
            0, (guint)g_utf8_strlen(buf, -1));
        ibus_engine_update_preedit_text(engine, t, (guint)strlen(buf), TRUE);
        g_object_unref(t);
    } else {
        ibus_engine_hide_preedit_text(engine);
    }

    /* 候选表
     * 引用计数契约（ibus 1.5 实测源码）：ibus_lookup_table_append_candidate
     * 用 g_object_ref_sink——新建的浮动引用被表直接接管（计数不增、表持有）。
     * 因此 append 之后【禁止】unref；clear() 时由表统一释放。
     * （T-020a 排障：此前的 unref 使候选对象提前释放，表内存留悬空指针，
     *  update_lookup_table 序列化时 SIGSEGV——真机首键必崩的根因。）
     */
    if (r->candidate_count > 0) {
        ibus_lookup_table_clear(self->table);
        for (int i = 0; i < r->candidate_count; ++i) {
            const char *disp = r->candidates[i].text;
            gchar buf[64];
            /* 反查/拼音路径把五笔码注释放候选后（打字顺带学码） */
            if (strncmp(r->candidates[i].comment, "W:", 2) == 0 &&
                r->candidates[i].source == TLC_SRC_PINYIN) {
                g_snprintf(buf, sizeof(buf), "%s  %s", r->candidates[i].text,
                           r->candidates[i].comment);
                disp = buf;
            }
            IBusText *t = ibus_text_new_from_string(disp);
            ibus_lookup_table_append_candidate(self->table, t);
        }
        ibus_lookup_table_set_cursor_pos(self->table, (guint)r->highlighted);
        ibus_engine_update_lookup_table(engine, self->table, TRUE);
    } else {
        ibus_engine_hide_lookup_table(engine);
    }
}

/* 喂键 + 渲染 + 提交。返回值与 tl_key 一致；forward=本键转发给应用。 */
static gboolean feed(IBusEngine *engine, uint32_t key, uint32_t mods)
{
    TypeLiteEngine *self = TYPELITE_ENGINE(engine);

    if (!self->svc)
        return FALSE; /* inert 守卫（dict 缺失） */

    tldbg("feed: enter TL key=%#x mods=%#x", key, mods);
    const gboolean handled = tl_key(self->svc, key, mods, &self->last);
    tldbg("feed: tl_key ret=%d action=%d preedit='%s' cands=%d",
          handled, self->last.action, self->last.preedit,
          self->last.candidate_count);

    if (handled &&
        (self->last.action == TLA_COMMIT || self->last.action == TLA_COMMIT_CLEAR ||
         self->last.action == TLA_COMMIT_PASS)) {
        IBusText *t = ibus_text_new_from_string(self->last.commit_text);
        ibus_engine_commit_text(engine, t);
        g_object_unref(t);
    }

    tldbg("feed: pre-update_ui");
    if (handled)
        update_ui(engine);
    else
        update_ui(engine); /* 直通键也可能改变状态（无候选清码路径），统一刷新 */
    tldbg("feed: post-update_ui");

    /* COMMIT_PASS：已上屏，本键继续转发应用（返回 FALSE） */
    if (handled && self->last.action == TLA_COMMIT_PASS)
        return FALSE;
    return handled;
}

static void clear_composition(IBusEngine *engine)
{
    if (!TYPELITE_ENGINE(engine)->svc)
        return;
    tl_key(TYPELITE_ENGINE(engine)->svc, TLK_ESCAPE, 0,
           &TYPELITE_ENGINE(engine)->last);
    update_ui(engine);
}

/* ------------------------------------------------------------------ */
/* IBusEngine 虚函数                                                   */
/* ------------------------------------------------------------------ */

static gboolean process_key_event(IBusEngine *engine, guint keyval,
                                  guint keycode G_GNUC_UNUSED,
                                  guint state)
{
    if (state & IBUS_RELEASE_MASK)
        return FALSE;

    tldbg("key in: keyval=%#x state=%#x", keyval, state);

    /* 修饰键组合（Shift 大写/Ctrl 快捷键等）交还应用/框架 */
    uint32_t mods = 0;
    if (state & IBUS_SHIFT_MASK)  mods |= TLM_SHIFT;
    if (state & IBUS_CONTROL_MASK) mods |= TLM_CTRL;
    if (state & IBUS_MOD1_MASK)    mods |= TLM_ALT;
    if (state & (IBUS_SUPER_MASK | IBUS_HYPER_MASK | IBUS_META_MASK |
                 IBUS_LOCK_MASK)) {
        tldbg("direct: super/hyper/meta/lock -> pass");
        return FALSE; /* Super/大写锁定：不打断（引擎 sees mods 0 但被我们拦下直通） */
    }

    /* 键值翻译：X11 keysym → TLK_* / ASCII（契约：0x20 保留，空格必须传 TLK_SPACE） */
    uint32_t key = 0;
    if (keyval == IBUS_space) {
        key = TLK_SPACE;
    } else if (keyval >= 0x21 && keyval <= 0x7e) {
        key = keyval; /* 字母 a-z / 数字 1-9 / 标点 ; ' 等 */
    } else {
        switch (keyval) {
        case IBUS_Return:
        case IBUS_KP_Enter:  key = TLK_ENTER; break;
        case IBUS_BackSpace: key = TLK_BACKSPACE; break;
        case IBUS_Escape:    key = TLK_ESCAPE; break;
        case IBUS_Tab:       key = TLK_TAB; break;
        case IBUS_Left:      key = TLK_LEFT; break;
        case IBUS_Right:     key = TLK_RIGHT; break;
        case IBUS_Up:        key = TLK_UP; break;
        case IBUS_Down:      key = TLK_DOWN; break;
        case IBUS_Prior:     key = TLK_PAGE_UP; break;
        case IBUS_Next:      key = TLK_PAGE_DOWN; break;
        default:
            tldbg("direct: unhandled keyval -> pass");
            return FALSE; /* 功能键/F-键等 */
        }
    }

    const gboolean handled = feed(engine, key, mods);
    const TypeLiteEngine *self = TYPELITE_ENGINE(engine);
    tldbg("key out: TL=%#x handled=%d action=%d preedit='%s' cands=%d\"%s\"",
          key, handled, self->last.action, self->last.preedit,
          self->last.candidate_count, self->last.commit_text);
    return handled;
}

static void engine_reset(IBusEngine *engine)
{
    tldbg("event: reset");
    clear_composition(engine);
}

static void engine_focus_in(IBusEngine *engine)
{
    (void)engine;
    tldbg("event: focus_in");
}

static void engine_focus_out(IBusEngine *engine)
{
    tldbg("event: focus_out");
    /* v1 限制：单 TLService 共享，切换焦点即清码（防跨应用串扰） */
    clear_composition(engine);
    ibus_engine_hide_lookup_table(engine);
    ibus_engine_hide_auxiliary_text(engine);
}

static void engine_enable(IBusEngine *engine)
{
    tldbg("event: enable");
    clear_composition(engine);
}

static void engine_disable(IBusEngine *engine)
{
    tldbg("event: disable");
    clear_composition(engine);
}

/* 候选鼠标点击（信号，非虚函数） */
static void candidate_clicked(IBusEngine *engine, guint index,
                              guint button G_GNUC_UNUSED,
                              guint state G_GNUC_UNUSED)
{
    if (index >= 9)
        return;
    tldbg("candidate_clicked: index=%u", index);
    /* 引擎数字选词即提交（与键盘 1-9 完全同一路径） */
    feed(engine, '1' + (uint32_t)index, 0);
}

/* ------------------------------------------------------------------ */
/* GObject 生命周期                                                    */
/* ------------------------------------------------------------------ */

static void typelite_engine_init(TypeLiteEngine *self)
{
    gchar *user_dir =
        g_build_filename(g_get_home_dir(), ".local/share/typelite", NULL);
    gchar *data_dir =
        g_build_filename(g_get_home_dir(), ".local/share/typelite/dict", NULL);
    g_mkdir_with_parents(user_dir, 0700);

    self->svc = tl_open(user_dir, data_dir);
    if (!self->svc) {
        g_warning("TypeLite: tl_open failed (dict missing at %s?) — inert mode",
                  data_dir);
        tldbg("init: tl_open FAILED (inert) user=%s data=%s", user_dir, data_dir);
    } else {
        tldbg("init: tl_open ok user=%s data=%s", user_dir, data_dir);
    }
    self->table = ibus_lookup_table_new(10, 0, TRUE, TRUE);
    g_object_ref_sink(self->table);

    g_signal_connect(self, "candidate-clicked",
                     G_CALLBACK(candidate_clicked), NULL);

    memset(&self->last, 0, sizeof(self->last));
    g_free(user_dir);
    g_free(data_dir);
}

static void typelite_engine_dispose(GObject *obj)
{
    TypeLiteEngine *self = TYPELITE_ENGINE(obj);
    g_clear_object(&self->table);
    G_OBJECT_CLASS(typelite_engine_parent_class)->dispose(obj);
}

static void typelite_engine_finalize(GObject *obj)
{
    TypeLiteEngine *self = TYPELITE_ENGINE(obj);
    if (self->svc)
        tl_close(self->svc); /* 学习词典落盘 */
    G_OBJECT_CLASS(typelite_engine_parent_class)->finalize(obj);
}

static void typelite_engine_class_init(TypeLiteEngineClass *klass)
{
    GObjectClass *gklass = G_OBJECT_CLASS(klass);
    gklass->dispose = typelite_engine_dispose;
    gklass->finalize = typelite_engine_finalize;

    IBusEngineClass *eklass = IBUS_ENGINE_CLASS(klass);
    eklass->process_key_event = process_key_event;
    eklass->reset = engine_reset;
    eklass->focus_in = engine_focus_in;
    eklass->focus_out = engine_focus_out;
    eklass->enable = engine_enable;
    eklass->disable = engine_disable;
}

/* ------------------------------------------------------------------ */
/* main：DBus 服务                                                     */
/* ------------------------------------------------------------------ */

static void ibus_disconnected(GObject *obj G_GNUC_UNUSED,
                              gpointer data G_GNUC_UNUSED)
{
    g_debug("ibus disconnected, exiting");
    ibus_quit();
}

int main(int argc, char **argv)
{
    (void)argc; /* ibus_init 自处理；不接 CLI 参数 */
    (void)argv;
    tl_debug_boot(); /* TL_IBUS_DEBUG 时挂飞行记录仪+崩溃捕获，release 空函数 */
    ibus_init();

    IBusBus *bus = ibus_bus_new();
    g_object_ref_sink(bus);
    g_signal_connect(bus, "disconnected", G_CALLBACK(ibus_disconnected), NULL);

    if (!ibus_bus_is_connected(bus)) {
        g_printerr("TypeLite: cannot connect to ibus-daemon "
                   "(set IBUS_ADDRESS, or let ibus-daemon launch me)\n");
        tldbg("main: bus NOT connected -> exit");
        return 1;
    }
    tldbg("main: bus connected");

    IBusFactory *factory = ibus_factory_new(ibus_bus_get_connection(bus));
    g_object_ref_sink(factory);
    ibus_factory_add_engine(factory, "typelite", TYPE_TYPELITE_ENGINE);

    if (!ibus_bus_request_name(bus, "org.freedesktop.IBus.TypeLite", 0)) {
        g_printerr("TypeLite: request DBus name failed\n");
        return 1;
    }

    g_debug("typelite-ibus-engine started");
    ibus_main();
    return 0;
}
