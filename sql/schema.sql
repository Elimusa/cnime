-- cnime 词库结构。用户数据库存放于 ~/.local/share/cnime/lexicon.db

PRAGMA journal_mode = WAL;
PRAGMA synchronous = NORMAL;

CREATE TABLE IF NOT EXISTS word (
    id INTEGER PRIMARY KEY,
    pinyin TEXT NOT NULL,        -- 全拼连写，如 zhongguo
    syllables TEXT NOT NULL,     -- 空格分隔音节，如 zhong guo
    abbr TEXT NOT NULL,          -- 简拼，如 zg
    text TEXT NOT NULL,          -- 词/字本身
    base_freq INTEGER NOT NULL DEFAULT 0,   -- 系统基础词频
    user_freq INTEGER NOT NULL DEFAULT 0,   -- 学习累积词频
    source INTEGER NOT NULL DEFAULT 0,      -- 0=系统 1=用户添加 2=学习
    lang INTEGER NOT NULL DEFAULT 0,        -- 0=中文 1=英文
    UNIQUE(pinyin, text)
);

CREATE INDEX IF NOT EXISTS idx_word_pinyin ON word(pinyin);
CREATE INDEX IF NOT EXISTS idx_word_abbr ON word(abbr);
CREATE INDEX IF NOT EXISTS idx_word_text ON word(text);

-- 联想：输入 prev 后，next 的共现权重
CREATE TABLE IF NOT EXISTS association (
    prev TEXT NOT NULL,
    next TEXT NOT NULL,
    weight INTEGER NOT NULL DEFAULT 1,
    PRIMARY KEY (prev, next)
);

CREATE INDEX IF NOT EXISTS idx_assoc_prev ON association(prev);

-- 用户自定义词组（等价于 source=1 的 word，单独表便于管理）
-- 直接使用 word 表，source=1

CREATE TABLE IF NOT EXISTS meta (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);
