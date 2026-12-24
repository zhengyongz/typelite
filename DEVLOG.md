# DEVLOG.md —— 开发日志

> 倒序追加。im.h（C ABI 契约）每次修订必须在此登记一条。

## 2026-12-24 · T-030e 第0段+第1段实施完成（按审查报告，CI Windows 全绿）

按 workbuddy 审查报告三段式执行，第0段（静态可定缺陷）与第1段（可观测性+黑框+性能）合并一轮发包（审查建议节奏），提交 f142b87（13 文件，967 行新增）。

- **第0段定点修**（审查三个🔴+M1）：
  - H1 栈野指针：锚点改成员 anchor_rect_/anchor_valid_ + getCaretRect 同步执行优先（被拒退异步沿旧值），返回值=是否有可用锚点（原 SUCCEEDED(hr) 语义错误一并修正）。
  - H2b Test 阶段提前写宿主：OnTestKeyDown 改无副作用查询+快照，OnKeyDown 按 vk 配对消费后执行 applyResult（pending 带 vk，不匹配作废走全路径）——P2/P3 的共同根因修复。
  - H2a 五处 RequestEditSession 全检查 hr + TLOG。
  - H3a 窗口类注册改 GetModuleHandleExW 取 DLL 自身（原 GetModuleHandleW(NULL)=宿主 EXE，DLL 卸载后 WndProc 悬空）；H3b candwin 全状态 CRITICAL_SECTION，emitKey 锁外回调防递归死锁。
  - M1 超时重算：写 40/读 80/取消收尾 50ms（原 300×2×2=1200ms 最坏→240ms）；server 拉起改轻探 3×30ms 不阻塞 UI 线程（原 1.5s 同步轮询）。
- **第1段**：A1 SEH 薄壳按 M3 五步契约（写现场→清场→标 dead→eaten=FALSE 放行→不注销 TIP），高危 7 回调+鼠标回路全包，minidump 保留 5 个（dbghelp 动态解析）；A2 TL_LOG=1 DLL 日志；A3 server.log 环形 256KB；A4 collect-diag.bat（Event 1000+WER+注册状态+日志一键收集）；A5 /Zi+/DEBUG+PDB 入 dist（审查 L1：仅 /Zi 不够）；B server WIN32 子系统消黑框（wWinMain+TL_GUI_SUBSYSTEM，ctest 路径不变）；C2 连续 3 次 IPC 失败→server-dead 全直通；D1 双排查轴 TL_TSF_NOCAND/NOCOMPOSITION（审查 M4 四象限）。
- **取舍记录**：DLL_PROCESS_DETACH 不做强制销窗（loader lock 下 UI 调用有死锁风险；H3a 修正后 DETACH 悬空场景已消除主风险，对象析构路径已有 DestroyWindow）。
- **验证**：Linux 冒烟绿（win-only 零联动）；CI Windows job 全绿（967 行 MSVC 编译零错 + ctest + 注册探测 S_OK + HKLM TIP 键 PASS + 0 failures）；artifact typelite-win-dist 6.4MB（PDB 入包生效）。macOS job 连续第二轮 runner 卡死取消（15 分钟无输出，同代码上上轮全绿、本轮 macOS 侧零改动，基础设施波动；需绿名义可在网页 Re-run failed jobs）。
- 下一步：用户下载新包（run 51525233806）重装验收——预期黑框消失、可打字、不闪退；若仍有问题，collect-diag.bat 一键产出诊断包（含 Event 1000 崩溃详情 + minidump，同包 PDB 可离线解析符号行号）。

## 2026-12-23 · T-030d 真机闭环 + T-030e 立项：运行期四问题方案（待审）

用户真机三测：**安装链收官**（可安装、Win+空格可切到 TypeLite——HKLM+UAC 方案实证成立）。运行期暴露四缺陷：①常驻黑色 DOS 框 ②完全无法输入（英文也没有）③宿主闪退（记事本，切换瞬间）④切换整体被拖慢。

- 根因预判（详见方案）：①=server CONSOLE 子系统（确定）；④=按键路径 UI 线程同步 IPC 300ms×2 + 拉起等待（高置信）；②③待数据分叉——CI 无头从未跑过真实 TSF 宿主交互链（probe 走 IPC 直喂，不覆盖按键/组合串/候选窗），首嫌疑 candwin（T-030c 真机首秀）与 EditSession 时序。
- **T-030e 方案**（NAS Obsidian `项目/typelite/T-030e Win端真机四问题修复方案.md`，待 workbuddy 审查后实施）：A 可观测性先行（TSF 回调薄壳 SEH+MiniDump、TL_LOG DLL 日志、server.log、collect-diag.bat 一键收集器、CI 附 PDB）→ B 黑框（WIN32 子系统+wWinMain）→ C 拖慢（超时收紧 80/250ms、失败退避全直通）→ D 闪退/无输入（candwin 二分开关 TL_TSF_NOCAND、直通防御、状态机审查、吃 A 数据定点修）。预计两轮发包。改动全限 platform/win + CI，不碰引擎 ABI 与 Linux/macOS。
- 关键认知：崩溃 minidump + PDB 可在 Linux 侧离线分析（llvm-symbolizer 支持 MSVC PDB），无需为排障搬迁工作环境。
- T-030d 状态改 ✅（安装/注册/自启/切换可见已达成，运行期缺陷独立立项）。

## 2026-12-16（二次）· T-030d 真机二次反馈定案：TSF 注册落点=HKLM，安装改为一次性提权

用户重装新包后输出：`DllRegisterServer -> 0x80028017` + `[PASS] HKCU COM class key exists`（InprocServer32/ThreadingModel 全对）+ `[FAIL] HKCU CTF TIP profile key exists`。

- **定位**：COM 类键写 HKCU 成功——per-user COM 注册是官方合法位置；失败点在 msctf 侧：`ITfCategoryMgr::RegisterCategory` / `ITfInputProcessorProfileMgr::RegisterProfile` 的落点是 **HKLM\SOFTWARE\Microsoft\CTF\TIP**（系统级），普通用户上下文 E_ACCESSDENIED。Weasel 源码佐证：注册走 HKCR + 安装必须管理员，行业一致。**D-021③「HKCU 免管理员，需真机实证 CTF 认账」——真机实证结论：CTF 不认账**。
- **修复（D-021 修订，一次性 UAC）**：
  - install/uninstall.bat 自提权：`net session` 检测 → PowerShell `Start-Process -Verb RunAs` 拉起自身；日用零权限不变；用户点否/提权失败有明确提示（备用：右键以管理员运行）。
  - 注册逻辑透出真实 HRESULT（不再统一 SELFREG_E_CLASS）；categories/profile 独立尝试（写不同键，失败互不掩盖，第一失败点透出）。
  - 工具加 `probe_msctf()`（CoCreateInstance 探测=失败第一分叉点：创建失败 vs 写 HKLM 被拒）+ **CTF TIP 键 HKLM/HKCU 双位置断言**（分别打印实际位置）；CMake 给 register-check 目标显式补 ole32/advapi32/uuid。
  - CI windows job 加「管理员环境 --install 实测」步骤（continue-on-error + 关键行 `::notice` 广播 → 匿名可读）：直接验证提升上下文里 msctf 注册的真实结果（HKLM 键是否出现），不再依赖无参冒烟的宽容断言。
- **CI 实证（run 51335095889 windows job，runner 即管理员）**：`CoCreateInstance(TF_CategoryMgr/TF_InputProcessorProfiles) → S_OK`、`DllRegisterServer → S_OK`、`CTF TIP profile key exists (HKLM, system-wide) → PASS`、`0 failure(s)`——提权方案闭环验证；新 artifact `typelite-win-dist` 已出（1.9MB，90 天）。macOS job 本轮 runner 卡死 15 分钟被取消（基础设施波动；同代码前几轮全绿、本轮 macOS 侧零改动，非回归）。
- 待办：真机重装验收（预期：安装弹一次 UAC → 注册 S_OK → Win+空格出现 TypeLite）。

## 2026-12-16 · T-030d 真机验收失败排障：安装注册链改走可见工具

用户真机（Win10 1366×768）验收反馈：install.bat 安装完成并重启后，Win+空格输入法列表无 TypeLite——注册链静默失败的实证。

- **根因推理**：install.bat 走 `regsvr32 /s`（静默吞错），而其调用 DllRegisterServer 的上下文 **COM apartment 不保证就绪**——注册流程里 CategoryMgr/ProfileMgr 走 CoCreateInstance，未初始化则全挂，DllRegisterServer 返回 SELFREG_E_CLASS 被 /s 吞掉 → 注册表空 → 输入法列表自然没有。CI 冒烟能过是因为 tsf_register_check 工具自己做了 CoInitializeEx（掩盖了真机 regsvr32 上下文差异）。
- **修复三件**：
  - `tsf/tsf-register.cpp`：tl_tsf_register_server / unregister_server 加 **com_ensure_init** 防御（CoInitializeEx 幂等：同 apartment 返回 S_FALSE 照常继续；RPC_E_CHANGED_MODE 沿用调用方已初始化的模式）。
  - `tsf-register-check.cpp` 扩四模式：`--install`（真机安装注册：HRESULT 与注册表断言全打印，非零退出码=装不上）、`--uninstall`（注销+清理断言）、`--status`（只读诊断：COM 类键 / InprocServer32 / ThreadingModel / **CTF TIP profile 键**（输入法列表出现的关键）/ Run 自启键 / server 进程——排障第一步，不动任何东西）。断言拆两层：`--install` 只断注册硬指标（Run 自启键与引擎进程由安装脚本在注册之后才写入/启动，混在一起断言必误报）。
  - install.bat / uninstall.bat 弃 regsvr32 改走 `--install` / `--uninstall`（uninstall 对旧版安装目录回退 regsvr32 兼容）；install 的 xcopy 全部带错误检查，失败分支提示跑 `--status` 回传输出。README-win.md 排障节同步重写。
- **验证环境备注**：llvm-mingw 交叉工具链已被 .temp 清理，GitHub release 资产链路（objects.githubusercontent.com）当日不通、重下两次卡死（git/api 主链路正常）——本地交叉防线此轮缺位；两处 cpp 均为既有 API 模式的小改动，编译风险由 CI MSVC job 兜底（含 tsf_register_check 无参模式实跑）。
- 待办：CI 出新 artifact → 用户重新下载安装验收；若仍不出现，`tl-tsf-register-check.exe --status` 输出回传定位（下一嫌疑：CTF 服务缓存 / SortOrder——注册表正确但列表不显示的场景）。



用户真机反馈：T-045 粤语体验良好（单字/词组/常用成语均可一次输入——四字词四档取码天然覆盖）；确认进入 T-030d。

- **install.bat**：xcopy 至 `%LOCALAPPDATA%\Programs\TypeLite` → `regsvr32 /s`（写 HKCU，免管理员）→ `HKCU\...\Run` 登录自启 → 立即拉起 server。**bat 必须 CRLF**（LF 下 goto/label 解析异常）——文件已转 CRLF 并入 `.gitattributes`（`*.bat text eol=crlf`，防任何平台 checkout 污染）；bat 文本全英文（cmd 默认 GBK，UTF-8 中文 echo 会乱码）。
- **uninstall.bat**：`tsf-probe --shutdown` 优雅停 server（**用户词典持久化必须走 SHUTDOWN，taskkill 会丢学习数据**）→ 反注册 → 删 Run 键 → 删文件；`%APPDATA%\TypeLite` 用户数据保留；DLL 被宿主占用时提示重启后再清。
- **tsf-probe --shutdown 模式**：只连已有实例、连接失败即报 no server（绝不拉起），幂等。
- **MSVC 静态 CRT**（CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded）：产物零 VC redist 依赖（Win10 老机免装运行库；llvm-mingw 本就默认静态）。
- **CI 产物链**：windows job `cmake --install`（布局：exe×3 + dll + bat×2 + README-win.md + dict/ 含 licenses 履行随包分发义务）→ Compress-Archive → upload-artifact（90 天）。真机安装路径：GitHub 登录 → Actions run 页下载 `typelite-win-dist.zip` → 解压双击 install.bat。
- 排障备忘：llvm-mingw 下 `engine/src/dict_store.cpp` 的 `std::strtol` 原型报错依旧（工具链 libc++ 头已知缺陷，T-030a 首遇）——交叉验证 server.cpp 单文件编译即可，引擎本体验证以 CI MSVC 为准；server.cpp 本身零改动零警告。
- 待真机验收（用户 Win10 1366×768）：install → 重登 → Win+空格切出 → 三路径 + 候选窗视觉/鼠标交互 + 微信/浏览器冒烟（含 T-030c 自绘窗首次真机亮相）。

## 2026-12-15（晚）· T-030c 落地：自绘候选窗（CI 全绿一次过）

- **tsf/candwin.h/cpp（约 380 行）**：WS_POPUP + `TOPMOST|TOOLWINDOW|NOACTIVATE`（永不抢焦点）；GDI 双缓冲横排布局（序号+词文+注释，高亮格浅绿描边，微软雅黑 UI）；AnchorSession（EditSession+GetTextExt→屏幕坐标）锚插入点下方，工作区右/下缘防溢出自动翻转；鼠标回路（点词格=数字键选词、滚轮=翻页）经 setKeySink 跳板与键盘共用 sendEngineKey→applyResult 同一渲染路径；清场全路径收窗（COMMIT/CLEAR、abort、失焦、切文档、Deactivate、组合串外部终止）。
- **主类集成**：processKey 拆出 sendEngineKey（键盘/鼠标复用，TL 域键直发引擎）；last_ctx_ 持有最近 context（AddRef）供无 ctx 的鼠标回路；applyResult 四分支挂 updateCandidates。
- **踩坑**：①TLResult 是匿名结构 typedef，不能 `struct TLResult` 前向声明（candwin.h 直接 include im.h，平台层允许依赖引擎 ABI 头）；②一次 multiedit 误带占位 edit 把 candwin.cpp 整文件替换成一行占位文本（教训：**multiedit 列表里不留占位/重复项，提交前 wc -l 抽查**）；③OnSetFocus 嵌套改造少闭括号（clang 一眼抓出）。
- **验证**：llvm-mingw 交叉防线全绿（零警告+链接+CMake 工程 DLL 134KB）；Linux 回归无涉（WIN32 only，仍跑常规冒烟绿）；CI 6/6 全绿一次过。真机视觉/交互（雅黑字体、1366×768 溢出翻转、微信/浏览器跟随）并入 T-030d 验收。

## 2026-12-15 · 阶段 2 正式收口 + T-045 粤语词组表（含一处引擎取码 bug 修正）

- **阶段 2 收口（用户拍板）**：日用观察期原定至 12-11，用户反馈"经过这几天的使用，没有发现很明显的问题"——验收标准（一周无致命伤）达成。收口定案：T-020b（跨应用丢码，ABI v3）挂起待复发再立项；T-070（词典二进制缓存，冷启 0.45s 无感知）挂起待复发。同批拍板：T-030c 开工、T-045 粤语词组表。
- **T-045 粤语词组表（65 词）**：`dict/cantonese.words.tsv` + 生成器 `tools/make_cantonese.py`。授权合规（红线遵守）：词组清单为常见粤语口语词汇（通用词汇不受版权保护），编码按取码四档规则从本仓库 MIT 数据源的单字全码**自动派生**，方法可复现（改清单重跑脚本）。清单覆盖家庭日用（唔该/你哋/阿嫲/早唞…）+ 孩子场景（双层巴士/旅游巴…），随时增补。引擎集成：dict_store 将其与基础词表同源并入五笔索引（缺文件 → 空表不影响运行）；install-user.sh 部署清单同步；冒烟三断言（kgvb→唔好 / dmpe→而家 / cncf→双层巴士）全绿。
- **引擎取码 bug 修正（T-045 派生副产物发现）**：`service.cpp derive_wubi_code` 原断言 `full[i].size() != 4` 把**两根三码全码字**（好=vbg、家=peu、妈、冇=dmb、乜=nnv…）全部拒绝——自造词「我们」「唔好」这类含高频简码字的词无法创建。根因是 dict/README.md 原文"全码 4"的错误表述（两根字全码=两字根+末笔识别码=3 位）。修正：全码=表内最长码（含识别码位，3~4 位），取码取全码前 1~2 位与位数无关；README 契约同步更正。回归断言：tl_user_add("好嘢")（好=三码）修正前必败、修正后通过。
- 验证：三套件全绿（常规/严格 -Werror/ASan+UBSan）；新引擎部署主机（install-user.sh 增量构建，二进制时间戳核验晚于源码）；旧引擎进程（12-12 版）已杀，daemon 下次按键自动拉新。

## 2026-12-07（晚）· T-030b 落地：TSF 文本服务 DLL 骨架（CI 全绿一次过）

用户拍板「开工」后连续落地。T-030b = TSF DLL 骨架（COM + 按键 + 组合串 + 注册），约 1700 行 Windows 原生代码：

- **tsf/ 六模块**（全走 IPC 不链引擎，D-021）：
  - `tsf-main.cpp/h`：TypeliteTSF 主类——ITfTextInputProcessor（Activate 里 Advise 按键/焦点双 sink）、ITfThreadMgrEventSink（文档焦点切走清码，对齐 Linux focus_out）、ITfKeyEventSink（**OnTestKeyDown 即执行 + pending 去重**，Weasel 验证模式：兼容 QQ2012 只发 OnKeyDown、Word 多次 OnTestKeyDown 怪癖）、COM 工厂与 .def 导出四件套。
  - `tsf-composition.cpp`：内嵌组合串 EditSession 四类（Start/Insert/Update/End）。要点：上屏 = SetText(commit) 原地替换组合串 range；EndSession **先摘当前指针再 EndComposition**（其会同步回调 OnCompositionTerminated，防误判外部终止——Weasel 同款坑规避）；session 构造拷贝文本快照 + RequestEditSession 保序 = 渲染终态正确。
  - `tsf-register.cpp`：HKCU 免管理员注册三件（COM 类 InprocServer32 + ThreadingModel=Apartment；CategoryMgr 注册 TIP/键盘/SECUREMODE/COMLESS 四类别；Profile zh-CN「TypeLite」无图标）。GUID 实例化架构：`guids-instance.cpp` 唯一 initguid TU 实例化自定义 GUID，系统 GUID 走 uuid.lib——两者不可交叉（重复实例化链接冲突）。
  - `keys.cpp`：VK→TLK 翻译 + **本地直通短路**（功能键/Ctrl-Alt 组合/大写字母省管道往返，裁决权仍在引擎——单一信号源不破坏）。
  - `ipc-client.cpp`：**overlapped 超时保护**（读写各 300ms，故障断链该键直通——「不卡应用」铁律的落地）；server 按需拉起（DLL 同目录 CREATE_NO_WINDOW，每进程生命周期一次）。
- **TLA_COMMIT_PASS 的 Windows 语义**：TSF 里 pfEaten=TRUE 后无法像 ibus 一样把已吃键转发回应用，改为「候选词 + 标点字符」一并插入（与 ibus「上屏+直通」行为等价）。
- **tsf-register-check.cpp**：CI 无头注册冒烟（LoadLibrary→DllRegisterServer→HKCU 注册表断言→注销清理断言）；CTF profile 部分在无会话 runner 容忍失败（断言只驱动 COM 类注册表），真机验证留 T-030d。
- **验证**：本地 llvm-mingw 交叉防线全过（编译零警告 + DLL 链接 + 导出表四件套 + CMake 全目标）→ **CI 6/6 全绿一次过**（1700 行新 Windows 代码零盲推轮次，交叉防线首战价值证明）；Linux 回归全绿。
- **mingw 头缺失的 fallback 处理**（不影响 MSVC 全量路径）：TFCAT 三类别 GUID、TF_CLIENTID_NULL（值 0 零风险）、SELFREG_E_CLASS（值 TYPE_E_CLASSNOTREG 公开常量）——条件编译，MSVC 用 SDK 原生。
- **注释坑再犯一次**：guids.h 注释里写 `IID_*/CLSID_TF_*`，`*/` 序列把块注释提前关闭（proto.h `/ *` 的反向形态）——**注释里永远别写 `*/` 子串**。
- 有意未做（记档）：DisplayAttribute（组合串下划线标记）、LanguageBar、中英切换 compartment、UWP UIElement——分别留 T-030c/d 或 T-035 观察后定。

## 2026-12-07（下午）· 阶段 3 开工：Windows 架构拍板 + T-030a 落地（server + IPC + 探针）

用户确认阶段 2 完成、可进下一阶段。按流程先通读小狼毫再出方案，四项拍板后开工：

- **Weasel 通读（台账要求的开工前置）**：GitHub API 拉源码研读 WeaselTSF/（主类接口集、KeyEventSink 双阶段怪癖处理、Register 注册流、CandidateList UIElement 模式）与 WeaselUI/（自绘面板）。关键结论：**Weasel 架构 = TSF DLL（每应用进程一份）+ 独立 server 进程（引擎单实例）+ 命名管道 IPC**——解决词典冷启×N、内存×N、用户词典多进程写盘互相覆盖三个必然问题。按键流采用“OnTestKeyDown 即执行 + pending 去重”（兼容 QQ2012 只发 OnKeyDown、Word 2010 多次 OnTestKeyDown 的应用怪癖）。
- **D-021 用户拍板（四项）**：①server + IPC 架构（弃进程内直连）；②候选窗 MVP 走普通自绘窗口（不实现 ITfUIElement，UWP 兼容留 T-035 观察）；③测试机 = 1366×768 Windows 10 中文版；④T-040 不顺带（聚焦 TSF）。
- **T-030a 落地（三件）**：
  - `proto.h`——IPC wire 契约 v1：定长 POD 直传（同源构建产物，`static_assert` 编译期锁布局：req=24 / TLResult=868 / resp=884，本地 GCC 已验证跨编译器布局一致）；四命令 PING/KEY/RELOAD/SHUTDOWN；**响应头 `eaten` 字段回传 tl_key 布尔**（直通判断的单一信号源，不靠零值推断）。
  - `server.cpp`——typelite-server.exe：单实例互斥（Local\ mutex）；管道多连接线程 + 引擎全局锁串行（TLService 非线程安全）；SHUTDOWN 持锁 tl_close（持久化用户词典）后 ExitProcess；目录解析优先级 命令行 > TL_USER_DIR/TL_DATA_DIR 环境变量（ctest/CI 注入口）> 默认（%APPDATA%\TypeLite\user 自动创建 / exe 同目录 dict）。
  - `tsf-probe.cpp`——探针三模式：断言（三路径与 Linux 端 T-020a 验收口径对齐：wqvb␠→你好、nihao␠→你好、zni 反查含 W: 注释）、--ping、-i 交互（真机手验/复现用）；自动拉起 server（管道未就绪时 spawn + 轮询）且只关停自己拉起的实例。
- **构建集成**：顶层 `if (WIN32) add_subdirectory(platform/win)`（零开关自动构建，CI windows-latest build job 顺带覆盖）；ctest 注册 `tsf_probe`（env 注入临时 user_dir + 源码树 dict）——**server + IPC + 引擎端到端无头冒烟进 CI**；新目标 `/utf-8` 用生成器表达式限定 MSVC。
- **T-030a 验收（CI 全绿 6/6）**：windows job 的 tsf_probe 在 runner 上真实跑通“probe 拉起 server → 真词典加载 → 管道往返 → 三路径断言 → SHUTDOWN 持久化退出”全链路。
- **排障三连（CI 日志匿名不可读的破局战法，方法论沉淀）**：
  1. **CI 日志盲区**：Actions job logs API 匿名 403、网页日志要登录——失败原因一度全盲。
  2. **破局①错误广播钩子**：CI Build 步骤失败时把含 `: error ` 的行经 `::error::` workflow command 转成 annotations（匿名可读）。首战即抓到真凶：`tsf-probe.cpp(28): error C1083: Cannot open include 'typelite/im.h'`——**根因是 probe 不链 typelite 时不会传递其 PUBLIC include 路径**（server 链接了所以没报）。修复：`target_include_directories(tsf-probe PRIVATE engine/include)`。
  3. **破局②本地交叉编译防线**：llvm-mingw 便携工具链（GitHub release 下载 84MB，无 sudo）clang 语义复现——抓到 `<string>` 缺失（MSVC/clang 都报）与 `/utf-8` 在 clang 驱动下非法（改 `$<CXX_COMPILER_ID:MSVC>` 生成器表达式）。注意：C1083 当时因手动 `-I` 被绕过没暴露，`<string>` 才是当时看到的错——**同一文件多个错误时先修 include 路径再谈语法**。
  4. mingw 特有差异（MSVC 无需关心）：wmain 需 `-municode`、KNOWNFOLDERID 需 `-luuid`、engine 的 strtol 原型在 llvm-mingw libc++ 头下报错（工具链自身问题，MSVC CI 无恙）。llvm-mingw 存档 .temp/（后续 Windows 代码提交前先过这道本地防线）。
- 坑：proto.h 一次 multiedit 把块注释 `/*` 写坏成 `/ *`（工具替换边界踩到注释前导斜杠），本地 GCC 语法检查抓出后修复；**新增 Windows 头文件也应先过一遍本地 g++ 语法检查**（include 得到的情况下），白捡一道防线。

## 2026-12-07（晨）· 粤语字核查 + 授权合规收口 + tl-sendkey 完全体 + 电源设置

用户日报三题，逐题收口：

- **粤语字完整性（实测结论：完整）**：佢/乜/冇/嘅/哋/喺/咗/啲/嚟/搵/唔/谂/睇/咁/畀/乸/嘢/氹/掂/撳/嗰/攞/噉/嘞/嚿/嗌 全部在表，且编码与本机极点五笔八六、海峰八六**三表完全一致**（佢=wang、乜=nnv、冇=dmb、嘅=kvcq、哋=kfbn、唔=kgkg）；tl-sendkey 实测 wang␠/nnv␠/dmb␠/kvcq␠/kfbn␠/rlwl␠ 均正确上屏。用户记忆码 佢(WNN)、乜(ANN) 与三表全部不符（wnn=亿、ann=蕊，极点亦然）——大概率来自旧 QQ五笔变体或早年自造词；**待用户拍板是否补别名码（不建议：偏离标准且与本机极点不一致）**。与极点表的全量差集 49927 中：zz 便捷符号码 552（本引擎 z 是反查引导，设计边界外，同 D-012）、CJK 扩展 A 6580、PUA 造字区 42795（极点 DOS 造字遗产）——均非缺字。**可选项待拍板：粤语词组表（唔该/你哋/而家等，可按标准词组取码规则自表单字衍生，干净无授权争议）**。
- **授权合规收口（用户问码表法律风险）**：现状=上游 KyleBing/rime-wubi86-jidian **MIT**（LICENSE 全文已核，五笔+拼音同仓库同许可）+ 项目自声明 MIT；风险评估：五笔单字编码系拆分规则的确定性产物（功能性事实），词组表+频度构成汇编作品、风险主要在"祖源授权链"（社区流传、上游已标 MIT，低风险非零）。已落实三动作：①仓库根补 `LICENSE`（此前缺失！项目自身声明 MIT 却没放文本）；②上游许可证全文随仓库分发 `dict/licenses/rime-wubi86-jidian-LICENSE.txt`（MIT 要求副本含版权与许可声明，公开仓库即分发）；③`dict/README.md` 两处陈旧信息更正（阶段 0 的"Apache-2.0 候选"→实测 MIT；"当前文件内为格式示例"→真实数据已导入）。**红线原则：不从 QQ/搜狗/极点等商业输入法安装包提取任何数据文件；补字/补词只做规则自衍生或宽松许可源，推导方法记录在案。**
- **tl-sendkey 完全体**：commit-text / update-preedit-text / g-signal / 裸 D-Bus 订阅四通道全挂 + ibus≥1.5.29 post-process 机制（daemon 缓冲 process 期间信号，客户端 `set_post_process_key_event(TRUE)` + 每键后 `post_process_key_event()` 取回）+ 每键后跑真主循环 150ms。实测可捕获完整链路（preedit `[五笔] w` → COMMIT「你」）。
- **D-006 复坑新形态（重要教训）**：交互 shell 里 `command -v cmake` 命中断链 pip 壳（`~/.local/bin/cmake`，运行时 ModuleNotFoundError）——回退逻辑"command -v 找到即用"不够，必须像 install-user.sh 那样先 `--version` 探活；本次因此连编三天旧二进制、信号调试全在跑旧代码，白烧一轮理论分析。此后任何构建前先 `ls -la` 核对二进制时间戳晚于源文件。
- **工具环境 XDG 重定向实锤**：本工具 shell 的 `XDG_CONFIG/DATA/CACHE_HOME` 全被 TeleAgent 重定向（ibus 地址/组件路径须绝对路径直读；`gsettings get` 读到的是假库——须 `env XDG_CONFIG_HOME=~/.config XDG_DATA_HOME=~/.local/share ...` 前缀才读真实值；**写入走真实 dconf 服务不受影响**）。
- **电源设置（用户需求，已生效并真实读回验证）**：`sleep-inactive-ac-type/battery-type='nothing'`（插电/电池均不自动挂起）+ `idle-delay=uint32 600`（无操作 10 分钟熄屏）。

## 2026-12-04（深夜）· T-020/T-020a 收口：真机三路径验收通过，TypeLite 转正式日用

- **真机验收（用户确认）**：Super+空格切换正常，`wqvb␠`→你好、`nihao␠`→你好、`zni`→反查三路径全过——“成功了，完美”。阶段 2 最难一跳落地：TypeLite 首次在主力机作为真正的输入法工作。
- **调试装备转正为编译开关（TL_IBUS_DEBUG，默认 OFF）**：飞行记录仪+崩溃 backtrace 从“收口后移除”改为 `#ifdef` 门控，release 全部编译剔除；CMake 加 option，需要排障时 `-DTL_IBUS_DEBUG=ON` 随建。验证：零警告、二进制无 `engine-debug.log` 字串、注入三路径全过、日志零增长。排障史注释保留（D-020 出处，供后来者参考）。
- **排障期已验证的完整工具链**：tl-sendkey（直连 daemon 注入键，无 GUI 验证运行时行为）+ TL_IBUS_DEBUG 装备 + imrepl（核心引擎隔离验证）——三层定位法，后续 T-020b/T-025 复用。
- **坑记录**：`pkill -x` 匹配 comm 被 15 字符截断（`typelite-ibus-`），杀引擎须按 PID 或 `pgrep -f` 取号；验证“新二进制”须确认进程 spawn 时间晚于部署时间，勿被存活旧进程误导（本次即中招一次）。
- **T-020/T-020a 双 ✅**；阶段 2 进入日用观察期（验收标准：主力机日用一周无致命伤，至 2026-12-11）。观察项：切换手感/候选排序体感/标点行为/T-020b 跨应用丢码体验；首个候选窗 UI 微调随 T-025。

## 2026-12-04（夜）· 真机首键崩溃根因收口：候选表引用计数 SIGSEGV（T-020a 关键修复）

- **现象**：真机 Super+空格 切 TypeLite 后首键即"死"（无候选无 preedit、直通英文）；极点五笔/智能拼音正常。飞行记录仪显示：按键到达、tl_key 返回正常（ret=1 cands=10，核心引擎无恙），进程随即消失，无 coredump/journal 痕迹。
- **手段**：①引擎内置飞行记录仪（~/.local/share/typelite/engine-debug.log：spawn/tl_open/焦点/每键 in/out）+ SIGSEGV 等信号处理器打印 backtrace；②开发期注入器 tl-sendkey（直连 daemon 自建 InputContext，FocusIn+ProcessKeyEvent，无 GUI 全自动复现）。
- **根因（backtrace 实锤）**：`ibus_lookup_table_append_candidate` 用 `g_object_ref_sink` 接管新建 IBusText 的**浮动引用**（计数不增、表持有）；接入层在 append 之后又 `g_object_unref` → 计数归零对象被释放 → **表内悬空指针** → `update_lookup_table` 序列化遍历时 SIGSEGV（g_variant_builder_add_value 内访坏内存，栈直指 ibus_engine_update_lookup_table→serialize→add_value）。为什么 imrepl 全对而真机必崩：病灶纯在接入层渲染路径，此前冒烟只验证连接与构建，update_ui 从未真正执行过。
- **修复**：候选改"单 IBusText 路径 + append 后禁止 unref"（clear() 统一释放，生命周期闭环经 ibus 源码确认）；preedit/commit 的 unref 保留（signal-emit API 在 emit 期即序列化，实测两路径已过）。同模式接入层全量审计：无第二处。
- **无头验证（tl-sendkey，注入真 daemon）**：`wqvb␠`→commit「你好」（action=2）；`nihao␠`→commit「你好」；`zni`→反查 preedit='z ni' cands=10；引擎进程全程存活、零新增 CRASH。
- **遗留**：飞行记录仪/崩溃处理器暂留真机版（待用户三路径验收后撤、或改 TL_IBUS_DEBUG 编译开关，随 T-025 打磨）；tl-sendkey 入库 platform/linux/（TL_BUILD_IBUS=ON 随建，CI ibus job 仅编译不运行）。

## 2026-12-04（下午）· 真机激活排障：ibus 用户级注册三重限制收口（T-020a 前置）

用户反馈 `ibus restart` 后 GNOME 输入源里没有 TypeLite。排查发现**四层问题**，全部收口：

- **根因 1（方案性）**：ibus 上游不支持用户级 component 目录——`ibusregistry.c` 的 `ibus_registry_load()` 里用户目录路径被 `#if 0` 关闭，还挂着 `FIXME Should we support install some IME in user dir?`。此前部署到 `~/.local/share/ibus/component/` 的方案建立在错误假设上（上游源码实证）。
- **根因 2（文件名）**：registry 的 `load_in_dir` 只认 `.xml` 后缀，部署名 `org.freedesktop.IBus.TypeLite.component` 直接被 continue 跳过。
- **根因 3（字段）**：component 缺 `<textdomain>` → 序列化时 `g_variant_new_string(NULL)` 触发 GLib-CRITICAL，组件进不了缓存。
- **修复（已验证）**：改名 `typelite.xml` + 补 `<textdomain>ibus-typelite</textdomain>` + **`IBUS_COMPONENT_PATH` 环境变量**（官方唯一扩展点；strace + write-cache 双重验证：新缓存完整序列化 TypeLite 组件，含 exec/textdomain/源路径）。注入方式 `~/.config/environment.d/60-typelite.conf`（systemd user 会话标准机制，daemon 由 systemd 拉起必继承）。
- **根因 4（我上轮的错误指引）**：`ibus restart` 在 systemd 管理的 Ubuntu 24.04 GNOME 上**有害**——手动拉起的 `-drx` daemon 抢占 `org.freedesktop.IBus` DBus name，systemd 单元 claim 不到 name → 90s 启动超时 → 崩溃循环（日志实测 12 圈）。已 kill 孤儿 daemon，服务 15:05:06 恢复稳定。install-user.sh 提示语已改为 `systemctl --user set-environment + restart`。
- **daemon 缓存陷阱**：`~/.cache/ibus/bus/registry` 存在且系统目录 mtime 未变时 daemon 不重扫（observed_paths 不含新目录，新 component 永远检测不到）——install-user.sh 现在部署后自动删缓存；本次已删。
- **排查工具坑**：本工具 shell 的 `XDG_CACHE_HOME` 重定向到 `~/.cache/TeleAgent`，write-cache 写的缓存与用户会话 daemon 的 `~/.cache` 不是一处，勿据此误判（已按此修正过一次结论）。

- **追加发现（16:30，第二次失败后）**：`IBUS_COMPONENT_PATH` 语义是**替换而非追加**（`ibus_registry_load` 源码 if/else 二选一）——单设用户目录会把系统组件全部排除，daemon 按名字找不到 `org.freedesktop.IBus.Config` 组件（dconf），报 “Can not execute default config program” 直接退出（`bus/main.c:293` 实证）。正确值必须双路径“用户目录:系统目录”。已改 install-user.sh/environment.d，write-cache 实测缓存同时收录 TypeLite + dconf/memconf config 组件。

**待用户**：`systemctl --user set-environment IBUS_COMPONENT_PATH=...` + `restart` 服务（或注销重登，environment.d 已持久化）→ GNOME 添加 TypeLite → 三路径验收。

## 2026-12-04（午后）· 阶段 2 部署与冒烟收口：引擎运行时验证通过（T-020）

- **依赖与部署**：libibus-1.0-dev 1.5.34~rc2 已装；install-user.sh 一键构建部署成功，部署四件套核验（二进制可执行 / component XML 校验通过 / 码表 3.2M 就位 / 零告警构建）。
- **运行时冒烟排查（首次失败 → 收口）**：独立运行引擎报 `ibus_factory_new: assertion 'G_IS_DBUS_CONNECTION' failed`。根因：测试 shell 缺 `IBUS_ADDRESS` 环境变量，ibus 按 `DISPLAY=:0` 读到的是 5 月 26 日的旧地址文件（对应 daemon 已死）；本机实为 Wayland 会话，活跃 daemon（`-drx`）地址在 `~/.config/ibus/bus/…-unix-wayland-0`。export 活跃地址后冒烟即过（exit=124，主循环正常）→ **代码无 bug**；真实运行时 ibus-daemon 拉起引擎必然注入地址，该失败只出现在手工裸跑场景。
- **顺手加固**：main 加 `ibus_bus_is_connected` 检查 + 友好报错（对齐 ibus-table 等主流引擎做法），无地址时 exit=1 带提示，不再裸断言崩溃。
- **待用户激活（T-020a）**：GNOME 添加「TypeLite」→ 三路径验收（wqvb␠ / nihao␠ / zni）→ 日用转正。（原指引 `ibus restart` 在 systemd 管理下有害，已作废，见下午排障条目）

## 2026-12-04 · 阶段 2 开工：框架判定纠正 + ibus 引擎落盘（T-020）

- **重大环境事实纠正（D-018）**：开工前的环境核查发现主力机实际运行 **ibus**（极点五笔86 = ibus-table-wubi、拼音 = ibus-libpinyin、GNOME 默认框架），并非方案假设的 Fcitx5——机上无任何 fcitx5 包；im-config 残留的 fcitx5 签名系 2025 年试装痕迹。原 D-009 的 Fcitx5 路线建立在审查时的错误推断上。用户拍板改接 ibus：零系统改动、装上即用，ibus C API 对接自有 C ABI 与 ibus-libpinyin 同路线。审查报告对 Fcitx5 的论证（R-115 候选窗用框架 UI）移植到 ibus 同样成立。
- **typelite-ibus.c（接入层"传声筒"）**：GObject/IBusEngine 子类；键值翻译（keysym→TLK_*/ASCII，空格=TLK_SPACE 契约）；preedit=模式指示+编码串（下划线属性）；IBusLookupTable 渲染候选（反查/拼音路径候选后附 W: 码）；commit_string 上屏；candidate-clicked 信号复用数字选词同一路径；TLA_COMMIT_PASS=commit+返回 FALSE 让键继续走；Super/Hyper/Meta/CapsLock 直通不劫持；focus_out/reset 清码。
- **已知取舍（T-020b）**：TLService 单实例共享所有输入上下文，focus_out 清码防跨窗口串扰——切换应用时未上屏编码丢失；每上下文独立状态需 ABI v3，视日用体验再立项。
- **部署全家用户级（部署无 sudo）**：~/.local/libexec/typelite-ibus-engine + ~/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component（component 格式参照 /usr/share/ibus/component/libpinyin.xml）+ ~/.local/share/typelite/dict 码表；tools/install-user.sh 一键构建部署（自动适配 D-006 的 cmake 断链）。
- **外围**：根 CMake 加 TL_BUILD_IBUS 选项（默认 OFF，三平台矩阵不受影响）；CI 新增第四个 job "ibus engine (ubuntu)"（apt 装 libibus-1.0-dev + 编译验证）；platform/linux/README 重写为 ibus 路线。
- **阻塞**：libibus-1.0-dev 安装需 sudo 密码（免密不可用），由大佬执行后继续：编译部署 → 三路径真机验收（wqvb␠ / nihao␠ / zni）→ 日用转正。

## 2026-12-04（深夜）· 阶段 1 收口：用户词典 + 配置系统 + 长文验收（T-008/009/011）

- **新模块**：json.{h,cpp}（零依赖 mini-JSON：递归下降、深度上限 24、\uXXXX 含代理对、原子写盘工具）、config.{h,cpp}、user_dict.{h,cpp}（learn/custom/blocked 三段式，4096 条 LRU 淘汰、32 次自动落盘）。
- **ABI v2 → v2.2（D-017，纯追加）**：tl_user_add / tl_user_delete / tl_user_block；自造词五笔码按四档规则从各字全码派生（2字=2+2、3字=1+1+2、≥4字=1+1+1+末1）、拼音由各字最高频拼音拼接（缺则仅五笔路径）；删除走索引重建（≈0.5s，手动操作可接受）。
- **mixer 接入**：push() 屏蔽过滤；apply_user() 层内学习加成 + stable_sort（t1/t2/t3 与拼音/反查路径统一）；RAW_MAX/前缀数/;/开关/标点顶屏全部配置化；commit_candidate 调 user_->learn。
- **dict_store**：load() 开头全清（修复重入叠加缺陷）；新增 pinyin_of_（单字→最高频拼音）、add_override/pinyin_override（自造词注入，norm=1.5 顶格置顶）。
- **config 语义定稿**：缺失/损坏/字段异常一律回默认值（不保留旧值），配置文件即唯一事实源。
- **测试**：test_user.cpp 七组用例（学习重排/自造词派生/屏蔽/删除/持久化重开/配置开关/损坏容错）；发现"小蜜"竟在基础词库（wubi ihpn + pinyin xiaomi 各有）→ 测试词改"顺蜜"；"ggfh 上屏'一直'非'一起'"系词库 weight 排序正确（一直 30 > 一起 20），非缺陷。
- **T-011 长文验收**：连续 10 词+2 标点（你好/的/五笔/拼音/混合/输入法/打字/一起(数字选词 2)/输入）全部正确上屏。
- **T-070 基线实测**：冷启 0.45s（19.4 万行 TSV 全解析），延至阶段 2 初与 Fcitx5 常驻启动路径一并做二进制缓存。
- **验证**：三套构建全绿（常规零警告 / 严格 -Werror 零错误 / ASan+UBSan 通过含新模块）。
- **行为备注**：学习重排在干净 user dir 立即生效（您好一次反超你好）；带历史计数时历史高频词正确压制（你好 c=2>cmax=1 时仍居首）——评分公式按设计工作。

## 2026-12-04（夜）· T-001b2 建仓推送 + CI 首绿，阶段 0 正式收口

- 用户网页建仓后执行：`git remote add origin git@github.com:zhengyongz/typelite.git` + `git push -u origin master`。
- **CI 首推即绿**（run 47249467535，提交 `8746749`）五 job 全过：build(ubuntu 21s) / build(windows 33s) / build(macos 22s) / strict warnings(ubuntu 60s) / asan+ubsan(ubuntu 21s)。Windows/macOS 首次跨平台编译通过，验证 `NOT WIN32` 条件正确排除 imrepl、C ABI 与引擎在三大平台全量可编译。
- 备注：推送后 runs API 有约 10s 延迟才显示 queued；contents API 对刚推的路径亦有缓存延迟，勿误判文件缺失。
- 阶段 0 验收标准（冒烟全过 / 严格告警零警告 / 三平台 CI 绿）全部达成，TASKS T-001b2 ✅。

## 2026-12-04（晚）· 阶段 1 开工：引擎核心首版落地

用户拍板开工（含 git 首提），D-011 混输延长 / D-012 z 万能键不做。

- **git 首提 `0c62888`**（T-001b1）：阶段 0 全量 25 文件；T-001b2 建仓推送待用户网页操作。
- **真实数据导入（T-002/T-003）**：`tools/import_rime.py` 从极点仓库（实测 LICENSE 为 MIT，较审查报告所言 Apache-2.0 更宽松，台账更正）导入：五笔单字 25861（同字多码并存：你=wq/wqi/wqiy）+ 词组 67875（码长恒 4 断言全过）+ AOSP 拼音 100693 词条 + 415 音节（含 ha/m/n 等口语音节，415 vs 标准 410 的来源）。脏行仅 1 条（`白狐 白狐`）跳过告警；拼音表多字词 code 为空分隔音节串，按契约去空格后入库。两表 weight 量纲不同（10/20 步进 vs 0/1 步进），引擎加载时 log10 归一 + 锚点对齐。
- **引擎核心首版**：`dict_store.{h,cpp}`（合并索引、前缀查询 lower_bound、音节 DP 切分、频度归一）+ `mixer.{h,cpp}`（双路径并行裁决、tier 0~3 排序、编译期防越界）+ service 装配。
- **ABI v2 → v2.1（D-014）**：新增 `TLA_COMMIT_PASS`（标点顶首选：上屏 commit_text 且本键原样转发）——实现期发现的必要动作，TSF/Fcitx5/IMKit 均支持此模式。
- **z 双轨定稿（D-013）**：实现中发现"z=反查引导符"与"z=拼音首字母"（zhongguo/做 zuo）不可区分 → 数据裁决双轨：能作拼音解释则正常拼音，否则去 z 反查；且**拼音路径单字候选一律附五笔全码注释**（打拼音顺带学五笔）。mixed-input.md §5 已重写。
- **一级简码现实（D-015）**：极点表 k=中/口、g=一/王多候选并存 → allow_direct_commit 语义从"唯一精确命中"修正为"空格可直上屏"（不要求唯一）；阶段 1 一律不自动上屏（保留混输延长的可能性）。
- **imrepl 双模式（T-010）**：TTY 交互（termios raw、反显高亮候选、⏎ 提示）+ 管道演示模式（无 TTY 自动降级，逐键打印模式/候选/上屏，供脚本与 CI 演示）。
- **冒烟扩展（T-011a）**：test_mixer.cpp 覆盖 mixed-input §8 八用例 + 契约扩展（标点顶屏/回车原样/数字选词/退格取消/高亮移动），真实数据驱动，TL_DICT_DIR 编译期注入；test_engine_stub 改为空表模式契约（inert 语义：数据未加载时引擎完全让路，打字不受阻）。
- **验证**：三套构建全绿（常规零警告/严格 -Werror 零错误/ASan+UBSan 冒烟通过）；imrepl 管道演示 5 连击无误（wqvb→你好、zhongguo→中国、kwwl→中华人民共和国、zni→反查你[W:wqiy]、k→一级简码中）。
- **修复过程记录**：状态泄漏（用例间 raw 未清→测试加 ESC）、空表卡字（inert 修复）、z 双轨（zhongguo 走了反查的规格缺陷）、tcflag_t sign-conversion、键域正则漏 l。
- **剩余**：T-008 用户词典、T-009 配置系统、T-011 整篇长文验收、T-070 dict 二进制缓存（当前每次启动全解析 19.4 万行 ≈0.5s）。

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

**修复**：write_atomic 的 rename 在 Windows 不能覆盖已存在文件（POSIX 可以），导致 dict.json 第 2 次起保存静默失败、持久化断言挂（本地 Linux 三套全绿、仅 Windows CI 复现——跨平台 CI 首次抓住真 bug）。
