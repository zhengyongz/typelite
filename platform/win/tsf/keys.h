/*
 * TypeLite TSF —— 系统按键 → 引擎 ABI 按键翻译（T-030b）
 *
 * 契约（im.h）：key 取 0x21~0x7E 可打印 ASCII 或 TLK_* 控制键；
 * 空格必须传 TLK_SPACE。
 *
 * 本地直通短路（不发 IPC，省管道往返）：
 *   - 功能键（F1~F12、Win、PrintScreen 等）：valid=false
 *   - Ctrl/Alt 组合（应用快捷键）：valid=false
 *   - 大写字母（Shift/CapsLock 产生，码表纯小写）：valid=false
 *   - 带修饰的空格（Shift+Space 等系统热键）：valid=false
 * 引擎吃或不吃的最终裁决仍由引擎返回（单一信号源），这里只做
 * 确定无意义的短路优化与格式翻译。
 */
#ifndef TYPELITE_TSF_KEYS_H
#define TYPELITE_TSF_KEYS_H

#include <windows.h>

#include <stdint.h>

namespace typelite {

struct TranslatedKey {
    bool valid;     /* false：该键与引擎无关，直接直通（不发 IPC） */
    uint32_t key;   /* im.h 约定的 key */
    uint32_t mods;  /* im.h 约定的 TLM_* */
};

/* wParam 为虚拟键码（VK_*）；翻译参考当前键盘修饰状态 */
TranslatedKey translate_key(WPARAM vk);

} /* namespace typelite */

#endif /* TYPELITE_TSF_KEYS_H */
