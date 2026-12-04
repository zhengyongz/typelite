# tools/ —— 数据加工脚本

均为 Python 3 标准库脚本（零第三方依赖），一次生成、结果入库 dict/。

| 脚本 | 阶段 | 状态 |
|---|---|---|
| `import_rime.py` | T-002/T-003 | ✅ 已建（2026-12-04）：从 `KyleBing/rime-wubi86-jidian`（实测 MIT）导入五笔与 AOSP 拼音数据。用法：先 `git clone --depth 1 https://github.com/KyleBing/rime-wubi86-jidian.git .temp/`，再 `python3 tools/import_rime.py`（`--no-district` 可排除行政区域词库）。断言：词组码恒 4 / 单字码 1~4 / 同字多码保留 / 脏行跳过超 1% 即整体失败 |
| `build_pinyin.py` | —— | ⛔ 不再需要（拼音词表与音节表由 import_rime.py 同源产出） |
| `qq_wubi_export.py` | T-040 | ⏳ 待建：QQ五笔用户词库导出 → 本项目用户词典格式（T-008 落地后做） |

原则：

- 源数据（极点仓库 clone 等）不入本仓库（.gitignore 已含 .temp/），脚本记录来源与提取规则，任何人可重现。
- 导入脚本对不规则数据**跳过并告警**（超 1% 判系统性失败），不做静默修正。
