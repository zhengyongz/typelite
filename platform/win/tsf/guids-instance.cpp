/*
 * TypeLite TSF —— GUID 实例化唯一 TU（T-030b）
 * 唯一 include initguid.h 的翻译单元：实例化 guids.h 的自定义 GUID。
 * 刻意不 include msctf.h（系统 GUID 实例由 uuid.lib 提供，重复实例化
 * 会链接冲突）。
 */
#include <initguid.h>

#include "guids.h"
