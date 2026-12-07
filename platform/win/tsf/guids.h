/*
 * TypeLite TSF —— 固定 GUID 声明（T-030b）
 * 随机生成后永久锁定：CLSID/Profile 一旦发布对外就不可再改
 *（用户系统注册表里存的是这些值）。
 *
 * 实例化策略：本头只声明；唯 guids-instance.cpp（含 initguid.h）
 * 生成实例；系统 GUID（各类 IID、CLSID_TF、GUID_TFCAT 前缀）由
 * uuid.lib 提供实例——两者不可交叉（多 TU initguid 或重复实例化会
 * 链接冲突）。
 */
#ifndef TYPELITE_TSF_GUIDS_H
#define TYPELITE_TSF_GUIDS_H

/* COM 类：TypeLite TSF 文本服务 */
DEFINE_GUID(CLSID_TypeLiteTSF, 0x7aa11396, 0x80a8, 0x45fc, 0xa9, 0x3f,
            0x74, 0xce, 0x72, 0x7b, 0x87, 0x9b);

/* TSF 语言配置文件（zh-CN 简体中文，T-030b 只注册这一个） */
DEFINE_GUID(GUID_TypeLiteProfile, 0xc4377563, 0x57b1, 0x4ed5, 0x9e, 0x4e,
            0x29, 0x72, 0xeb, 0xc9, 0x9b, 0xe4);

/* 显示名称（语言栏 / 输入法列表里看到的） */
#define TL_TSF_NAME_W L"TypeLite"

/* 注册的语言（zh-CN 简体中文） */
#define TL_TSF_LANGID 0x0804

#endif /* TYPELITE_TSF_GUIDS_H */
