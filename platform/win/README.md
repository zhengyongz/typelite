# 平台接入层 · Windows（阶段 3，T-030）

## 架构（D-021 已拍板：server + IPC）

```
[Chrome / 微信 / Office / 每个宿主应用进程]
  typelite-tsf.dll    按键捕获 → IPC → 组合串 / 候选窗自绘 / 上屏
        │  \\.\pipe\typelite-v1（同步短往返，失败即直通不卡应用）
  typelite-server.exe  单实例引擎宿主（登录自启；用户词典单写者）
        └─ tl_open(user_dir, data_dir) —— 引擎零改动复用
```

为什么进程外宿主（不是 DLL 内直连引擎）：词典冷启 0.45s × 每应用
进程、内存 ×N、多应用学习 dict.json 互相覆盖丢数据；Weasel 同款
架构（已通读源码，见 STATE D-021）。

## 组件与进度

- [x] `proto.h` —— IPC wire 契约 v1（定长 POD 直传，static_assert
      编译期锁布局；PING/KEY/RELOAD/SHUTDOWN）
- [x] `server.cpp` —— typelite-server.exe（单实例、管道多连接线程、
      引擎全局锁串行、SHUTDOWN 持久化退出）
- [x] `tsf-probe.cpp` —— 探针（断言冒烟 / --ping / -i 交互；自动拉起
      与关停 server；ctest 集成）
- [x] `tsf/` —— TSF 文本服务 DLL（T-030b）：COM 四件套导出
      （exports.def）、ITfTextInputProcessor 生命周期、按键 sink
      （Test 即执行 + pending 去重）、内嵌组合串（EditSession 四类）、
      HKCU 免管理员注册、IPC 客户端（overlapped 超时直通保护）
- [x] `tsf-register-check.cpp` —— 注册冒烟工具（CI 无头跑：
      LoadLibrary → DllRegisterServer → HKCU 断言 → 注销清理断言）
- [ ] 候选窗自绘（T-030c）
- [ ] 安装/卸载与登录自启（T-030d，真机端到端验收）

## 技术路线

- **框架**：TSF（Text Services Framework）COM 服务器——现代接口，
  UWP/Office 兼容所必需；不走 IMM32 老接口
- **候选窗**：普通自绘 Win32 窗口（GDI 双缓冲，D-021 拍板 MVP 路线；
  不实现 ITfUIElement——桌面应用全覆盖，UWP 场景 T-035 观察），
  永不抢焦点（TSF 无框架级候选窗，自绘是 Windows 侧必然）
- **按键流**：OnTestKeyDown 即执行 + pending 去重（Weasel 验证过的
  模式，兼容 QQ 只发 OnKeyDown / Word 多次 OnTestKeyDown 怪癖）
- **安装**：T-030d 定案（HKCU 用户级注册，免管理员；NSIS 与脚本
  二选一）
- **参考实现**：小狼毫（Weasel，MIT）TSF 前端——已通读，架构采纳

## 已知天坑（提前备案）

- COM 生命周期/引用计数；TSF 激活重入（UWP 沙箱、Office 特殊行为）
- 每键 IPC 往返预算毫秒级；server 无响应时按键直通（永不卡应用）
- HKCU 用户级 COM/Profile 注册需真机实证 CTF 认账（T-030d 验证项）
- 用户最低配置目标：1366×768（Win10 中文版，与现有 Windows 机一致）

## 接入约定

与 linux/mac 相同：仅经 `im.h`（v2.2）C ABI 调用引擎，逻辑零重复。
空格译为 `TLK_SPACE`（Windows 空格常被系统层截获，须在到达 IM 前完
成转换）；`TLCandidate.comment` 按固定格式前缀解析，不得猜测；
`tl_key` 返回 false（wire 响应头 `eaten=0`）= 原样转发（单一信号源）。
