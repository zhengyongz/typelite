# DEVLOG.md —— 开发日志

> 倒序追加。im.h（C ABI 契约）每次修订必须在此登记一条。

## 2026-12-04 · 审查处置 + ABI v2 修订（止步于确认线）

收到 2026-12-03 workbuddy 只读审查报告（R-101~116 + 附录 A 需求澄清），按"完善资料、不动开发"边界逐条处置：

- **im.h v1 → v2 一次性修订（9 项，审查第五节全集）**：
  ① 候选数组结构体化 `TLCandidate{text,comment,source,match}`，来源/匹配类型进契约（R-103/R-109）；
  ② `TLResult` 增加 `mode`（WUBI/PINYIN/LOOKUP 判定）与 `allow_direct_commit`；
  ③ `tl_open(user_dir, data_dir)` 码表目录入参（R-106）；
  ④ 空格统一 `TLK_SPACE`，0x20 保留（R-110）；
  ⑤ UTF-8 字符边界截断契约 + 容量参考（R-111）；
  ⑥ **任何返回路径全量覆写 out**（R-108）；
  ⑦ 删除 `TLA_PASS_THROUGH`，false=直通单一信号源（R-114）；
  ⑧ comment 固定格式 `W:` / `W简:` / `P:`（R-109）；
  ⑨ z 键反查语义入契约（附录 A.3.5）。
- **新增 docs/mixed-input.md**：混输判定完整规格——需求三层定位（L2"一个输入框"为真痛点）、双路径并行 + 优先级裁决状态机（4/32 上限、第 5 字母降级）、msime 设计原话、tier 分层 + 层内评分公式（freq_norm × (1+λ·user_freq)，λ=0.5 起步）、z 反查、第五码顶屏互斥说明、ABI 映射速查表、8 个验收用例。
- **dict/README.md 更正**：① ≥5 字词取码规则（前三字+末字各首码，"中华人民共和国=KWWL"）、词组码恒 4 码断言（R-104）；② 频度跨表可比语义 + log10 归一化 + 锚点对齐规则（R-107）；③ 数据源改 `KyleBing/rime-wubi86-jidian`（极点，Apache-2.0），更正 rime-wubi=LGPL-3.0 非 GPL 的事实错误（R-102/附录 A.1）；④ 许可段落降为"候选方案非结论"（L1）；⑤ 同字多码行（`工 a`/`工 aaa`）处理约定。
- **service.cpp / imrepl / 冒烟**：存根适配 v2（memset 提前兑现 R-108 覆写契约；tl_open 两参数）；imrepl 退出键 q→Ctrl+D（R-113）、旧式 cast 改 static_cast（R-112 顺带）、空行跳过；test_engine_stub.cpp 补契约 B（svc==NULL 路径全量覆写）与契约 C（out==NULL）用例、mode/allow_direct_commit/candidates[i] 断言。
- **CI**：三平台矩阵之外新增 strict（-Werror 严格告警集）与 asan+ubsan 两个 job（R-112）。
- **平台路线**：Linux 候选窗改"Fcitx5 框架 UI 优先、自绘 T-025 后置"；macOS 补 IMKCandidates 优先；Windows 注明 TSF 自绘候选窗属必然（R-115）。
- **台账**：STATE 新增 D-007~D-010 与审查处置对照表、Q 表更新（Q-004/005/006）；TASKS 拆 T-001b1/b2、新增 T-001c/T-001d/T-025，阶段 1 各任务关联 mixed-input.md 章节。
- 本地验证：常规件零警告；严格告警集（-Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror）零警告零错误；ASan+UBSan 构建冒烟 1/1 通过；imrepl v2 链路正常。
- **边界遵守**：仍未 git init / 未提交 / 未拉真实码表 / 未写引擎实现，均列 TASKS 等确认。

## 2026-12-03 · workbuddy 只读审查（阶段 0 骨架）

- 审查报告：Obsidian Vault/检查typelite-阶段0骨架审查_20261203.md（未修改仓库任何文件）。
- 结论：骨架质量高于同类平均；阻塞项 4（A 混输 ABI 缺位 / B 取码规则错 / C 无 git / D 86-98 未决），重要 8，建议 6；附录 A 澄清需求后 D 撤销、A 升级并给出已验证算法。
- 本轮（12-04）已全部处置，见上条与 STATE.md 第五节对照表。

## 2026-12-02 · 阶段 0 骨架收尾（止步于确认线）

- 补齐骨架最后六件：README（架构与构建说明）、.gitignore、CI 三平台矩阵 workflow（首绿待建仓推送）、TASKS / STATE / DEVLOG 台账；根 CMakeLists 补 enable_testing()。
- 本地验证（Ubuntu · g++ 15.2 · 内嵌 cmake 4.3.2）：configure + build 通过、-Wall -Wextra 零警告；冒烟 1/1 全过；imrepl 存根链路输出正常（w → pass-through）。累计 24 个文件。
- 遵守用户叮嘱（2026-12-02）：只是方案，确认才执行——未 git init、未提交、未拉真实码表、未写任何引擎实现，全部列入「等确认」清单（TASKS T-001b / T-002 / T-004~011）。

## 2026-12-01 · 方案定稿 + 骨架三批落盘

- 拍板：五笔86+拼音混输、自用无广告、三平台；路线 B 从零自研；命名 TypeLite（D-001/D-002/D-005）。总体 6~10 周，六阶段推进。
- 骨架批次①：根 CMake + engine 库 + im.h C ABI 契约 v0（TLK 键值 / TLResult 定长输出全量覆写契约 / TLAction 动作枚举）+ 引擎空转存根。
- 骨架批次②：imrepl 终端驱动器（阶段 1 主力开发界面）+ 零依赖冒烟框架（脏数据进入验证引擎全量覆写契约、NULL 安全）。
- 骨架批次③：dict 数据层格式约定（wubi86.chars/words、pinyin.dict、syllables，TSV/纯文本 + 示例数据）+ tools 脚本规划（import_rime / build_pinyin / qq_wubi_export）+ 三平台接入层 README（TSF / IMKit / Fcitx5）。
- 环境备案：定位 pip cmake 断链根因（Python 3.12/3.14 错位）→ 决策 D-006 直引内嵌二进制，不动系统环境。
