#include <gtk/gtk.h>

#include "core/key_bindings.h"
#include "pinyin/lexicon.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace {

constexpr const char* kSchema = "org.freedesktop.IBus.cnime";

struct Dialog {
    GSettings* settings = nullptr;
    GtkWidget* window = nullptr;

    GtkWidget* candidateCount = nullptr;
    GtkWidget* abbreviation = nullptr;
    GtkWidget* typoTolerance = nullptr;
    GtkWidget* horizontalLayout = nullptr;
    GtkWidget* customPhrases = nullptr;

    // 按键
    GtkListStore* keyStore = nullptr;  // action, keys

    // 词库管理
    GtkWidget* searchEntry = nullptr;
    GtkWidget* resultList = nullptr;
    GtkListStore* resultStore = nullptr;  // pinyin, word, freq, source
    GtkWidget* statsLabel = nullptr;
    GtkWidget* addPinyin = nullptr;
    GtkWidget* addWord = nullptr;
};

enum { COL_PINYIN = 0, COL_WORD, COL_FREQ, COL_SOURCE, N_COLS };
enum { COL_ACTION = 0, COL_KEYS, N_KEY_COLS };

GtkWidget* labeledRow(const char* label, GtkWidget* widget) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* title = gtk_label_new(label);
    gtk_widget_set_size_request(title, 170, -1);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(row), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), widget, TRUE, TRUE, 0);
    return row;
}

void onCountChanged(GtkSpinButton* button, Dialog* d) {
    g_settings_set_int(d->settings, "candidate-count", gtk_spin_button_get_value_as_int(button));
}
void onAbbreviationToggled(GtkToggleButton* b, Dialog* d) {
    g_settings_set_boolean(d->settings, "enable-abbreviation", gtk_toggle_button_get_active(b));
}
void onTypoToggled(GtkToggleButton* b, Dialog* d) {
    g_settings_set_boolean(d->settings, "enable-typo-tolerance", gtk_toggle_button_get_active(b));
}
void onHorizontalToggled(GtkToggleButton* b, Dialog* d) {
    g_settings_set_boolean(d->settings, "horizontal-layout", gtk_toggle_button_get_active(b));
}
void onCustomPhrasesChanged(GtkTextBuffer* buffer, Dialog* d) {
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gchar* text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    g_settings_set_string(d->settings, "custom-phrases", text ? text : "");
    g_free(text);
}

void onKeyEdited(GtkCellRendererText*, gchar* path, gchar* text, Dialog* d) {
    const int index = std::atoi(path);
    if (index < 0 || index >= static_cast<int>(cnime::kKeyActionCount)) return;
    const auto& info = cnime::kKeyActions[index];
    gchar* value = g_strstrip(g_strdup(text ? text : ""));
    GtkTreeIter iter;
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(d->keyStore), &iter, path)) {
        if (!*value) {
            g_settings_reset(d->settings, info.settingsKey);
            gtk_list_store_set(d->keyStore, &iter, COL_KEYS, info.defaultKeys, -1);
        } else {
            g_settings_set_string(d->settings, info.settingsKey, value);
            gtk_list_store_set(d->keyStore, &iter, COL_KEYS, value, -1);
        }
    }
    g_free(value);
}

void onResetKeys(GtkButton*, Dialog* d) {
    GtkTreeIter iter;
    if (!gtk_tree_model_get_iter_first(GTK_TREE_MODEL(d->keyStore), &iter)) return;
    for (const auto& info : cnime::kKeyActions) {
        g_settings_reset(d->settings, info.settingsKey);
        gtk_list_store_set(d->keyStore, &iter, COL_KEYS, info.defaultKeys, -1);
        if (!gtk_tree_model_iter_next(GTK_TREE_MODEL(d->keyStore), &iter)) break;
    }
}

void refreshStats(Dialog* d) {
    auto s = cnime::Lexicon::instance().stats();
    std::string text = "总计 " + std::to_string(s.total) + " 条 · 中文 "
        + std::to_string(s.chinese) + " · 英文 " + std::to_string(s.english)
        + " · 用户 " + std::to_string(s.user) + " · 学习 " + std::to_string(s.learned)
        + " · 联想 " + std::to_string(s.associations);
    gtk_label_set_text(GTK_LABEL(d->statsLabel), text.c_str());
}

void doSearch(Dialog* d) {
    const gchar* query = gtk_entry_get_text(GTK_ENTRY(d->searchEntry));
    gtk_list_store_clear(d->resultStore);
    if (!query || !*query) return;
    auto entries = cnime::Lexicon::instance().search(query);
    for (const auto& e : entries) {
        GtkTreeIter iter;
        gtk_list_store_append(d->resultStore, &iter);
        const gchar* src = e.source == 0 ? "系统" : (e.source == 1 ? "用户" : "学习");
        gtk_list_store_set(d->resultStore, &iter,
            COL_PINYIN, "", COL_WORD, e.text.c_str(),
            COL_FREQ, static_cast<gint64>(e.frequency), COL_SOURCE, src, -1);
    }
    refreshStats(d);
}

void onSearchClicked(GtkButton*, Dialog* d) {
    doSearch(d);
}
void onSearchEnter(GtkEntry*, Dialog* d) {
    doSearch(d);
}

GtkWidget* buildSettingsTab(Dialog* d) {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);

    d->candidateCount = gtk_spin_button_new_with_range(3, 60, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->candidateCount),
                              g_settings_get_int(d->settings, "candidate-count"));
    g_signal_connect(d->candidateCount, "value-changed", G_CALLBACK(onCountChanged), d);
    gtk_box_pack_start(GTK_BOX(page), labeledRow("每页候选词数量", d->candidateCount),
                       FALSE, FALSE, 0);

    d->abbreviation = gtk_check_button_new();
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->abbreviation),
        g_settings_get_boolean(d->settings, "enable-abbreviation"));
    g_signal_connect(d->abbreviation, "toggled", G_CALLBACK(onAbbreviationToggled), d);
    gtk_box_pack_start(GTK_BOX(page), labeledRow("启用简拼 (zg → 中国)", d->abbreviation),
                       FALSE, FALSE, 0);

    d->typoTolerance = gtk_check_button_new();
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->typoTolerance),
        g_settings_get_boolean(d->settings, "enable-typo-tolerance"));
    g_signal_connect(d->typoTolerance, "toggled", G_CALLBACK(onTypoToggled), d);
    gtk_box_pack_start(GTK_BOX(page), labeledRow("叠字母容错", d->typoTolerance), FALSE, FALSE, 0);

    d->horizontalLayout = gtk_check_button_new();
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->horizontalLayout),
        g_settings_get_boolean(d->settings, "horizontal-layout"));
    g_signal_connect(d->horizontalLayout, "toggled", G_CALLBACK(onHorizontalToggled), d);
    gtk_box_pack_start(GTK_BOX(page), labeledRow("候选词横排显示", d->horizontalLayout),
                       FALSE, FALSE, 0);

    GtkWidget* note = gtk_label_new("自定义词组（每行：拼音音节;词组）：");
    gtk_label_set_xalign(GTK_LABEL(note), 0.0);
    gtk_box_pack_start(GTK_BOX(page), note, FALSE, FALSE, 0);

    GtkWidget* textView = gtk_text_view_new();
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(textView), TRUE);
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(textView));
    gchar* phrases = g_settings_get_string(d->settings, "custom-phrases");
    gtk_text_buffer_set_text(buffer, phrases ? phrases : "", -1);
    g_free(phrases);
    g_signal_connect(buffer, "changed", G_CALLBACK(onCustomPhrasesChanged), d);
    GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), textView);
    gtk_widget_set_size_request(scroll, -1, 140);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);
    return page;
}

void onAddClicked(GtkButton*, Dialog* d) {
    const gchar* pinyin = gtk_entry_get_text(GTK_ENTRY(d->addPinyin));
    const gchar* word = gtk_entry_get_text(GTK_ENTRY(d->addWord));
    if (!pinyin || !*pinyin || !word || !*word) return;
    cnime::Lexicon::instance().addWord(pinyin, word);
    gtk_entry_set_text(GTK_ENTRY(d->addPinyin), "");
    gtk_entry_set_text(GTK_ENTRY(d->addWord), "");
    doSearch(d);
}

void onDeleteClicked(GtkButton*, Dialog* d) {
    GtkTreeIter iter;
    GtkTreeModel* model = GTK_TREE_MODEL(d->resultStore);
    GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(d->resultList));
    if (!gtk_tree_selection_get_selected(sel, &model, &iter)) return;
    gchar* word = nullptr;
    gtk_tree_model_get(model, &iter, COL_WORD, &word, -1);
    if (word) {
        cnime::Lexicon::instance().removeWord("", word);
        g_free(word);
        doSearch(d);
    }
}

GtkWidget* buildLexiconTab(Dialog* d) {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);

    d->statsLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(d->statsLabel), 0.0);
    refreshStats(d);
    gtk_box_pack_start(GTK_BOX(page), d->statsLabel, FALSE, FALSE, 0);

    GtkWidget* searchBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    d->searchEntry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->searchEntry), "搜索拼音或词...");
    GtkWidget* searchBtn = gtk_button_new_with_label("搜索");
    g_signal_connect(searchBtn, "clicked", G_CALLBACK(onSearchClicked), d);
    g_signal_connect(d->searchEntry, "activate", G_CALLBACK(onSearchEnter), d);
    gtk_box_pack_start(GTK_BOX(searchBox), d->searchEntry, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(searchBox), searchBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), searchBox, FALSE, FALSE, 0);

    d->resultStore = gtk_list_store_new(N_COLS, G_TYPE_STRING, G_TYPE_STRING,
                                        G_TYPE_INT64, G_TYPE_STRING);
    d->resultList = gtk_tree_view_new_with_model(GTK_TREE_MODEL(d->resultStore));
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->resultList),
        gtk_tree_view_column_new_with_attributes("拼音", gtk_cell_renderer_text_new(),
                                                 "text", COL_PINYIN, nullptr));
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->resultList),
        gtk_tree_view_column_new_with_attributes("词", gtk_cell_renderer_text_new(),
                                                 "text", COL_WORD, nullptr));
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->resultList),
        gtk_tree_view_column_new_with_attributes("词频", gtk_cell_renderer_text_new(),
                                                 "text", COL_FREQ, nullptr));
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->resultList),
        gtk_tree_view_column_new_with_attributes("来源", gtk_cell_renderer_text_new(),
                                                 "text", COL_SOURCE, nullptr));
    GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), d->resultList);
    gtk_widget_set_size_request(scroll, -1, 200);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);

    GtkWidget* delBtn = gtk_button_new_with_label("删除选中词");
    g_signal_connect(delBtn, "clicked", G_CALLBACK(onDeleteClicked), d);
    gtk_box_pack_start(GTK_BOX(page), delBtn, FALSE, FALSE, 0);

    GtkWidget* addBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    d->addPinyin = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->addPinyin), "拼音 如 zhong guo");
    d->addWord = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(d->addWord), "词 如 中国");
    GtkWidget* addBtn = gtk_button_new_with_label("添加");
    g_signal_connect(addBtn, "clicked", G_CALLBACK(onAddClicked), d);
    gtk_box_pack_start(GTK_BOX(addBox), d->addPinyin, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(addBox), d->addWord, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(addBox), addBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), addBox, FALSE, FALSE, 0);
    return page;
}

GtkWidget* buildKeysTab(Dialog* d) {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);

    GtkWidget* hint = gtk_label_new(
        "双击「按键」单元格编辑，多个按键用空格分隔，留空则恢复默认。\n"
        "常用按键名：space(空格) Return(回车) Escape Tab BackSpace Up Down "
        "Page_Up Page_Down bracketleft([) bracketright(]) minus(-) equal(=) "
        "KP_Enter KP_Space；字母与数字直接写名字。\n"
        "「中英切换」支持组合键，写成 Control+space / Shift+space / Alt+space 等。"
        "默认 Control+space 已从 IBus 全局热键移除，由本输入法接管；"
        "若改成其它键，可按需在 IBus 设置里恢复全局热键。\n"
        "字母输入与数字 1-9 选词属于核心机制不可修改；"
        "其余 Ctrl / Alt / Super 组合键始终放行给应用。");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0);
    gtk_box_pack_start(GTK_BOX(page), hint, FALSE, FALSE, 0);

    d->keyStore = gtk_list_store_new(N_KEY_COLS, G_TYPE_STRING, G_TYPE_STRING);
    for (const auto& info : cnime::kKeyActions) {
        gchar* value = g_settings_get_string(d->settings, info.settingsKey);
        GtkTreeIter iter;
        gtk_list_store_append(d->keyStore, &iter);
        gtk_list_store_set(d->keyStore, &iter,
            COL_ACTION, info.label,
            COL_KEYS, (value && *value) ? value : info.defaultKeys, -1);
        if (value) g_free(value);
    }

    GtkWidget* view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(d->keyStore));
    GtkCellRenderer* actionRenderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn* actionCol = gtk_tree_view_column_new_with_attributes(
        "功能", actionRenderer, "text", COL_ACTION, nullptr);
    gtk_tree_view_column_set_min_width(actionCol, 110);
    gtk_tree_view_append_column(GTK_TREE_VIEW(view), actionCol);

    GtkCellRenderer* keyRenderer = gtk_cell_renderer_text_new();
    g_object_set(keyRenderer, "editable", TRUE, nullptr);
    g_signal_connect(keyRenderer, "edited", G_CALLBACK(onKeyEdited), d);
    GtkTreeViewColumn* keysCol = gtk_tree_view_column_new_with_attributes(
        "按键 (IBus keysym 名)", keyRenderer, "text", COL_KEYS, nullptr);
    gtk_tree_view_column_set_expand(keysCol, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(view), keysCol);

    GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), view);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);

    GtkWidget* resetBtn = gtk_button_new_with_label("恢复默认按键");
    g_signal_connect(resetBtn, "clicked", G_CALLBACK(onResetKeys), d);
    gtk_box_pack_start(GTK_BOX(page), resetBtn, FALSE, FALSE, 0);
    return page;
}

}  // namespace

int main(int argc, char** argv) {
    gtk_init(&argc, &argv);

    Dialog d;
    d.settings = g_settings_new(kSchema);

    d.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(d.window), "搨字输入法 设置");
    gtk_window_set_default_size(GTK_WINDOW(d.window), 560, 460);
    gtk_window_set_position(GTK_WINDOW(d.window), GTK_WIN_POS_CENTER);
    g_signal_connect(d.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

    GtkWidget* notebook = gtk_notebook_new();
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), buildSettingsTab(&d),
                             gtk_label_new("设置"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), buildKeysTab(&d),
                             gtk_label_new("按键"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), buildLexiconTab(&d),
                             gtk_label_new("词库管理"));
    gtk_container_add(GTK_CONTAINER(d.window), notebook);

    gtk_widget_show_all(d.window);
    gtk_main();

    g_object_unref(d.settings);
    return 0;
}
