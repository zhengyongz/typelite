#!/usr/bin/env python3
"""
import_rime.py —— 极点五笔86 码表 → TypeLite TSV (T-002/T-003)

数据源：KyleBing/rime-wubi86-jidian（MIT License，含 AOSP PinyinIME 派生词表）
  - wubi86_jidian.dict.yaml            主码表（单字+词组）
  - wubi86_jidian_extra.dict.yaml      扩展词库
  - wubi86_jidian_extra_district.dict.yaml 行政区域词库
  - pinyin_simp.dict.yaml              拼音词表（AOSP PinyinIME 词库派生）

源文件不入本仓库（tools/README.md 原则）；本脚本从 .temp/rime-wubi86-jidian
读取，生成结果整体替换 dict/ 下四个数据文件。

输出与断言（dict/README.md 约定）：
  wubi86.chars.tsv   编码\t单字\t频度   单字编码长 1~4，键域 a~y
  wubi86.words.tsv   编码\t词组\t频度   词组编码长 恒 4，键域 a~y
  pinyin.dict.tsv    词条\t拼音串\t频度
  syllables.txt      音节表（由拼音表 code 列收集去重）

频度：TSV 存原始 weight；两表量纲不同（五笔以 10 为步进、拼音以 1 为步进），
引擎加载时按 dict/README.md 归一化公式处理。本脚本只输出统计供锚点核对。

用法：python3 tools/import_rime.py [--src DIR] [--no-district]
"""
import argparse
import re
import sys
from collections import defaultdict
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_SRC = REPO / ".temp" / "rime-wubi86-jidian"

WB_FILES = ["wubi86_jidian.dict.yaml",    # 主表
            "wubi86_jidian_extra.dict.yaml"]  # 扩展词库
PY_FILE = "pinyin_simp.dict.yaml"

CJK_RE = re.compile(r"^[\u3400-\u9fff\uf900-\ufaff]+$")  # CJK 统一表意（含扩展A/兼容区）
WB_KEY_RE = re.compile(r"^[a-y]{1,4}$")
PY_RE = re.compile(r"^[a-z]+( [a-z]+)*$")  # 单音节或空格分隔音节串（rime 多字词格式）
MAX_SKIP_RATIO = 0.01  # 跳过行占比超过 1% 视为系统性数据问题，整体失败


def parse_rime_dict(path: Path):
    """解析 rime dict YAML：'...' 之后为 TSV 数据（text\\tcode\\t[weight]）。"""
    rows, in_data, skipped_meta = [], False, 0
    for line in path.read_text(encoding="utf-8").splitlines():
        if not in_data:
            if line.strip() == "...":
                in_data = True
            continue
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) < 2:
            skipped_meta += 1
            continue
        text, code = parts[0].strip(), parts[1].strip()
        weight = int(parts[2]) if len(parts) >= 3 and parts[2].strip() else 1
        rows.append((text, code, weight))
    return rows, skipped_meta


def skip_or_die(fname: str, text: str, code: str, skips: list, total: int):
    """单行数据非法：跳过并告警；占比超 1% 判系统性失败。"""
    skips.append(f"{fname}: text={text!r} code={code!r}")
    if len(skips) > MAX_SKIP_RATIO * total:
        sys.exit(f"[断言失败] 跳过行超 {MAX_SKIP_RATIO:.0%}（{len(skips)}/{total}），"
                 f"疑似源数据格式变化，人工核查：{fname}")


def dump_tsv(path: Path, header_lines, cols):
    """cols: list of tuples（已排序）。表头 # 注释记录来源与规则，可复现。"""
    with path.open("w", encoding="utf-8") as f:
        for h in header_lines:
            f.write(f"# {h}\n")
        for row in cols:
            f.write("\t".join(str(c) for c in row) + "\n")
    return len(cols)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=str(DEFAULT_SRC))
    ap.add_argument("--no-district", action="store_true",
                    help="不导入行政区域词库")
    args = ap.parse_args()

    src = Path(args.src)
    if not src.exists():
        sys.exit(f"源目录不存在：{src}（先 git clone --depth 1 "
                 f"https://github.com/KyleBing/rime-wubi86-jidian.git）")

    dict_dir = REPO / "dict"
    dict_dir.mkdir(exist_ok=True)
    src_note = "KyleBing/rime-wubi86-jidian (MIT)，生成命令见 tools/README.md"

    # ── 五笔：主表 + 扩展（+ 行政区域） ──────────────────────────
    files = list(WB_FILES)
    if not args.no_district:
        files.append("wubi86_jidian_extra_district.dict.yaml")

    chars = defaultdict(int)   # (code, text) -> max weight
    words = defaultdict(int)
    stats = defaultdict(int)
    skips = []

    for fname in files:
        rows, _ = parse_rime_dict(src / fname)
        for text, code, w in rows:
            if not CJK_RE.match(text):
                stats["filtered_non_cjk"] += 1
                continue
            if not WB_KEY_RE.match(code):
                skip_or_die(fname, text, code, skips, len(rows))  # 脏行：跳过+告警
                continue
            if len(code) == 4 and len(text) > 1:
                words[(code, text)] = max(words[(code, text)], w)
            else:
                chars[(code, text)] = max(chars[(code, text)], w)

    # 断言：词组编码恒 4（上面分支已保证）；单字另查长度
    for (code, text) in chars:
        if not (1 <= len(code) <= 4):
            sys.exit(f"[断言失败] 单字编码长度越界：{text} {code}")

    chars_rows = sorted(chars.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1]))
    words_rows = sorted(words.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1]))
    n_chars = dump_tsv(dict_dir / "wubi86.chars.tsv",
                       ["五笔86 单字码表 · 编码<TAB>单字<TAB>频度（原始 weight）",
                        f"来源：{src_note}；同字多码行并存（简码+全码）为正常数据"],
                       [(c, t, w) for (c, t), w in chars_rows])
    n_words = dump_tsv(dict_dir / "wubi86.words.tsv",
                       ["五笔86 词组码表 · 编码<TAB>词组<TAB>频度（原始 weight）",
                        f"来源：{src_note}；取码四档规则见 dict/README.md，码长恒 4",
                        "导入范围：主表 + 扩展 + 行政区域"
                        + ("" if args.no_district else "（--no-district 可排除）")],
                       [(c, t, w) for (c, t), w in words_rows])

    # ── 拼音：词表 + 音节收集 ────────────────────────────────────
    py_rows, _ = parse_rime_dict(src / PY_FILE)
    pinyin = defaultdict(int)
    syls = set()
    py_skips = []
    for text, code, w in py_rows:
        if not CJK_RE.match(text):
            stats["filtered_non_cjk"] += 1
            continue
        if not PY_RE.match(code):
            skip_or_die(PY_FILE, text, code, py_skips, len(py_rows))
            continue
        # 契约：TSV 中音节间无分隔（引擎 DP 切分，见 mixed-input.md §3）
        code_plain = code.replace(" ", "")
        pinyin[(text, code_plain)] = max(pinyin[(text, code_plain)], w)
        syls.update(code.split(" "))  # 每个音节进入集合（多字词的权威切分也计入）
    py_sorted = sorted(pinyin.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1]))
    n_py = dump_tsv(dict_dir / "pinyin.dict.tsv",
                    ["拼音词条 · 词条<TAB>拼音串<TAB>频度（原始 weight，AOSP 词频量纲）",
                     f"来源：{src_note}；拼音无声调、音节间无分隔"],
                    [(t, c, w) for (t, c), w in py_sorted])
    n_syl = dump_tsv(dict_dir / "syllables.txt",
                     ["全拼合法音节表（无声调）· 每行一个 · 由拼音表 code 列收集",
                      f"来源：{src_note}"],
                     [(s,) for s in sorted(syls)])

    # ── 统计报告（锚点核对用） ──────────────────────────────────
    w_max = max((w for _, w in chars_rows), default=0)
    p_max = max((w for _, w in py_sorted), default=0)
    print(f"五笔单字   ：{n_chars:6d} 条（weight max={w_max}）")
    print(f"五笔词组   ：{n_words:6d} 条（码长断言全部通过）")
    print(f"拼音词条   ：{n_py:6d} 条（weight max={p_max}，AOSP 量纲）")
    print(f"音节表     ：{n_syl:6d} 个（预期约 410，偏差大时人工核对）")
    if stats["filtered_non_cjk"]:
        print(f"过滤非中文词条：{stats['filtered_non_cjk']} 行（英文直通行等）")
    for s in skips + py_skips:
        print(f"⚠ 跳过脏行：{s}", file=sys.stderr)
    print(f"跳过脏行合计：{len(skips) + len(py_skips)} 行")
    print("dict/ 四文件已整体替换 ✅")


if __name__ == "__main__":
    main()
