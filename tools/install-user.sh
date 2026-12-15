#!/usr/bin/env bash
# install-user.sh —— TypeLite ibus 引擎一键部署（用户级，无 sudo）
#
# 做五件事：
#   1. 构建引擎（build 目录 .temp/build-ibus，自动选 cmake）
#   2. 部署二进制 ~/.local/libexec/typelite-ibus-engine
#   3. 部署注册 ~/.local/share/ibus/component/typelite.xml
#      （ibus registry 只认 .xml 后缀；用户目录默认不扫——上游把
#        用户级目录 #if 0 了还挂着 FIXME，靠第 4 步的环境变量补）
#   4. 写 ~/.config/environment.d/60-typelite.conf（IBUS_COMPONENT_PATH）
#   5. 同步码表 ~/.local/share/typelite/dict/，并清 daemon 旧缓存强制重扫
#
# 激活（手动，一次性；Ubuntu 24.04 GNOME 由 systemd 管 ibus，
#   勿用 ibus restart——会引发 systemd 服务 90s 崩溃循环）：
#   systemctl --user set-environment IBUS_COMPONENT_PATH="$HOME/.local/share/ibus/component:/usr/share/ibus/component"
#   systemctl --user restart org.freedesktop.IBus.session.GNOME.service
#   GNOME 设置 → 键盘 → 输入源 → + → TypeLite
#   （或直接注销重登一次，environment.d 已持久化）
#
# 依赖：libibus-1.0-dev（sudo apt install libibus-1.0-dev）
set -euo pipefail
cd "$(dirname "$0")/.."

# cmake 定位：优先 PATH，回退本机 pip 内嵌二进制（D-006）
CMAKE="$(command -v cmake || true)"
if [ -z "$CMAKE" ] || ! "$CMAKE" --version >/dev/null 2>&1; then
    CMAKE="$HOME/.local/lib/python3.12/site-packages/cmake/data/bin/cmake"
fi
"$CMAKE" --version >/dev/null 2>&1 || { echo "✗ 找不到可用的 cmake"; exit 1; }

BUILD=".temp/build-ibus"
echo "── 1/4 构建（$BUILD）──"
"$CMAKE" -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DTL_BUILD_IBUS=ON >/dev/null
"$CMAKE" --build "$BUILD" -j"$(nproc)"

BIN_SRC="$BUILD/platform/linux/typelite-ibus-engine"
CONF_SRC="$BUILD/platform/linux/typelite.xml"

install -Dm755 "$BIN_SRC"  "$HOME/.local/libexec/typelite-ibus-engine"
install -Dm644 "$CONF_SRC" "$HOME/.local/share/ibus/component/typelite.xml"
# 清掉早期版本的错误命名部署（.component 后缀 ibus 不识别）
rm -f "$HOME/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component"

# environment.d：systemd user 会话环境注入（daemon 由 systemd 拉起）。
# 写实际绝对路径；注销重登后自动生效，即时生效靠 set-environment。
# 注意：IBUS_COMPONENT_PATH 语义是替换而非追加——必须把系统目录一起列上，
# 否则 dconf 等 config 组件不加载，daemon 报 “Can not execute default config
# program” 直接退出（bus/main.c 实证）。
ENVD="$HOME/.config/environment.d/60-typelite.conf"
install -d "$HOME/.config/environment.d"
cat > "$ENVD" <<EOF
IBUS_COMPONENT_PATH=$HOME/.local/share/ibus/component:/usr/share/ibus/component
EOF

install -d "$HOME/.local/share/typelite/dict"
for f in wubi86.chars.tsv wubi86.words.tsv cantonese.words.tsv pinyin.dict.tsv syllables.txt; do
    install -m644 "dict/$f" "$HOME/.local/share/typelite/dict/$f"
done

# 删 daemon 组件缓存，强制下次启动重扫（确保新 component 被收录）
rm -f "$HOME/.cache/ibus/bus/registry"

echo "── 部署完成 ✅ ──"
echo "  二进制 ：~/.local/libexec/typelite-ibus-engine"
echo "  注册   ：~/.local/share/ibus/component/typelite.xml"
echo "  环境注入：~/.config/environment.d/60-typelite.conf（IBUS_COMPONENT_PATH）"
echo "  码表   ：~/.local/share/typelite/dict/（$(du -sh dict | cut -f1)）"
echo
echo "接下来激活（Ubuntu 24.04 GNOME 勿用 ibus restart，会引发 systemd 崩溃循环）："
echo "  1) rm -f ~/.cache/ibus/bus/registry   # 清 daemon 组件缓存，强制重扫"
echo "  2) systemctl --user set-environment IBUS_COMPONENT_PATH=\"$HOME/.local/share/ibus/component:/usr/share/ibus/component\""
echo "  3) systemctl --user restart org.freedesktop.IBus.session.GNOME.service"
echo "     （或注销重登一次，environment.d 已持久化；但注销前也要先做第 1 步）"
echo "  4) GNOME 设置 → 键盘 → 输入源 → 添加「TypeLite」"
echo "  试试：wqvb ␠（你好）· nihao ␠（你好，拼音路径）· zni（反查：你 = wqiy）"
