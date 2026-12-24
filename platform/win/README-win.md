# TypeLite for Windows · 安装说明

五笔 86 + 拼音混输入法：默认五笔，忘码直接拼音，同窗候选，`z` 开头反查五笔码。

## 安装（约 30 秒）

1. 解压 `typelite-win-dist.zip`
2. 双击 `install.bat`——会请求**一次**管理员权限（Windows 注册输入法必须写系统级
   注册表，与所有主流输入法一致），点「是」
3. 若输入法列表（Win+空格）还没出现「TypeLite」：**注销重登一次**（或重启）

日用阶段零权限，无需管理员。

## 试用（Win + 空格 切到 TypeLite）

| 输入 | 结果 |
|---|---|
| `wqvb` 空格 | 你好（五笔全码） |
| `nihao` 空格 | 你好（拼音） |
| `zni` | 反查：按拼音出字、候选注释附五笔码 |
| `kgvb` 空格 | 唔好（粤语词） |

- 编码区直接内嵌在光标处；候选窗跟随光标，鼠标点词选词、滚轮翻页
- 回车上屏原码、ESC 取消、退格删码——与 Linux 版完全一致

## 进程模型

- `typelite-server.exe`：引擎宿主（单实例，登录自启，无窗口），负责词典与学习
- `typelite-tsf.dll`：注入各应用的输入服务，经命名管道连 server
- server 没在跑时首键会自动拉起（自动拉起后下一键生效）

## 卸载

双击 `uninstall.bat`（会请求一次管理员权限，注销系统级注册）。用户词典与学习数据
保存在 `%APPDATA%\TypeLite`，卸载不会删除；清除彻底请手动删该目录。

## 排障

遇到问题（安装失败 / 闪退 / 无法输入）时的处理顺序：

1. **`collect-diag.bat`**——一键收集诊断包（崩溃事件日志 Event 1000 / 注册状态 /
   TypeLite 日志与 crash 记录 / WER 报告 / 进程状态），产出桌面
   `typelite-diag.txt`，发回即可
2. **`tl-tsf-register-check.exe --status`**——注册状态只读报告
3. `tsf-probe.exe --ping`：检查 server 是否存活

**问题复现排查开关**（设置环境变量后注销重登生效；用于把崩溃/无输入二分定位）：

| 变量 | 效果 |
|---|---|
| `TL_TSF_NOCAND=1` | 完全禁用自绘候选窗（若不崩了 → 嫌疑在候选窗链） |
| `TL_TSF_NOCOMPOSITION=1` | 跳过全部编辑会话（键被吞但不上屏；若不崩了 → 嫌疑在组合串/上屏链） |
| `TL_LOG=1` | DLL 运行日志（按键/IPC/渲染路径打点，`%APPDATA%\TypeLite\log\`） |

两个开关可组合成四象限快速定位。程序内部异常已被防护层捕获（不会拖崩宿主应用），
崩溃现场自动落在 `%APPDATA%\TypeLite\crash\`（minidump 保留最近 5 个）；
配合分发包内附带的 PDB 文件可解析出符号行号。

---
*TypeLite · v0.0.x alpha · MIT · github.com/zhengyongz/typelite*
