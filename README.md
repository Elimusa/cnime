# 搨字输入法（cnime）

一个用 **C++** 编写的轻量 Linux 中文拼音输入法，基于 IBus 框架，支持 Wayland 与 X11。「搨」取拓印之意——把想到的字拓到屏幕上。

词库以纯文本 YAML 存放在 `lexicon/`（按拼音首字母拆分），安装时编译成 SQLite。支持全拼、简拼、数字选词和英文输入。拼音显示在输入法候选面板顶部（而非应用输入框内），输入和选字集中在同一面板。

## 环境依赖

- Linux 桌面，IBus 已安装并运行
- `g++`（C++17）、`pkg-config`
- IBus 开发库：Debian/Ubuntu 执行 `sudo apt install libibus-1.0-dev`

## 编译与安装

```bash
bash install.sh
```

该脚本会编译 `build/cnime-engine`，把组件注册到用户组件目录；部分 IBus 构建只扫描系统目录，脚本在可免密 `sudo` 时也会安装到 `/usr/share/ibus/component/cnime.xml`，然后重启 IBus。之后在输入法列表中选择「cnime 拼音」，或执行：

```bash
ibus engine cnime-pinyin
```

单独编译：`make`；清理：`make clean`。

## 设置

打开方式（任选其一）：
- **GNOME 顶栏输入法菜单**：切到「cnime 拼音」后，菜单里点 `Preferences`（引擎注册的 IBus 属性项，和系统输入法同一机制）
- 应用总览里搜索「cnime 拼音设置」
- 运行 `ibus-setup` 打开 IBus 首选项，选中「cnime 拼音」后点设置按钮
- 直接运行 `./build/cnime-setup`

可配置项：

| 配置项 | 说明 |
| --- | --- |
| 每页候选词数量 | 3–60，同时决定候选上限 |
| 启用简拼 | 关闭后 `zg` 不再匹配「中国」 |
| 叠字母容错 | 关闭后 `madaochengong` 不再匹配「马到成功」 |
| 候选词横排显示 | 开启后候选窗口横向排列，关闭为纵向 |
| 自定义词组 | 每行一条，格式 `拼音音节(空格分隔);词组`，分号后可用空格分隔多个同音词 |
| 按键绑定 | 在「按键」标签页修改各功能键，见下文 |

配置通过 GSettings（dconf）持久化，引擎运行时会监听变化并即时生效。手动查看/修改：`gsettings list-recursively org.freedesktop.IBus.cnime`。

## 按键

下列功能键均为**默认值**，可在设置面板「按键」标签页双击修改（多个按键用空格分隔，使用 IBus keysym 名）：

| 功能 | 默认按键 | GSettings 键 |
| --- | --- | --- |
| 提交候选 | `空格` `小键盘空格` | `key-commit` |
| 原文上屏 | `回车` `小键盘回车` | `key-raw-commit` |
| 下移候选 | `↓` | `key-next-candidate` |
| 上移候选 | `↑` | `key-prev-candidate` |
| 下一页 | `PageDown` `]` `=` | `key-next-page` |
| 上一页 | `PageUp` `[` `-` | `key-prev-page` |
| 清空输入 | `Esc` | `key-clear` |
| 造词 | `Tab` | `key-compose` |
| 删除拼音 | `BackSpace` | `key-backspace` |
| 中英切换 | `Ctrl+空格` | `key-toggle-english` |

按键名示例：`space`、`Return`、`Escape`、`Tab`、`BackSpace`、`Up`、`Down`、`Page_Up`、`Page_Down`、`bracketleft`、`bracketright`、`minus`、`equal`、`F9`。设置面板「按键」页列出了常用对照；单元格留空恢复该项默认，「恢复默认按键」按钮一键还原全部。修改后下一次按键即生效，无需重启。

字母键输入拼音（自动转小写）、`1`–`9` 选当前页候选属于输入法核心机制，不可修改；其余 `Ctrl` / `Alt` / `Super` 组合键及按键释放事件始终放行给应用，保证系统快捷键正常。

### 中英文模式

按 `Ctrl+空格`（可在「按键」页改）在中文拼音输入与英文直接输入之间切换：
- **中文模式**：字母进入拼音输入，语言栏显示「搨中」
- **英文模式**：字母直接上屏给应用，不进入候选，语言栏显示「搨英」

语言栏状态仿 libpinyin 的 `InputMode` 属性机制实现（icon + symbol），图标在 `icons/`。GNOME Shell 顶栏只接受 1–2 个字形，所以状态字用「搨中/搨英」而非带括号的写法。

也可点击语言栏的「中文/英文」状态项切换。为避免和 IBus 全局热键冲突，`install.sh` 会自动把 `Control+space` 从 IBus 的 `trigger` 列表移除，交由本输入法接管；若你把切换键改成其它组合，可按需在 IBus 设置里恢复该全局热键。

### 主动断词

输入拼音时按 `'` 可强制分隔音节，避免歧义切分，如 `xi'an` → 西安、`ti'an` → 提案、`gong'an` → 公安、`pi'ao` → 皮袄、`gong'an'ju` → 公安局。面板顶部会显示带 `'` 的拼音，退格优先删除分隔符；不带分隔符时仍按常规拼音切分与整词匹配。

### 中文标点

中文模式下按标点键会**弹出候选窗**（像日语输入法那样），数字键、空格或回车选取当前高亮项，方向键可移动高亮，和拼音选字操作一致：

- `,` → `，`、`、` 等；`.` → `。`、`．` 等；`;` `:` `?` `!` 同理
- `<` `>` → `《 〈 「 『` / `》 〉 」 』`
- `"` `'` → 各种中英文引号
- 括号、书名号、破折号、全角符号等共 30 组

每组最后一项是对应半角符号，需要英文标点时也能选。英文模式下标点直接放行，保持原样。`[` `]` `-` `=` 等在有拼音缓冲时优先用于翻页（因为它们是默认翻页键），无缓冲时才弹标点候选；`'` 在有拼音缓冲时用作主动断词，无缓冲时弹引号候选。

### 造词模式

词库里没有的组合可以自己造词：输入拼音后按 `Tab`，引擎把拼音切成音节并逐个显示候选，用数字键依次选字，选完后整串作为新词存入词库，下次输入同样拼音就会优先出这个词。按 `Esc` 取消。

例如输入 `ceshiceshi` 按 `Tab`，依次选「测、试、测、试」，以后输入 `ceshiceshi` 首选就是「测试测试」。

## 词库与自定义

仓库里的词库是**纯文本**，按首字母拆分，便于 Git diff 和手工编辑：

- `lexicon/zh/a.yml` … `z.yml`：中文词组与单字。格式为一个音节行 `音节(空格分隔):`，下面逐行写 `词: 系统词频`。词组采用 open-phrase（PyZY）的词级正确注音，单字读音（含多音与生僻字）来自 ibus-table 拼音码表，约 54.5 万条。
- `lexicon/en/a.yml` … `z.yml`：英文单词。每行 `单词: 系统词频`。

`pinyin`（音节去空格）和 `abbr`（各音节首字母）在编译时自动推导，不需要在 YML 里维护。

- 安装时 `install.sh` 把文本编译成 SQLite 运行时库 `~/.local/share/cnime/lexicon.db`，源码中不含任何二进制词库。
- 开发期更新：编辑 YML 后运行 `bash scripts/build_lexicon.sh`，约 2 秒完成，并自动合并本地学习数据（词频、联想不会丢）。
- 从现有数据库反向导出：`bash scripts/export_yaml.sh`（会覆盖 `lexicon/` 下的文件）。
- 个人词条、词频调整、联想也可以在设置窗口「词库管理」标签页操作；这些属于运行时学习数据，只留在本地，不进 Git。
- 连续输入英文（如 `thanksverymuch`）会自动按英文词典切成词组 `thanks very much`。
- 运行时可用 `CNIME_LEXICON` 环境变量指定词库路径。
- 词库在引擎启动时一次性载入内存并建立拼音/简拼/前缀/音近容错索引（约 2.5 秒、77MB 数据库），打字时全部走内存查询，不访问 SQLite。预热在引擎进程启动阶段同步完成，此时用户刚切换输入法还没开始打字，避免首次按键卡顿。
- 拼音容错针对平翘舌（zh/z、ch/c、sh/s）、前后鼻音（ing/in、eng/en、ang/an）、声母 n/l 与 f/h 混淆，作为独立低优先层插在前几条精确候选之后，不越过精确匹配；如需关闭可移除 `CandidateEngine::query` 中的容错层。
- 选字学习（词频、联想）只更新内存并异步批量落盘（后台线程约每 300ms 合并成一个事务写入），避免每次选字等待磁盘同步造成卡顿；引擎退出时会完整写回。设置面板的加词/删词/改词频仍同步写库。
- 设置面板改词库后，引擎会自动检测文件变化并重载。

## 代码结构

```
src/
├── main.cpp                    程序入口
├── app/                        应用生命周期：命令行参数、IBus bus/factory/主循环
├── ime/                        输入法交互层
│   ├── engine                  IBusEngine 适配：预编辑文本、候选表、D-Bus 对象
│   ├── input_state             纯输入状态机：拼音缓冲、候选、翻页、选词
│   ├── key_codes               按键/修饰键分类
│   └── properties              语言栏属性（Preferences 菜单项）
├── core/                       GSettings 配置读取、按键绑定、变化监听
├── setup/                      GTK 设置窗口
└── pinyin/                     拼音引擎
    ├── pinyin                  公共门面
    ├── candidate_engine        候选生成与排序
    ├── syllable_splitter       音节切分
    ├── lexicon                 词库：全表常驻内存 + 索引，SQLite 作持久化后端
    └── text_utils              UTF-8/字符串工具
lexicon/                        纯文本词库源：zh/ 与 en/ 各 26 个 YML
sql/schema.sql                  SQLite 表结构
scripts/
├── build_lexicon.sh            从 YML 重建数据库（合并学习数据）
└── export_yaml.sh              从数据库反向导出 YML
tools/
├── compile_lexicon.cpp         YML → SQLite 编译器
└── import_dict.cpp             可选：从系统 ibus-table 包导入
```

`ime/input_state` 不依赖 IBus，只处理输入逻辑；`ime/engine` 负责把它与 IBus 的 UI 和事件对接。拼音引擎内部各组件也各自独立，可单独替换词库来源或排序算法。词库的唯一源是 `lexicon/` 下的文本，`build/` 与 `*.db` 均不入库。

命令行查看候选，便于调试词库：

```bash
./build/cnime-engine --candidates zhongguo
./build/cnime-engine --candidates zg
```

## 已知限制

- 没有云输入和智能纠错。
- 词组表是精选常用词，覆盖不全时可用单字组合。
- 多音字按最常见的读音排序，特殊读音可能需要翻页查找。
- 移动项目目录后需重新执行 `install.sh` 更新组件路径。
