#!/usr/bin/env bash
# 从 SQLite 词库导出纯文本 YAML 源文件，按拼音/单词首字母拆分。
# 生成的 lexicon/zh/*.yml 与 lexicon/en/*.yml 是仓库中的词库源，可直接编辑。
# 用法: bash scripts/export_yaml.sh [词库路径]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DB="${1:-${XDG_DATA_HOME:-$HOME/.local/share}/cnime/lexicon.db}"
ZH_DIR="$ROOT/lexicon/zh"
EN_DIR="$ROOT/lexicon/en"

[[ -f "$DB" ]] || { echo "词库不存在: $DB" >&2; exit 1; }
mkdir -p "$ZH_DIR" "$EN_DIR"
rm -f "$ZH_DIR"/*.yml "$EN_DIR"/*.yml

for c in {a..z}; do
    {
        echo "# cnime 中文词库 - 拼音首字母 $c"
        echo "# 格式：音节(空格分隔):"
        echo "#         词: 系统词频"
        echo "# 本文件由 scripts/export_yaml.sh 生成，可直接编辑。"
        echo "# 编辑后运行 bash scripts/build_lexicon.sh 重建数据库。"
        echo
    } > "$ZH_DIR/$c.yml"
    {
        echo "# cnime 英文词库 - 首字母 $c"
        echo "# 格式：单词: 系统词频"
        echo "# 本文件由 scripts/export_yaml.sh 生成，可直接编辑。"
        echo "# 编辑后运行 bash scripts/build_lexicon.sh 重建数据库。"
        echo
    } > "$EN_DIR/$c.yml"
done

echo "==> 导出中文词组..."
sqlite3 -noheader -separator $'\t' "$DB" \
  "select syllables, text, base_freq from word where lang=0 and source in (0,2) order by substr(syllables,1,1), syllables, base_freq desc" \
| awk -F '\t' -v dir="$ZH_DIR" '
    NF < 3 || $1 == "" { next }
    {
        first = substr($1, 1, 1)
        if (first < "a" || first > "z") first = "other"
        file = dir "/" first ".yml"
        if ($1 != prevSyll) {
            if (prevSyll != "") print "" >> file
            print $1 ":" >> file
            prevSyll = $1
        }
        print "  " $2 ": " $3 >> file
    }'

echo "==> 导出英文单词..."
sqlite3 -noheader -separator $'\t' "$DB" \
  "select text, base_freq from word where lang=1 and source in (0,2) order by substr(text,1,1), base_freq desc" \
| awk -F '\t' -v dir="$EN_DIR" '
    NF < 2 || $1 == "" { next }
    {
        first = substr($1, 1, 1)
        if (first < "a" || first > "z") first = "other"
        print $1 ": " $2 >> (dir "/" first ".yml")
    }'

echo "==> 完成。文件统计:"
wc -l "$ZH_DIR"/*.yml "$EN_DIR"/*.yml | tail -1
du -sh "$ROOT/lexicon"
