# STATE.md —— 项目状态与决策台账

> 更新：2026-12-16 · 阶段：2 已收口；3 仅剩 T-030d（a/b/c ✅；d 真机验收失败→注册链改可见工具，修复包已出 CI 6/6 全绿，待重装验收）

## 一、项目定位

TypeLite：自用五笔 86 + 拼音混输入法 · Windows / macOS / Linux · 从零自研 · 小巧、无广告、零联网。

**核心定位（2026-12-03 需求澄清后重写）**：一个输入框——默认按五笔打（快），忘了码在同一个窗里用拼音打（不丢状态、不切换）。真痛点是 L2「同一候选窗内五笔与拼音候选并列」，不是"能否混输"；参考 Rime `wubi_pinyin` 已验证模式，TypeLite 的增量 = 开箱即用 + 三平台一致 + 无广告无云。

## 二、阶段与里程碑

| 阶段 | 内容 | 状态 | 验收标准 | 预估 |
|---|---|---|---|---|
| 0 奠基 | 骨架 + 审查 + 审查修复 + 建仓推送 | ✅ 全部完成 | 冒烟全过；严格告警零警告；**三平台 CI 绿**（首推即绿，五 job 全过） | ✅ |
| 1 引擎核心 | 五笔/拼音/混输/词典/配置/imrepl | ✅ T-004~011 全部完成（T-070 缓存优化已实测基线 0.45s，延到阶段 2 初） | imrepl 完成真实长文输入（10 词段落全对） | ✅ |
| 2 Linux | ibus 引擎（D-018 改接，原 Fcitx5 方案作废） | ✅ 已收口（2026-12-15：日用超一周无致命伤；T-020b/T-070 挂起待复发） | 主力机日用一周无致命伤 | ✅ |
| 3 Windows | TSF DLL + typelite-server + IPC + 自绘候选窗（D-021） | 🟡 T-030a/b/c ✅；T-030d 排障中（真机注册失败→安装链改可见工具，待新包重装验收） | 浏览器/微信/Office 可用 | 接近尾声 |
| 4 macOS | IMKit（IMKCandidates 优先） | ⏳ | 真机日验通过 | 1~2 周 |
| 5 发布 | 审查/兼容台账/Releases | ⏳ | 问题 🔴 清零 | 持续 |

## 三、已定决策

| 编号 | 决策 | 拍板 |
|---|---|---|
| D-001 | 项目名 TypeLite，仓库定位 zhengyongz/typelite | 2026-12-01 |
| D-002 | 平台 Windows / macOS / Linux；路线 B 从零自研（不做 RIME 一期） | 2026-12-01 |
| D-003 | 架构：C++17 引擎（零第三方依赖）+ C ABI 唯一边界 + 三平台原生接入层；引擎先行、数据先行、台账式推进 | 2026-12-01 |
| D-004 | 码表五笔 86（与主力机极点五笔/QQ五笔肌肉记忆一致）；**数据源 KyleBing/rime-wubi86-jidian（极点，Apache-2.0）**。原"rime-wubi（GPL）"有误：rime-wubi 实为 LGPL-3.0，且已停更；极点码表与现用输入法同源、规模更大、在维护 | 2026-12-01 定 86；2026-12-04 依审查 A.1 改源 |
| D-005 | 推进顺序：引擎 → Linux → Windows → macOS（难度递增、主力机先行） | 2026-12-01 |
| D-006 | 本机 pip cmake 断链不修环境：构建直引内嵌二进制 ~/.local/lib/python3.12/site-packages/cmake/data/bin/（4.3.2） | 2026-12-01 |
| D-007 | **混输判定方案**：双路径并行 + 优先级裁决（完整五笔匹配优先；第 5 字母触发拼音降级，上限 4/32；z 开头走反查）。不做显式切拼音键（自动降级，msime 方案 A）+ z 反查作补充。完整规格：docs/mixed-input.md | 2026-12-04 依审查 A.3/A.5 |
| D-008 | **ABI v2 九项修订**：候选结构体化（source/match/comment 固定格式）、mode/allow_direct_commit 字段、tl_open 加 data_dir、空格=TLK_SPACE、UTF-8 字符边界截断、任何路径全量覆写 out、删 TLA_PASS_THROUGH（单一信号源）、z 反查语义入契约 | 2026-12-04 依审查第五节 |
| D-009 | **候选窗路线**：Linux 用 Fcitx5 框架 UI、macOS 用 IMKCandidates 自带面板（自绘均为可选增强）；Windows TSF 无框架级候选窗，自绘必然 | 2026-12-04 依审查 R-115 |
| D-010 | CI 三 job：三平台矩阵 + 严格告警（-Werror）+ ASan/UBSan | 2026-12-04 依审查 R-112 |
| D-011 | **第五码处理默认"混输延长"**（第 5 字母自动降级拼音模式，符合"一个输入框"定位）；传统"第五码顶屏"不再默认支持，是否加配置开关在 T-007 视成本顺带（优先级低） | 2026-12-04 用户拍板 |
| D-012 | z 万能键（编码中间字根通配）阶段 1 不做；z 开头拼音反查不受影响（已入契约） | 2026-12-04 用户拍板 |
| D-013 | **z 双轨语义**（实现期定稿）：z 开头能作拼音解释则正常拼音（zhongguo→中国），否则去 z 反查（zni→你）；**拼音路径单字候选一律附五笔全码注释**（服务"忘码"场景）。规格 docs/mixed-input.md §5 | 2026-12-04 |
| D-014 | **ABI v2.1**：新增 TLA_COMMIT_PASS（标点顶首选：上屏且本键转发）——真实码表实装时发现的必要动作 | 2026-12-04 |
| D-015 | **一级简码多候选现实**（极点表 k=中/口、g=一/王）：allow_direct_commit 语义="空格可直上屏"不要求唯一；阶段 1 一律不自动上屏 | 2026-12-04 数据复核 |
| D-016 | **用户词典与配置落地**（T-008/009）：user/dict.json（learn/custom/blocked）+ user/config.json（6 键），均手工可编辑+tl_reload 热生效；学习重排入评分公式；自造词取码自动派生。文件规格 docs/userdata.md | 2026-12-04 |
| D-017 | **ABI v2.2**（纯追加）：tl_user_add / tl_user_delete / tl_user_block 三入口；同时修复 dict_store 重入不清、配置损坏不回默认两缺陷 | 2026-12-04 |
| D-018 | **Linux 框架改接 ibus**（阶段 2 开工实测推翻原假设：主力机实际运行 ibus，极点五笔86 = ibus-table-wubi、拼音 = ibus-libpinyin；无 Fcitx5 包，im-config 残留 fcitx5 签名系 2025 试装痕迹）。D-009 的 Fcitx5 部分作废，候选窗同样用框架 UI（lookup table） | 2026-12-04 用户拍板 |
| D-019 | **用户级注册改走 `IBUS_COMPONENT_PATH`**（ibus 上游 `#if 0` 不支持用户目录 + registry 只认 `.xml` 后缀 + `<textdomain>` 必填）：部署名 `typelite.xml`、补 textdomain、写 `~/.config/environment.d/60-typelite.conf` 注入环境变量；**值必须双路径"用户目录:系统目录"——该变量语义是替换而非追加，单设用户目录会把 dconf 等 config 组件全排除，daemon 报 "Can not execute default config program" 退出**（bus/main.c:293）；install-user.sh 部署后自动删 `~/.cache/ibus/bus/registry` 强制 daemon 重扫。同批结论：**Ubuntu 24.04 GNOME 勿用 `ibus restart`**（systemd 管理下引发 90s 崩溃循环，改用 `systemctl --user restart org.freedesktop.IBus.session.GNOME.service`） | 2026-12-04 实证收口 |
| D-020 | **接入层 GObject 引用计数契约**：存储类 API（`ibus_lookup_table_append_candidate`）用 ref_sink 接管新建对象的浮动引用（计数不增），append 后**禁止 unref**（clear() 统一释放）；signal-emit 类 API（update_preedit_text/commit_text）在 emit 期即序列化，创建方 unref 安全。T-020a 真机首键 SIGSEGV 根因即误 unref 候选（悬空指针序列化时崩）；无头复现/验证工具 tl-sendkey（直连 daemon 自建 IC 注入键）入库 platform/linux/ | 2026-12-04 实证收口 |
| D-021 | **Windows 侧架构（阶段 3，用户四项拍板）**：①TSF DLL（每应用进程）+ typelite-server 单实例引擎宿主 + 命名管道 `\\.\pipe\typelite-v1` IPC（Weasel 同款；弃进程内直连——词典冷启 0.45s×每应用、内存×N、dict.json 多进程互写丢学习数据三害）；②候选窗 MVP 走普通自绘 Win32 窗口，**不实现 ITfUIElement**（桌面应用全覆盖，UWP 兼容留 T-035 观察，不声明 UIELEMENTENABLED 类别即合规）；③注册走 HKCU\Software\Classes（免管理员，需真机实证 CTF 认账）——**2026-12-16 真机修订**：CTF 不认 HKCU 路线，`ITfCategoryMgr/ITfInputProcessorProfileMgr` 的注册落点是 HKLM\SOFTWARE\Microsoft\CTF\TIP（系统级），安装须**一次性 UAC 提权**（install/uninstall.bat 自提权）；COM 类仍走 HKCU per-user 合法，日用零权限不变；④测试机 = 1366×768 Windows 10 中文版；T-040 不顺带。按键流采用 Weasel 模式：OnTestKeyDown 即执行 + pending 去重（兼容 QQ2012 只发 OnKeyDown、Word 多次 OnTestKeyDown 怪癖）。IPC 协议 v1 见 platform/win/proto.h（定长 POD 直传 + static_assert 锁布局 + 响应头 eaten 字段回传直通信号） | 2026-12-07 用户拍板（③于 2026-12-16 修订） |

## 四、待拍板（Q 表）

| 编号 | 问题 | 影响 | 当前倾向 |
|---|---|---|---|
| Q-001 | 许可：代码 MIT + 数据随源（极点码表 Apache-2.0；拼音词表源许可待 T-003 选型时一并核验）？ | 阶段 5 发布前必须定 | 倾向 MIT + 数据分别随源声明 |
| Q-002 | 候选窗形态：横排 5 词起步？主题/深浅色策略？ | 阶段 2 起 | 横排 5 词、深浅随系统、1600×900 与 1366×768 双适配 |
| Q-004 | 混输排序配比：tier 划分与 λ=0.5 起步是否合适？ | 阶段 1 T-006 实测 | 规格 docs/mixed-input.md §4；imrepl 实测后调 |

## 五、审查处置对照（2026-12-03 报告 → 2026-12-04 处置）

| 问题 | 级别 | 处置 |
|---|---|---|
| 🔴 A（R-103）混输无法在 ABI 表达 | 阻塞 | ✅ ABI v2 全量修订（D-008）+ docs/mixed-input.md 规格 |
| 🔴 B（R-104）≥5 字词取码规则错误 | 阻塞 | ✅ dict/README.md 四档更正 + 导入断言（词组码恒 4 码） |
| 🔴 C（R-105）无 git 仓库 | 阻塞 | ⏳ 拆 T-001b1/b2，列为确认后第一动作 |
| ~~🔴 D（R-101）86 vs 98~~ | 撤销 | 附录 A.1：用户实际用极点五笔86，86 已定无需修订 |
| 🟡 M1（R-102）码表许可事实错误 | 重要 | ✅ D-004 改源极点（Apache-2.0），LGPL/GPL 表述已更正 |
| 🟡 M2（R-106）码表路径未进 ABI | 重要 | ✅ tl_open(user_dir, data_dir) |
| 🟡 M3（R-107）跨表频度不可比 | 重要 | ✅ dict/README.md 频度语义 + 归一化公式 + 锚点对齐 |
| 🟡 M4（R-108）失败路径不覆写 out | 重要 | ✅ memset 提前 + 冒烟补契约 B 用例 |
| 🟡 M5（R-109）comments 自由文本 | 重要 | ✅ comment 固定格式（W:/W简:/P:前缀）+ source 枚举 |
| 🟡 M6（R-110）空格键归属歧义 | 重要 | ✅ 空格统一 TLK_SPACE，0x20 保留 |
| 🟡 M7（R-111）UTF-8 截断未定义 | 重要 | ✅ 字符边界截断契约写入 im.h |
| 🟡 M8（R-112）CI 缺 sanitizer/严格告警 | 重要 | ✅ CI 三 job（D-010）；imrepl 旧式 cast 已修 |
| ⚪ L1 许可结论提前写死 | 建议 | ✅ 改"候选方案非结论" |
| ⚪ L2（R-114）双重信号源 | 建议 | ✅ 删 TLA_PASS_THROUGH，false=直通单一口径 |
| ⚪ L3（R-113）imrepl q 退出键冲突 | 建议 | ✅ 改 Ctrl+D |
| ⚪ L4 imrepl 行模式只取首字符 | 备案 | T-010 raw 模式自然解决 |
| ⚪ L5（R-115）Linux 别自绘候选窗 | 建议 | ✅ D-009 框架 UI 优先，自绘后置 T-025 |
| ⚪ L6（R-116）CI 证明不了行为一致 | 建议 | ⏳ 阶段 1 冒烟已用真实数据跑同一引擎；三平台接入层就位后补跨平台 TLResult 一致性用例（T-020 后） |

## 六、实现记录（阶段 1 于 2026-12-04 两轮完成）

**首轮（数据+引擎核心）**：
- 数据：极点码表 + AOSP 拼音同源导入（五笔单字 25861/词组 67875/拼音 100693/音节 415，3.4MB 入库随 CI）
- 引擎：dict_store（索引+归一）+ mixer（双路径裁决/tier 排序/z 双轨）+ service（C ABI v2.1）
- 验证：冒烟 2 套三套件构建全绿；imrepl 双模式 5 连击无误

**次轮（用户词典+配置+验收，D-016/017）**：
- 新增 json/config/user_dict 三模块（零依赖 mini-JSON，支持 \uXXXX 与代理对）
- mixer 接入学习重排（apply_user）与配置化上限/开关；标点直通语义可配
- ABI v2.2（tl_user_add/delete/block）；自造词取码四档派生 + 拼音拼接
- 修复两缺陷：dict_store 重入不清（reload 叠加）、损坏配置不回默认
- T-011 验收：10 词+标点段落全对（含数字选词）；T-070 冷启基线实测 0.45s
- 三套构建全绿；学习重排/历史压制行为均按设计验证通过

**阶段 2（进行中，2026-12-04）**：
- libibus-1.0-dev 1.5.34~rc2 安装，install-user.sh 构建部署成功（部署四件套核验通过）
- 运行时冒烟收口：失败根因是手工裸跑 shell 缺 IBUS_ADDRESS（代码无 bug，daemon 拉起场景必注入地址）；main 加 ibus_bus_is_connected 检查 + 友好报错
- 真机激活排障（D-019）：修复 ibus 用户级注册三重限制（用户目录 `#if 0` / `.component` 后缀被跳过 / 缺 textdomain 序列化 CRITICAL）；`IBUS_COMPONENT_PATH` 注入方案 strace+write-cache 双重验证通过；清掉 ibus restart 引发的 systemd 90s 崩溃循环（12 圈），服务 15:05 恢复稳定；另根除历次“两 daemon 并存”隐患（`~/.config/autostart/ibus.desktop` 每次登录拉 -drx 野 daemon 抢 DBus name，已禁用改名保留）
- 真机首键崩溃（D-020）：候选表 append 后误 unref → 悬空指针序列化 SIGSEGV；已修 + 无头三路径验证通过（wqvb␠/nihao␠ 均 commit「你好」，zni 反查 cands=10，引擎存活）；tl-sendkey 注入器入库
- **T-020a 真机验收通过（2026-12-04）**：用户确认三路径全过；调试装备转 TL_IBUS_DEBUG 编译开关（默认 OFF，release 零开销）再清洗部署，release 版复验三路径+引擎存活+日志零增长 ✓；调试产物（engine-debug.log、排障源码克隆）已清
- **阶段 2 转日用观察期（至 2026-12-11）**：观察切换手感/候选排序体感/标点行为/T-020b 跨应用丢码；观察期无致命伤即阶段收口

**遗留**：T-070 二进制缓存（冷启 0.45s，日用顺带观察是否有感知延迟再定优先级）；imrepl 演示用 user_dir 需显式指定（默认 cwd 会生成 dict.json，已列 .gitignore）；T-020b 跨应用丢码（ABI v3）视日用体验立项

**阶段 3（进行中，2026-12-07 开工）**：
- Weasel 源码通读完成（GitHub API 拉取 WeaselTSF/WeaselUI/WeaselIPC 关键文件，本地只读研究）；架构借鉴定案见 D-021
- **T-030a ✅（CI 全绿 6/6，2026-12-07）**：platform/win/ 三件（proto.h / server.cpp / tsf-probe.cpp）+ 构建集成（if (WIN32) 自动构建）+ ctest 无头冒烟。windows job 的 tsf_probe 在 runner 上真实跑通：probe 拉起 typelite-server → 真词典加载 → 管道 IPC → 三路径断言（wqvb␠/nihao␠→你好、zni 反查）→ SHUTDOWN 持久化退出
- **T-030b ✅（CI 全绿 6/6 一次过，2026-12-07 晚）**：tsf/ 六模块约 1700 行（主类/组合串/注册/键翻译/IPC 客户端/COM 工厂）+ tsf-register-check 注册冒烟工具。验证链：本地 llvm-mingw 交叉防线（零警告+链接+导出表）→ CI MSVC 编译 + tsf_register_check 实跑 LoadLibrary→注册→HKCU 断言→注销。细节见 DEVLOG 同日条目
- 排障两根因（详见 DEVLOG）：①probe 不链 typelite 则不传递其 PUBLIC include（C1083）→ 显式 target_include_directories；②缺 <string>；另 /utf-8 改生成器表达式限 MSVC。**CI 日志匿名不可读的破局：Build 失败时 ::error 转广播 annotations（匿名 API 可读）+ 本地 llvm-mingw 交叉编译防线（.temp/ 存档）**
- Linux 侧零改动（引擎/ibus 未动）；本地常规构建+冒烟全绿回归
- 下一步 T-030c：自绘候选窗（GDI 双缓冲、跟随光标、鼠标交互）；真机验证待 T-030d（产物分发：GitHub Actions artifact 下载或 pre-release）

## 七、环境与工具备忘

- 主力机 Ubuntu 24.04 · g++ 15.2.0 · /usr/bin/python3 = 3.14（pip user 脚本装在 3.12 下，故 ~/.local/bin/cmake 断链——按 D-006 直引内嵌二进制）
- 阶段 0~1 无任何 apt 新依赖；阶段 2 已装 libibus-1.0-dev 1.5.34~rc2（apt，需 sudo）；自绘增强 T-025 时无额外系统依赖
- **工具 shell 与用户桌面会话环境差异**：工具 shell 无 `IBUS_ADDRESS`、`XDG_CONFIG/DATA/CACHE_HOME` 三项全部被 TeleAgent 重定向（验证 ibus 时需手动取 `~/.config/ibus/bus/*wayland-0` 活跃地址；write-cache 写的是 TeleAgent 缓存，勿误判用户会话；**`gsettings get` 读到的是假库，读真实值须 `env XDG_CONFIG_HOME=~/.config XDG_DATA_HOME=~/.local/share ...` 前缀；写入走真实 dconf 服务不受影响**，2026-12-07 电源设置实测验证）
- **D-006 复坑新形态**：交互 shell 里 `command -v cmake` 会命中断链 pip 壳（运行时才报 ModuleNotFoundError）——凡构建前必须 `--version` 探活 + `ls -la` 核对二进制时间戳晚于源文件（2026-12-07 曾因此连编三天旧二进制，信号调试全跑旧代码）
- **Ubuntu 24.04 GNOME 勿用 `ibus restart`**（-drx 孤儿抢 DBus name → systemd 90s 崩溃循环）；改环境用 `systemctl --user set-environment` + `restart org.freedesktop.IBus.session.GNOME.service`（systemctl 在工具 shell 被权限策略禁，由用户终端执行）
- GitHub：`git@github.com:zhengyongz/typelite.git` 已建仓推送（master 跟踪 origin，首推 `8746749` 即 CI 首绿）；无 gh CLI/token，CI 状态用匿名 API `api.github.com/repos/zhengyongz/typelite/actions/runs` 查询
- 第三方审查走 workbuddy：请求放工作空间根目录、报告存 Obsidian Vault、.workbuddy/ 不入库
- 审查报告存档：Obsidian Vault/检查typelite-阶段0骨架审查_20261203.md（只读，未修改）
- **Windows 测试机（阶段 3）**：1366×768 Windows 10 中文版（用户另一台机器）；主力开发在 Ubuntu，Windows 代码靠「本地 llvm-mingw 交叉编译防线（.temp/llvm-mingw-20261202-ucrt-ubuntu-22.04-x86_64，便携免 sudo）+ CI windows-latest」双层验证，真机验收由用户配合
- **CI 日志匿名不可读**：Actions job logs API 匿名 403、网页日志要登录；**破局钩子已入仓**——Build 失败时错误行经 `::error::` 转 annotations（匿名 API 可读，ci.yml build job）；llvm-mingw 特有差异备忘：wmain 需 -municode、KNOWNFOLDERID 需 -luuid、engine strtol 原型在 llvm-mingw libc++ 头下报错（工具链自身问题）
- Weasel 研究存档：.temp/weasel-src/（只读参考，不入仓）；仓库 clone 太大超时，用 GitHub raw/API 拉关键文件即可
