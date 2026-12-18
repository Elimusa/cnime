#!/usr/bin/env bash
# 编译 cnime、安装 GSettings schema 并注册到 IBus。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
USER_COMPONENT_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/ibus/component"
SYSTEM_COMPONENT_DIR="/usr/share/ibus/component"
SCHEMA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/glib-2.0/schemas"
APPLICATIONS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
LEXICON_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/cnime"
LEXICON="$LEXICON_DIR/lexicon.db"

make -C "$ROOT"

mkdir -p "$USER_COMPONENT_DIR" "$SCHEMA_DIR" "$APPLICATIONS_DIR" "$LEXICON_DIR"
cp "$ROOT"/schemas/*.gschema.xml "$SCHEMA_DIR/"
glib-compile-schemas "$SCHEMA_DIR"

# 从 IBus 全局 trigger 移除 Control+space，让引擎接管中英切换。
# 否则 IBus 会抢先拦截该组合键，引擎收不到，cnime 的中英切换失效。
TOGGLE_KEY="$(gsettings get org.freedesktop.IBus.cnime key-toggle-english 2>/dev/null || echo "'Control+space'")"
if [[ "$TOGGLE_KEY" == *"Control+space"* ]]; then
    TRIGGER="$(gsettings get org.freedesktop.ibus.general.hotkey trigger 2>/dev/null || true)"
    if [[ "$TRIGGER" == *"Control+space"* ]]; then
        NEW_TRIGGER="$(echo "$TRIGGER" | sed "s/'Control+space', *//; s/, *'Control+space'//")"
        gsettings set org.freedesktop.ibus.general.hotkey trigger "$NEW_TRIGGER"
        echo "已从 IBus 全局热键移除 Control+space（交由 cnime 处理中英切换）"
    fi
fi

if [[ ! -f "$LEXICON" ]]; then
    echo "首次安装：从纯文本词库编译数据库（约需 2 秒）..."
    make -C "$ROOT" lexicon
    cp "$ROOT/build/lexicon.db" "$LEXICON"
fi

EXEC="$ROOT/build/cnime-engine"
SETUP="$ROOT/build/cnime-setup"
sed -e "s|@EXEC@|$EXEC|" -e "s|@SETUP@|$SETUP|" \
    "$ROOT/cnime.xml" > "$USER_COMPONENT_DIR/cnime.xml"
sed "s|@SETUP@|$SETUP|" "$ROOT/cnime-setup.desktop.in" \
    > "$APPLICATIONS_DIR/cnime-setup.desktop"
update-desktop-database "$APPLICATIONS_DIR" 2>/dev/null || true

echo "已编译 $EXEC 和 $SETUP"
echo "词库: $LEXICON"
echo "已安装 GSettings schema 到 $SCHEMA_DIR"
echo "已注册到 $USER_COMPONENT_DIR/cnime.xml"
echo "已添加应用入口 $APPLICATIONS_DIR/cnime-setup.desktop"

if sudo -n true 2>/dev/null; then
    sudo -n install -m 644 "$USER_COMPONENT_DIR/cnime.xml" "$SYSTEM_COMPONENT_DIR/cnime.xml"
    echo "已注册到 $SYSTEM_COMPONENT_DIR/cnime.xml"
else
    echo "IBus 未扫描用户组件目录，请手动执行："
    echo "  sudo cp '$USER_COMPONENT_DIR/cnime.xml' '$SYSTEM_COMPONENT_DIR/cnime.xml'"
fi

if pgrep -x ibus-daemon >/dev/null 2>&1; then
    ibus restart >/dev/null 2>&1 || true
    echo "IBus 已重启，可在输入法列表中选择「cnime 拼音」。"
else
    echo "IBus 未运行。启动后可在输入法列表中选择「cnime 拼音」，"
    echo "或执行: ibus engine cnime-pinyin"
fi
