# TypeLite for Windows · 安装说明

五笔 86 + 拼音混输入法：默认五笔，忘码直接拼音，同窗候选，`z` 开头反查五笔码。

## 安装（免管理员，约 30 秒）

1. 解压 `typelite-win-dist.zip`
2. 双击 `install.bat`
3. 若输入法列表（Win+空格）还没出现「TypeLite」：**注销重登一次**（或重启）——TSF 注册表已有，GNOME 式热加载在 Windows 上偶有延迟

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

- `typelite-server.exe`：引擎宿主（单实例，登录自启），负责词典与学习
- `typelite-tsf.dll`：注入各应用的输入服务，经命名管道连 server
- server 没在跑时首键会自动拉起（首次约 0.5 秒）

## 卸载

双击 `uninstall.bat`（同样免管理员）。用户词典与学习数据保存在
`%APPDATA%\TypeLite`，卸载不会删除；清除彻底请手动删该目录。

## 排障

- `tsf-probe.exe --ping`：检查 server 是否存活
- `tsf-probe.exe -i`：交互式喂码，复现问题时用
- `tl-tsf-register-check.exe`：注册链自检（注册→断言→注销）

---
*TypeLite · v0.0.x alpha · MIT · github.com/zhengyongz/typelite*
