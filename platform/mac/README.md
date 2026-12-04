# 平台接入层 · macOS（阶段 4）

## 技术路线
- **框架**：InputMethodKit（IMKInputController 子类）
- **候选窗**：**优先用 IMK 自带候选面板**（IMKCandidates），NSWindow 自绘列为
  可选增强（与 Linux 侧 R-115 同思路：先用框架现成候选状态机，自绘仅在
  混输专属渲染需求无法满足时评估）
- **打包**：`.app`（输入法扩展 target）+ 分发 zip
- **参考实现**：开源鼠须管（Squirrel）

## 接入约定
与 win/linux 相同：仅经 `im.h`（v2）C ABI 调用引擎（ObjC++/Swift 桥接 C ABI），
按键翻译与上屏提交规则三平台一致；空格译为 `TLK_SPACE`；comment 按
固定格式前缀解析，不得猜测。

## 备注
分发无需 Developer ID 签名（自用/开源 zip 分发，用户手动信任）；
若走 DMG 安装则与 DocLite 的 macOS 策略一致。
