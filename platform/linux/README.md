# 平台接入层 · Linux（阶段 2）
# 框架：ibus（2026-12-05 实测环境拍板，D-018；原 Fcitx5 方案基于错误假设作废）

## 技术路线
- **框架**：ibus 引擎（C，GObject/libibus-1.0），与 ibus-libpinyin 同路线
- **理由**：主力机（Ubuntu 24.04 GNOME）实际运行 ibus（极点五笔86 =
  ibus-table-wubi，拼音 = ibus-libpinyin）；接现有框架零系统改动，装上即用。
  im-config 里残留的 fcitx5 签名是 2025 年试装痕迹，机器上已无 Fcitx5。
- **候选窗**：ibus lookup table（框架自带候选 UI，GNOME 原生渲染，跟随
  光标/翻页/点击由框架托管——审查 R-115 结论同样适用：先用框架 UI，
  自绘列为 T-025 可选增强）

## 文件
| 文件 | 职责 |
|---|---|
| `typelite-ibus.c` | ibus 引擎：键值翻译（keysym→TLK_*/ASCII）、preedit/lookup table 渲染、commit、focus_out 清码 |
| `typelite.component.in` | ibus component 注册模板（CMake configure 生成，exec=用户级安装路径） |

## 布局（全部用户级，无 sudo 部署）
```text
~/.local/libexec/typelite-ibus-engine                                引擎二进制
~/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component 注册
~/.local/share/typelite/dict/*.tsv                                   码表（4 文件）
~/.local/share/typelite/{dict.json,config.json}                      学习/配置（可手工编辑）
```

## 构建（需 libibus-1.0-dev）
```sh
cmake -S . -B build -DTL_BUILD_IBUS=ON
cmake --build build
# 或一键部署：tools/install-user.sh
```

## 接入约定（与其他平台一致）
- 仅经 `im.h` C ABI 调用引擎，本层零输入逻辑
- 空格译为 `TLK_SPACE`（契约：0x20 保留）
- `tl_key` 返回 false = 本键转发应用（单一信号源）
- `TLA_COMMIT_PASS`（标点顶首选）= commit + 返回 FALSE 让键继续走
- Super/Hyper/Meta/CapsLock 状态一律直通（不劫持快捷键与大写英文）

## 已知限制（T-020b 待办）
- TLService 单实例共享全部输入上下文：focus_out 即清码防跨窗口串扰，
  切换应用时未上屏的编码会丢失（v1 取舍，后续如需每上下文独立状态需
  ABI v3 扩展会话句柄）
- TLA_COMMIT（编码区保留型）目前等价于 COMMIT_CLEAR（引擎暂无该场景）
