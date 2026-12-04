# 用户数据文件（userdata）

> 引擎在 `user_dir` 下读写两个 JSON 文件；手工编辑后调 `tl_reload` 热生效。
> 文件全部可手工编辑，损坏/缺失一律安全降级（配置回默认、词典置空），输入法不会挂。

## config.json —— 配置（T-009）

| 键 | 类型 | 默认 | 范围 | 含义 |
|---|---|---|---|---|
| `user_lambda` | number | 0.5 | 0~5 | 学习词频加成系数（mixed-input §4 的 λ） |
| `select_semicolon` | bool | true | — | `;`/`'` 选二三候选（false 时转标点顶屏规则） |
| `commit_on_punct` | bool | true | — | 标点顶首选（TLA_COMMIT_PASS）；false 时标点直通、编码区保留 |
| `max_raw` | number | 32 | 1~64 | 编码串长度上限（拼音延长后） |
| `wubi_prefix_n` | number | 5 | 0~10 | tier3 五笔前缀候选数 |
| `pinyin_prefix_n` | number | 6 | 0~10 | tier3 拼音前缀候选数 |

示例：

```json
{"user_lambda": 0.8, "select_semicolon": false}
```

未列出的键取默认；字段类型错误取默认。

## dict.json —— 用户词典（T-008）

```json
{
  "version": 1,
  "learn":   {"你好": 32, "中华人民共和国": 5},
  "custom":  [{"text": "顺蜜", "code": "kdpn", "pinyin": "shunmi"}],
  "blocked": ["某词"]
}
```

| 段 | 引擎行为 |
|---|---|
| `learn` | **词频自学习**：每次上屏 count+1；候选层内按 `score × (1 + λ·log10(1+c)/log10(1+cmax))` 提升。上限 4096 条，超限淘汰计数最小者 |
| `custom` | **自造词**：五笔码按下表规则从各字全码派生，拼音由各字最高频拼音拼接。派生不出（字不在码表）则拒绝，不硬造 |
| `blocked` | **屏蔽**：任何候选路径出现即过滤（含基础码表词条），并从 learn 移除。解除屏蔽：从此数组删除 + `tl_reload` |

### 自造词取码派生规则（与词组码表同源，dict/README.md 四档）

| 词长 | 派生 |
|---|---|
| 2 字 | 首字前两码 + 末字前两码 |
| 3 字 | 前两字各首码 + 末字前两码 |
| ≥4 字 | 前 1、2、3 字及末字各首码 |

## 持久化策略

- 写入走 `xxx.json.tmp` + `rename`（原子替换，不会写坏旧文件）。
- learn 每 32 次自动落盘一次，其余在 `tl_close` 落盘；custom/blocked 即改即存。
- 只读使用（不学习不自造）不产生任何文件。

## 管理入口（ABI v2.2，平台层可绑快捷键）

| 函数 | 作用 |
|---|---|
| `tl_user_add(text)` | 自造词入库（码/音自动派生），立即可查 |
| `tl_user_delete(text)` | 删除自造词（不动基础码表；内部重建索引 ≈0.5s） |
| `tl_user_block(text)` | 屏蔽候选词（对基础码表词条同样有效） |
