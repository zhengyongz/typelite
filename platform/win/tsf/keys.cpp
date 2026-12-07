#include "keys.h"

#include "typelite/im.h"

namespace typelite {

TranslatedKey translate_key(WPARAM vk) {
    TranslatedKey t;
    t.valid = false;
    t.key = 0;
    t.mods = 0;

    /* 修饰键状态（GetKeyState 高位 = 按下；CapsLock 低位 = 锁定） */
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;

    /* Ctrl/Alt 组合 = 应用快捷键（复制/粘贴/切换标签…），一律直通 */
    if (ctrl || alt)
        return t;

    if (vk >= 'A' && vk <= 'Z') {
        /* 大写（Shift 或 CapsLock）不在码表，本地直通省一次往返 */
        if (shift != caps) /* XOR：实际产出大写 */
            return t;
        t.valid = true;
        t.key = (uint32_t)('a' + (vk - 'A'));
        return t;
    }

    if (vk >= '0' && vk <= '9') {
        t.valid = true;
        t.key = (uint32_t)vk;
        return t;
    }

    /* 可打印 ASCII（半角标点等）——Shift 产生的一排符号（!@#…）
     * 也在此列，交给引擎裁决（标点顶首选语义需要它们） */
    if (vk >= 0x21 && vk <= 0x7E) {
        t.valid = true;
        t.key = (uint32_t)vk;
        if (shift)
            t.mods |= TLM_SHIFT; /* 信息性携带，引擎自行取舍 */
        return t;
    }

    /* 空格：无修饰才进引擎（契约：必须传 TLK_SPACE） */
    if (vk == VK_SPACE) {
        if (shift)
            return t;
        t.valid = true;
        t.key = TLK_SPACE;
        return t;
    }

    /* 控制键映射 */
    if (shift)
        return t; /* 带修饰的控制键组合（Shift+方向=选择）直通 */

    switch (vk) {
    case VK_BACK:
        t.valid = true;
        t.key = TLK_BACKSPACE;
        break;
    case VK_ESCAPE:
        t.valid = true;
        t.key = TLK_ESCAPE;
        break;
    case VK_RETURN:
        t.valid = true;
        t.key = TLK_ENTER;
        break;
    case VK_TAB:
        t.valid = true;
        t.key = TLK_TAB;
        break;
    case VK_UP:
        t.valid = true;
        t.key = TLK_UP;
        break;
    case VK_DOWN:
        t.valid = true;
        t.key = TLK_DOWN;
        break;
    case VK_LEFT:
        t.valid = true;
        t.key = TLK_LEFT;
        break;
    case VK_RIGHT:
        t.valid = true;
        t.key = TLK_RIGHT;
        break;
    case VK_PRIOR: /* PageUp */
        t.valid = true;
        t.key = TLK_PAGE_UP;
        break;
    case VK_NEXT: /* PageDown */
        t.valid = true;
        t.key = TLK_PAGE_DOWN;
        break;
    case VK_HOME:
        t.valid = true;
        t.key = TLK_HOME;
        break;
    case VK_END:
        t.valid = true;
        t.key = TLK_END;
        break;
    default:
        break; /* F1~F12、Win、PrintScreen…：valid=false */
    }
    return t;
}

} /* namespace typelite */
