#!/usr/bin/env bash
# install-user.sh —— TypeLite ibus 引擎一键部署（用户级，无 sudo）
#
# 做四件事：
#   1. 构建引擎（build 目录 .temp/build-ibus，自动选 cmake）
#   2. 部署二进制 ~/.local/libexec/typelite-ibus-engine
#   3. 部署注册 ~/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component
#   4. 同步码表 ~/.local/share/typelite/dict/
#
# 激活（手动，一次性）：
#   ibus restart
#   GNOME 设置 → 键盘 → 输入源 → + → 中文(中国) → TypeLite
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
CONF_SRC="$BUILD/platform/linux/typelite.component"

install -Dm755 "$BIN_SRC"  "$HOME/.local/libexec/typelite-ibus-engine"
install -Dm644 "$CONF_SRC" \
    "$HOME/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component"
install -d "$HOME/.local/share/typelite/dict"
for f in wubi86.chars.tsv wubi86.words.tsv pinyin.dict.tsv syllables.txt; do
    install -m644 "dict/$f" "$HOME/.local/share/typelite/dict/$f"
done

echo "── 部署完成 ✅ ──"
echo "  二进制 ：~/.local/libexec/typelite-ibus-engine"
echo "  注册   ：~/.local/share/ibus/component/org.freedesktop.IBus.TypeLite.component"
echo "  码表   ：~/.local/share/typelite/dict/（$(du -sh dict | cut -f1)）"
echo
echo "接下来手动两步："
echo "  1) ibus restart"
echo "  2) GNOME 设置 → 键盘 → 输入源 → 添加「TypeLite」"
echo "  试试：wqvb ␠（你好）· nihao ␠（你好，拼音路径）· zni（反查：你 = wqiy）"
