# TypeLite

自用五笔 86 · 拼音混输入法 · Windows / macOS / Linux —— 小巧、无广告、零联网。

> **一个输入框**：默认按五笔打（快），忘了码就在同一个窗里用拼音打（不丢状态、不切换）。
> 状态：阶段 1 进行中（引擎核心首版已通：真实极点数据 + 混输裁决 + imrepl 真打字）。台账：[STATE.md](STATE.md) · [TASKS.md](TASKS.md) · [DEVLOG.md](DEVLOG.md)

## 架构

一份 C++17 引擎 + 三份平台接入层，C ABI 是唯一边界：

```text
platform/  win:TSF · mac:InputMethodKit · linux:Fcitx5   ← 只转发按键、渲染候选
   │            （一律经 im.h C ABI 调用，接口即契约，当前 v2）
engine/    五笔查表 · 拼音切分 · 混输裁决 · 用户词典 · 配置   ← 全部输入逻辑
   │
dict/      人可读 TSV 码表/词库/音节表，运行期生成二进制缓存
```

混输判定（双路径并行 + 优先级裁决 + z 反查）的完整规格：
[docs/mixed-input.md](docs/mixed-input.md)

## 目录

```text
typelite/
├── engine/      引擎核心（C++17，零第三方依赖；include/typelite/im.h 为 C ABI 契约 v2）
├── imrepl/      终端驱动器——阶段 1 在终端里开发验证全部输入逻辑
├── tests/       零依赖冒烟测试
├── docs/        设计文档（mixed-input.md：混输判定规格——阶段 1 唯一真难点）
├── dict/        数据层：五笔/拼音 TSV 码表与音节表（格式与取码规则见 dict/README.md）
├── tools/       数据加工脚本（import_rime.py 等，见 tools/README.md）
└── platform/    三平台接入层（win:TSF / mac:IMKit / linux:Fcitx5，阶段 2~4）
```

## 构建与冒烟

CMake ≥ 3.16 + 任一 C++17 编译器：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure   # 冒烟（允许 ⚠ 不允许 ✗）
./build/imrepl/imrepl                         # 引擎终端驱动器（Ctrl+D 退出）
```

CI（建仓推送后生效）：三平台矩阵 + 严格告警（`-Werror`）+ ASan/UBSan 三个 job。

## 三条推进原则

1. **引擎先行**：全部输入逻辑先在 imrepl 里开发测透，平台层只当传声筒，三平台行为天然一致。
2. **数据先行**：码表 TSV 人可读改、可 diff；真实数据由 `tools/` 脚本从开源极点五笔86 码表（Apache-2.0）生成，源文件不入库、规则可重现。
3. **台账式推进**：TASKS / STATE / DEVLOG + 冒烟全过。

## 明确不做

云输入、云同步、账号、皮肤商城、热词推送、任何联网行为 ——「小巧无广告」靠减法。

## 许可

待拍板（候选：代码 MIT + 数据随源 Apache-2.0，见 STATE.md Q-001）；对外 README 中英双语在阶段 5（T-060）完成。
