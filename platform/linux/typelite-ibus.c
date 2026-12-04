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
 *   ~/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component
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

    /* 候选表 */
    if (r->candidate_count > 0) {
        ibus_lookup_table_clear(self->table);
        for (int i = 0; i < r->candidate_count; ++i) {
            IBusText *t = ibus_text_new_from_string(r->candidates[i].text);
            /* 反查/拼音路径把五笔码注释放候选后（打字顺带学码） */
            if (strncmp(r->candidates[i].comment, "W:", 2) == 0 &&
                r->candidates[i].source == TLC_SRC_PINYIN) {
                gchar buf[64];
                g_snprintf(buf, sizeof(buf), "%s  %s", r->candidates[i].text,
                           r->candidates[i].comment);
                IBusText *ct = ibus_text_new_from_string(buf);
                ibus_lookup_table_append_candidate(self->table, ct);
                g_object_unref(ct);
            } else {
                ibus_lookup_table_append_candidate(self->table, t);
            }
            g_object_unref(t);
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

    const gboolean handled = tl_key(self->svc, key, mods, &self->last);

    if (handled &&
        (self->last.action == TLA_COMMIT || self->last.action == TLA_COMMIT_CLEAR ||
         self->last.action == TLA_COMMIT_PASS)) {
        IBusText *t = ibus_text_new_from_string(self->last.commit_text);
        ibus_engine_commit_text(engine, t);
        g_object_unref(t);
    }

    if (handled)
        update_ui(engine);
    else
        update_ui(engine); /* 直通键也可能改变状态（无候选清码路径），统一刷新 */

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

    /* 修饰键组合（Shift 大写/Ctrl 快捷键等）交还应用/框架 */
    uint32_t mods = 0;
    if (state & IBUS_SHIFT_MASK)  mods |= TLM_SHIFT;
    if (state & IBUS_CONTROL_MASK) mods |= TLM_CTRL;
    if (state & IBUS_MOD1_MASK)    mods |= TLM_ALT;
    if (state & (IBUS_SUPER_MASK | IBUS_HYPER_MASK | IBUS_META_MASK |
                 IBUS_LOCK_MASK))
        return FALSE; /* Super/大写锁定：不打断（引擎 sees mods 0 但被我们拦下直通） */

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
        default: return FALSE; /* 功能键/F-键等 */
        }
    }

    return feed(engine, key, mods);
}

static void engine_reset(IBusEngine *engine)
{
    clear_composition(engine);
}

static void engine_focus_out(IBusEngine *engine)
{
    /* v1 限制：单 TLService 共享，切换焦点即清码（防跨应用串扰） */
    clear_composition(engine);
    ibus_engine_hide_lookup_table(engine);
    ibus_engine_hide_auxiliary_text(engine);
}

static void engine_enable(IBusEngine *engine)
{
    clear_composition(engine);
}

static void engine_disable(IBusEngine *engine)
{
    clear_composition(engine);
}

/* 候选鼠标点击（信号，非虚函数） */
static void candidate_clicked(IBusEngine *engine, guint index,
                              guint button G_GNUC_UNUSED,
                              guint state G_GNUC_UNUSED)
{
    if (index >= 9)
        return;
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
    if (!self->svc)
        g_warning("TypeLite: tl_open failed (dict missing at %s?) — inert mode",
                  data_dir);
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
    ibus_init();

    IBusBus *bus = ibus_bus_new();
    g_object_ref_sink(bus);
    g_signal_connect(bus, "disconnected", G_CALLBACK(ibus_disconnected), NULL);

    if (!ibus_bus_is_connected(bus)) {
        g_printerr("TypeLite: cannot connect to ibus-daemon "
                   "(set IBUS_ADDRESS, or let ibus-daemon launch me)\n");
        return 1;
    }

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
