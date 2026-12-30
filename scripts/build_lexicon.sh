#!/usr/bin/env bash
# 从仓库中的纯文本 YAML 词库生成 SQLite 数据库（约 31 万条，通常 2 秒）。
# 重新生成时会保留已有的用户学习数据（词频、联想）。
# 用法: bash scripts/build_lexicon.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LEXICON_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/cnime"
DEST="$LEXICON_DIR/lexicon.db"
TMP="$ROOT/build/lexicon-new.db"
BACKUP="$LEXICON_DIR/lexicon.db.bak"

echo "==> 编译词库编译器..."
make -C "$ROOT" compile_lexicon

echo "==> 从 YAML 源生成词库..."
echo "    数据源: lexicon/zh/*.yml + lexicon/en/*.yml（纯文本）"
time "$ROOT/build/compile_lexicon" "$TMP" "$ROOT"

mkdir -p "$LEXICON_DIR"

# 引擎以 WAL 模式持有旧库，直接覆盖主库会与残留 WAL 错配导致数据库损坏。
# 先停引擎，再用 SQLite 在线备份 API 带 WAL 一起备份。
ENGINE_RUNNING=0
if pgrep -x cnime-engine >/dev/null; then
    ENGINE_RUNNING=1
    pkill -x cnime-engine
    sleep 0.3
fi

if [[ -f "$DEST" ]]; then
    echo "==> 保留已有学习数据..."
    sqlite3 "$DEST" ".backup '$BACKUP'"
    # 把旧库里的用户词频/来源/联想合并回新库
    sqlite3 "$TMP" <<SQL
ATTACH DATABASE '$BACKUP' AS olddb;
-- 补插新库中缺失的用户词/学习词（它们的 source 非 0，未进入文本词库）
INSERT INTO word (pinyin, syllables, abbr, text, base_freq, user_freq, source, lang)
SELECT ow.pinyin, ow.syllables, ow.abbr, ow.text, ow.base_freq, ow.user_freq, ow.source, ow.lang
FROM olddb.word ow
WHERE ow.source IN (1,2)
  AND NOT EXISTS (SELECT 1 FROM word w WHERE w.pinyin = ow.pinyin AND w.text = ow.text);
-- 合并用户学习词频与来源（用表别名避免 schema 前缀解析问题）
UPDATE word SET
    user_freq = COALESCE((SELECT ow.user_freq FROM olddb.word ow
                          WHERE ow.pinyin = word.pinyin AND ow.text = word.text), 0),
    source = COALESCE((SELECT ow.source FROM olddb.word ow
                       WHERE ow.pinyin = word.pinyin AND ow.text = word.text
                         AND ow.source IN (1,2)), source);
-- 恢复联想表
INSERT OR REPLACE INTO association SELECT * FROM olddb.association;
DETACH DATABASE olddb;
SQL
fi

echo "==> 安装词库到 $DEST"
cp "$TMP" "$DEST"
rm -f "$DEST-wal" "$DEST-shm"
if [[ "$ENGINE_RUNNING" -eq 1 ]] && command -v ibus >/dev/null; then
    ibus engine cnime-pinyin
fi

echo "==> 完成。统计:"
sqlite3 "$DEST" "select '中文词条: ' || count(*) from word where lang=0;"
sqlite3 "$DEST" "select '英文词条: ' || count(*) from word where lang=1;"
sqlite3 "$DEST" "select '联想记录: ' || count(*) from association;"
echo "数据库大小: $(du -h "$DEST" | cut -f1)"
