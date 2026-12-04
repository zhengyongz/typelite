/* tl-sendkey.c —— 调试注入器：直连 daemon 建输入上下文并注入按键
 * 用法：tl-sendkey <keys>   例：tl-sendkey wqvb\  （反斜杠+空格=空格键）
 * 编译：cc tl-sendkey.c -o tl-sendkey $(pkg-config --cflags --libs ibus-1.0)
 */
#include <ibus.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static gboolean key_done;

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s <keys>\n", argv[0]); return 1; }
    ibus_init();
    IBusBus *bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) { fprintf(stderr, "no ibus-daemon\n"); return 1; }

    IBusInputContext *ic = ibus_bus_create_input_context(bus, "tl-debug-ic");
    if (!ic) { fprintf(stderr, "create_input_context failed\n"); return 1; }
    ibus_input_context_set_capabilities(ic,
        IBUS_CAP_FOCUS | IBUS_CAP_PREEDIT_TEXT | IBUS_CAP_AUXILIARY_TEXT |
        IBUS_CAP_LOOKUP_TABLE | IBUS_CAP_PROPERTY);
    ibus_input_context_focus_in(ic);   /* 抢焦点，引擎 enable */
    usleep(200 * 1000);

    guint32 keysym;
    for (gint i = 0; argv[1][i]; i++) {
        char c = argv[1][i];
        if (c == '\\' && argv[1][i + 1] == ' ') { keysym = IBUS_space; i++; }
        else if (c == '\n' || c == '\r') { keysym = IBUS_Return; }
        else keysym = (guint32)c;
        /* 同步调用：daemon 把键递给当前引擎 */
        gboolean handled =
            ibus_input_context_process_key_event(ic, keysym, keysym - 0xff00U > 0x21 ? 0 : (keysym & 0xff) , 0);
        printf("key '%c' (0x%x) handled=%d\n", (keysym < 128 && keysym > 32) ? keysym : '?',
               keysym, handled);
        fflush(stdout);
        usleep(60 * 1000);
    }
    ibus_input_context_focus_out(ic);
    usleep(100 * 1000);
    return 0;
}
