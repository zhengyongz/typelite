#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
make_cantonese.py —— 粤语词组表生成器（T-045，2026-12-15）
================================================================
授权合规（红线）：本表 **不含任何商业输入法提取数据**——词组清单为
常见粤语口语词汇（不受版权保护的通用词汇），五笔编码按 dict/README.md
「取码四档规则」从本仓库 MIT 数据源（wubi86.chars.tsv）的单字全码
自动派生，方法可复现：改 WORDS 清单重跑本脚本即得新表。

取码规则（与 engine/src/service.cpp derive_wubi_code 一致）：
  二字词：第 1 字前两码 + 第 2 字前两码
  三字词：第 1 字首码 + 第 2 字首码 + 第 3 字前两码
  四字及以上：前三字各首码 + 末字首码
单字全码 = 表内最长码（含末笔识别码位：两根字 3 位如 好=vbg、
三根以上 4 位）；同字多条同长时取 weight 最大。任一字无全码则
整词剔除（不硬造），stderr 打告警。

weight 策略：全表统一 500000（中上频度段）——粤语词并入五笔索引后，
同码竞争时靠前但不压制基础表头部词；表内无差异排序由用户学习接管。

用法：python3 tools/make_cantonese.py > dict/cantonese.words.tsv
"""
import sys
from pathlib import Path

# ---- 粤语词组清单（家庭日用 + 孩子场景；随时增补后重跑） ----
WORDS = [
    # 待人接物
    "唔该", "唔使", "唔好", "唔系", "系咪", "系呀", "多谢",
    # 人称
    "你哋", "我哋", "佢哋", "阿爸", "阿妈", "阿爷", "阿嫲", "阿公", "阿婆",
    "靓仔", "靓女",
    # 时间
    "而家", "咁样", "头先", "第日", "听日", "寻日",
    # 疑问
    "乜嘢", "边度", "点解",
    # 起居饮食
    "饮茶", "冲凉", "瞓觉", "早唞", "得闲", "食饭", "饮水", "食咗",
    "去咗", "嚟咗", "云吞", "雪柜", "冷气", "番枧", "眼瞓",
    # 日常活动
    "屋企", "返工", "放工", "出街", "搭车", "落车", "睇戏", "睇书",
    "倾偈", "拍拖", "埋单", "搞掂",
    # 状态形容
    "好叻", "犀利", "冇事", "犀利",
    # 三字
    "睇电视", "玩游戏", "旅游巴", "唔使惊", "落大雨", "好犀利", "饮早茶",
    # 四字（孩子最爱：交通工具）
    "双层巴士",
]

CHARS_TSV = Path(__file__).resolve().parent.parent / "dict" / "wubi86.chars.tsv"
OUT_WEIGHT = 500000


def load_full_codes():
    """char -> 最长码（同长取 weight 最大；无则不入）"""
    full = {}
    with open(CHARS_TSV, encoding="utf-8") as fp:
        for line in fp:
            if line.startswith("#") or not line.strip():
                continue
            parts = line.rstrip("\n").split("\t")
            if len(parts) != 3:
                continue
            code, text, weight = parts[0], parts[1], parts[2]
            if len(text) != 1:  # 仅单字行
                continue
            try:
                w = int(weight)
            except ValueError:
                continue
            cur = full.get(text)  # (weight, code)，取最长优先
            if cur is None:
                full[text] = (w, code)
            elif len(code) > len(cur[1]) or (
                len(code) == len(cur[1]) and w > cur[0]
            ):
                full[text] = (w, code)
    return full


def derive(chars, full):
    """四档规则派生；任一字无全码或全码不足 2 位返回 None（不硬造）"""
    codes = []
    for ch in chars:
        c = full.get(ch)
        if c is None or len(c[1]) < 2:
            return None, ch
        codes.append(c[1])
    n = len(codes)
    if n == 2:
        code = codes[0][:2] + codes[1][:2]
    elif n == 3:
        code = codes[0][0] + codes[1][0] + codes[2][:2]
    else:
        code = codes[0][0] + codes[1][0] + codes[2][0] + codes[-1][0]
    return (code if len(code) == 4 else None), None


def main():
    full = load_full_codes()
    rows, skipped, seen = [], [], set()
    for word in WORDS:
        if word in seen:
            continue  # 清单去重
        seen.add(word)
        code, missing = derive(word, full)
        if code is None:
            skipped.append(f"{word}（缺字全码：{missing}）")
            continue
        rows.append((code, word))
    rows.sort(key=lambda r: (r[0], r[1]))

    print("# 粤语词组表 · 编码<TAB>词组<TAB>频度")
    print("# 来源：词组清单为常见粤语口语词汇（通用词汇不受版权保护）；")
    print("#       五笔编码按取码四档规则从 wubi86.chars.tsv（MIT）单字全码自动派生，")
    print("#       生成器 tools/make_cantonese.py，方法可复现（T-045，2026-12-15）")
    for code, word in rows:
        print(f"{code}\t{word}\t{OUT_WEIGHT}")

    if skipped:
        print(
            f"warning: 剔除 {len(skipped)} 词（无 4 位全码不硬造）："
            + "、".join(skipped),
            file=sys.stderr,
        )
    print(
        f"info: generated {len(rows)} entries", file=sys.stderr
    )


if __name__ == "__main__":
    main()
