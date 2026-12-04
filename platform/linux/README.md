# 平台接入层 · Linux（阶段 2）

## 技术路线
- **框架**：Fcitx5 addon（C++ 共享库，`libtypelite.so`）
- **候选窗**：**优先用 Fcitx5 框架自带 UI**（classic / waylandui / kimpanel），
  自绘 GTK 列为可选增强（2026-12-04 依审查 R-115 调整，见下）
- **开发环境**：`libfcitx5-dev`（候选窗走框架 UI 后无需 GTK 开发包；
  若做自绘增强再补 GTK）
- **目标系统**：Ubuntu 24.04（GNOME + Wayland，主力机先行）

## 候选窗路线说明（R-115）

Fcitx5 标准架构是 addon 实现 `InputMethodEngine`，把候选列表交给框架 UI 渲染——
框架已管好候选选择状态、高亮、翻页、跟随光标、Wayland 兼容。自绘 GTK 窗
等于和框架的候选状态机对着干，还要自行处理 GNOME/Wayland 下的一堆坑。

TypeLite 定位"小巧、无广告"：**阶段 2 先用框架自带 UI**，把自绘（自定义主题、
TLCandidateSource 分组分色等混输专属渲染）列为阶段 2.5 可选增强。此选择同时
降低阶段 2 工作量估算（原"几天~1 周"维持，但风险显著缩小）。

> 若框架 UI 无法满足混输渲染需求（如来源分色），届时以实测截图为准再评估自绘。

## 接入约定
- 仅通过 `engine/include/typelite/im.h`（v2）调用引擎，不 include 引擎内部头。
- 按键：Fcitx5 KeyEvent → `TLK_*` / ASCII 翻译；空格必须译为 `TLK_SPACE`。
- 候选窗渲染 `TLResult.candidates`（结构体数组：text/comment 固定格式/
  source/match），按 `TLAction.*` 提交文本；`comment` 按前缀解析，不得猜测。
- 返回值 false = 原样转发应用程序（单一信号源，无 TLA_PASS_THROUGH）。

## 为什么先做 Linux
开发调试环最快（addon 热加载、日志直看）、Fcitx5 文档最完善，
且是你的主力机——阶段 2 结束时 TypeLite 即进入真实日用。
