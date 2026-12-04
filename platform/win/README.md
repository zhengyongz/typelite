# 平台接入层 · Windows（阶段 3）

## 技术路线
- **框架**：TSF（Text Services Framework）COM 服务器——现代接口，
  UWP/Office 兼容所必需；不走 IMM32 老接口
- **候选窗**：Win32 原生窗口（备选 Direct2D 绘制），永不抢焦点
  （TSF 没有框架级候选窗，自绘是 Windows 侧的必然，与 Linux/mac
  "优先用框架 UI"的路线不同属框架能力差异，非遗漏）
- **安装器**：NSIS（与 DocLite 同款链路）
- **参考实现**：开源小狼毫（Weasel）的 TSF 前端——不通读一遍不动手

## 已知天坑（提前备案）
- COM 生命周期/引用计数；TSF 激活重入（UWP 沙箱、Office 特殊行为）
- 每键往返必须亚毫秒级（引擎查询预算远小于渲染）
- 用户最低配置目标：1366×768 集显（与现有 Windows 机一致）

## 接入约定
与 linux/mac 相同：仅经 `im.h`（v2）C ABI 调用引擎，逻辑零重复。
空格译为 `TLK_SPACE`（macOS/Windows 空格常被系统层截获，须在到达
IM 前完成转换）；`TLCandidate.comment` 按固定格式前缀解析，不得猜测；
`tl_key` 返回 false = 原样转发（单一信号源）。
