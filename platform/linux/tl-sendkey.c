/* tl-sendkey.c —— 开发期按键注入器（T-020a 排障引入）
 * 用途：无 GUI 复现/验证引擎运行时行为——直连用户会话 ibus-daemon，
 * 自建 InputContext 并 FocusIn + ProcessKeyEvent 注入键盘事件，
 * 全链路覆盖 update_ui / update_lookup_table（D-020 崩溃正是
 * 只编译不运行的冒烟盲区）；捕获 commit-text 信号显示实际上屏结果。
 * 用法：IBUS_ADDRESS=... tl-sendkey 'wqvb\ '   （\ =转义空格）
 * 编译：随 TL_BUILD_IBUS=ON 构建；独立编译：
 *   cc tl-sendkey.c -o tl-sendkey $(pkg-config --cflags --libs ibus-1.0)
 */
#include <ibus.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void on_raw_signal(GDBusConnection *c G_GNUC_UNUSED,
                           const gchar *sender G_GNUC_UNUSED,
                           const gchar *obj_path G_GNUC_UNUSED,
                           const gchar *iface G_GNUC_UNUSED, const gchar *member,
                           GVariant *params G_GNUC_UNUSED, gpointer u G_GNUC_UNUSED)
{
    if (g_strcmp0(member, "CommitText") == 0) {
        GVariant *v = NULL;
        g_variant_get(params, "(v)", &v);
        IBusText *text = IBUS_TEXT(ibus_serializable_deserialize(v));
        g_variant_unref(v);
        printf("  COMMIT:「%s」\n", ibus_text_get_text(text));
        if (g_object_is_floating(text)) {
            g_object_ref_sink(text);
            g_object_unref(text);
        } else {
            g_object_unref(text);
        }
    } else {
        printf("  [raw] %s\n", member);
    }
    fflush(stdout);
}

static void on_g_signal(GDBusProxy *proxy G_GNUC_UNUSED, gchar *sender,
                       gchar *name, gchar *path G_GNUC_UNUSED,
                       GVariant *params G_GNUC_UNUSED, gpointer u G_GNUC_UNUSED)
{
    printf("  [g-signal] %s from %s\n", name, sender);
    fflush(stdout);
}

static void on_commit(IBusInputContext *ic G_GNUC_UNUSED,
                      IBusText *text, gpointer u G_GNUC_UNUSED)
{
    printf("  COMMIT:「%s」\n", ibus_text_get_text(text));
    fflush(stdout);
}

static void on_preedit(IBusInputContext *ic G_GNUC_UNUSED, IBusText *text,
                       guint pos, gboolean visible G_GNUC_UNUSED,
                       gpointer u G_GNUC_UNUSED)
{
    printf("  preedit:「%s」 pos=%u\n", ibus_text_get_text(text), pos);
    fflush(stdout);
}

static gboolean quit_main_loop(gpointer ml)
{
    g_main_loop_quit((GMainLoop *)ml);
    return G_SOURCE_REMOVE;
}

/* 阻塞跑真主循环（与 GTK 同款派发路径） */
static void drain_blocking(guint ms)
{
    GMainLoop *ml = g_main_loop_new(NULL, FALSE);
    g_timeout_add(ms, quit_main_loop, ml);
    g_main_loop_run(ml);
    g_main_loop_unref(ml);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s <keys>\n", argv[0]); return 1; }
    ibus_init();
    IBusBus *bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) { fprintf(stderr, "no ibus-daemon\n"); return 1; }

    IBusInputContext *ic = ibus_bus_create_input_context(bus, "tl-debug-ic");
    if (!ic) { fprintf(stderr, "create_input_context failed\n"); return 1; }
    g_signal_connect(ic, "commit-text", G_CALLBACK(on_commit), NULL);
    g_signal_connect(ic, "update-preedit-text", G_CALLBACK(on_preedit), NULL);
    g_signal_connect(ic, "g-signal", G_CALLBACK(on_g_signal), NULL);
    /* 裸订阅（GObject 代理层的备用直通路径，排障用） */
    GDBusConnection *conn = ibus_bus_get_connection(bus);
    g_dbus_connection_signal_subscribe(conn, NULL, "org.freedesktop.IBus.InputContext",
        NULL, g_dbus_proxy_get_object_path((GDBusProxy *)ic), NULL,
        G_DBUS_SIGNAL_FLAGS_NONE, on_raw_signal, NULL, NULL);
    ibus_input_context_set_capabilities(ic,
        IBUS_CAP_FOCUS | IBUS_CAP_PREEDIT_TEXT | IBUS_CAP_AUXILIARY_TEXT |
        IBUS_CAP_LOOKUP_TABLE | IBUS_CAP_PROPERTY);
    ibus_input_context_focus_in(ic);   /* 抢焦点，引擎 enable */
    /* ibus≥1.5.29：daemon 缓冲 process 期间产生的 commit/forward 信号，
     * 须置 post_process 模式并在每次按键后取回（GTK IM 模块同款机制） */
    ibus_input_context_set_post_process_key_event(ic, TRUE);
    drain_blocking(200);

    guint32 keysym;
    printf("ic=%s conn=%s\n", g_dbus_proxy_get_object_path((GDBusProxy *)ic),
           g_dbus_connection_get_unique_name(conn));
    for (gint i = 0; argv[1][i]; i++) {
        char c = argv[1][i];
        if (c == '\\' && argv[1][i + 1] == ' ') { keysym = IBUS_space; i++; }
        else if (c == '\n' || c == '\r') { keysym = IBUS_Return; }
        else keysym = (guint32)c;
        /* 同步调用：daemon 把键递给当前引擎 */
        gboolean handled = ibus_input_context_process_key_event(ic, keysym, 0, 0);
        ibus_input_context_post_process_key_event(ic); /* 取回 commit 信号 */
        printf("key '%c' (0x%x) handled=%d\n",
               (keysym < 128 && keysym > 32) ? (char)keysym : ' ', keysym, handled);
        fflush(stdout);
        /* 阻塞跑 150ms 真主循环（与 GTK 同款派发路径） */
        drain_blocking(150);
    }
    ibus_input_context_focus_out(ic);
    drain_blocking(400);
    return 0;
}
