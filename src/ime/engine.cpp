#include "engine.h"

#include "core/key_bindings.h"
#include "input_state.h"
#include "key_codes.h"
#include "punctuation.h"
#include "properties.h"
#include "pinyin/pinyin.h"

#include <cstring>
#include <string>

#ifndef CNIME_SETUP_BIN
#define CNIME_SETUP_BIN "cnime-setup"
#endif

namespace {

struct EngineState {
    cnime::InputState input;
    cnime::Punctuation punctuation;
    IBusLookupTable* table = nullptr;
    int pageSize = 9;
    IBusPropList* props = nullptr;          // 属性列表，长期持有
    IBusProperty* modeProperty = nullptr;   // InputMode 项，由 props 持有
};

void refreshMode(IBusEngine* engine, EngineState* state) {
    // 完全仿 libpinyin：对长期持有的 InputMode 对象做更新并通知 IBus
    cnime::properties::setMode(state->modeProperty, state->input.englishMode());
    if (state->modeProperty) {
        ibus_engine_update_property(engine, state->modeProperty);
    }
}

// 拼音显示在输入法面板顶部（auxiliary text），不再显示在应用输入框内，
// 让"输入中"和"候选"都集中在输入法面板，符合传统输入法的观感。
void setAuxText(IBusEngine* engine, const std::string& text) {
    IBusText* aux = ibus_text_new_from_string(text.c_str());
    ibus_engine_update_auxiliary_text(engine, aux, !text.empty());
}

void clearPreedit(IBusEngine* engine) {
    ibus_engine_update_preedit_text(engine, ibus_text_new_from_string(""), 0, FALSE);
}

void rebuildTable(EngineState* state) {
    state->pageSize = cnime::Pinyin::pageSize();
    ibus_lookup_table_set_page_size(state->table, static_cast<guint>(state->pageSize));
    ibus_lookup_table_set_orientation(
        state->table,
        cnime::Pinyin::horizontalLayout() ? IBUS_ORIENTATION_HORIZONTAL
                                          : IBUS_ORIENTATION_VERTICAL);
    ibus_lookup_table_clear(state->table);
    ibus_lookup_table_set_cursor_pos(state->table, 0);
    for (const auto& word : state->input.candidates()) {
        IBusText* item = ibus_text_new_from_string(word.c_str());
        ibus_lookup_table_append_candidate(state->table, item);
    }
}

void syncUi(IBusEngine* engine, EngineState* state) {
    clearPreedit(engine);  // 输入框内不显示拼音
    setAuxText(engine, state->input.displayBuffer());
    rebuildTable(state);
    ibus_engine_update_lookup_table(
        engine, state->table, !state->input.candidates().empty());
}

}  // namespace

struct _CnimeEngine {
    IBusEngine parent_instance;
    EngineState* state;
};

struct _CnimeEngineClass {
    IBusEngineClass parent_class;
};

G_DEFINE_TYPE(CnimeEngine, cnime_engine, IBUS_TYPE_ENGINE)

static gboolean cnime_engine_process_key_event(
    IBusEngine* engine, guint keyval, guint keycode, guint state) {
    CnimeEngine* self = CNIME_ENGINE(engine);
    EngineState* session = self->state;
    (void)keycode;

    // 释放事件直接放行
    if (cnime::keys::isRelease(state)) {
        return FALSE;
    }

    const cnime::KeyBindings bindings;

    // 中英切换键需在修饰键过滤之前检测（它本身带 Control/Alt 等修饰键）
    if (bindings.matchesCombo(cnime::KeyAction::ToggleEnglish, keyval, state)) {
        session->input.setEnglishMode(!session->input.englishMode());
        refreshMode(engine, session);
        syncUi(engine, session);
        return TRUE;
    }

    // 其余快捷键修饰键放行给应用
    if (cnime::keys::isIgnoredModifier(state)) {
        return FALSE;
    }

    if (!session->input.empty() && !session->input.punctuationMode()) {
        if (bindings.matches(cnime::KeyAction::Compose, keyval)) {
            if (session->input.startComposition()) {
                syncUi(engine, session);
                return TRUE;
            }
            return FALSE;
        }
        if (bindings.matches(cnime::KeyAction::Commit, keyval)) {
            if (session->input.composing()) {
                // 造词模式下提交键不选字（用数字键逐字选）
                return TRUE;
            }
            const unsigned index = session->input.pageStart(session->pageSize)
                                   + ibus_lookup_table_get_cursor_in_page(session->table);
            const auto result = session->input.commitAt(index);
            if (!result.commitText.empty()) {
                IBusText* commit = ibus_text_new_from_string(result.commitText.c_str());
                ibus_engine_commit_text(engine, commit);
            }
            syncUi(engine, session);
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::NextPage, keyval)) {
            if (ibus_lookup_table_page_down(session->table)) {
                session->input.pageNext(session->pageSize);
                ibus_engine_update_lookup_table(engine, session->table, TRUE);
            }
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::PrevPage, keyval)) {
            if (ibus_lookup_table_page_up(session->table)) {
                session->input.pagePrev();
                ibus_engine_update_lookup_table(engine, session->table, TRUE);
            }
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::NextCandidate, keyval)) {
            ibus_lookup_table_cursor_down(session->table);
            ibus_engine_update_lookup_table(engine, session->table, TRUE);
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::PrevCandidate, keyval)) {
            ibus_lookup_table_cursor_up(session->table);
            ibus_engine_update_lookup_table(engine, session->table, TRUE);
            return TRUE;
        }
        if (cnime::Punctuation::isSeparator(keyval)) {
            return TRUE;  // 拼音分隔符
        }
    }

    // 标点候选模式：翻页/候选导航与拼音候选一致
    if (session->input.punctuationMode()) {
        if (bindings.matches(cnime::KeyAction::NextPage, keyval)) {
            if (ibus_lookup_table_page_down(session->table)) {
                session->input.pageNext(session->pageSize);
                ibus_engine_update_lookup_table(engine, session->table, TRUE);
            }
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::PrevPage, keyval)) {
            if (ibus_lookup_table_page_up(session->table)) {
                session->input.pagePrev();
                ibus_engine_update_lookup_table(engine, session->table, TRUE);
            }
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::NextCandidate, keyval)) {
            ibus_lookup_table_cursor_down(session->table);
            ibus_engine_update_lookup_table(engine, session->table, TRUE);
            return TRUE;
        }
        if (bindings.matches(cnime::KeyAction::PrevCandidate, keyval)) {
            ibus_lookup_table_cursor_up(session->table);
            ibus_engine_update_lookup_table(engine, session->table, TRUE);
            return TRUE;
        }
    }

    // 中文模式：按标点键弹出候选窗（复用拼音选字流程）。
    // 有拼音缓冲时先提交当前候选，再弹标点候选；翻页键已在上面对冲。
    if (!session->input.englishMode()) {
        const auto puncts = session->punctuation.candidates(keyval);
        if (!puncts.empty()) {
            // 标点模式下切换候选组不提交当前候选；只有拼音缓冲才先上屏
            if (!session->input.empty() && !session->input.punctuationMode()) {
                const unsigned index = session->input.pageStart(session->pageSize)
                                       + ibus_lookup_table_get_cursor_in_page(session->table);
                const auto chosen = session->input.commitAt(index);
                if (!chosen.commitText.empty()) {
                    IBusText* commit = ibus_text_new_from_string(chosen.commitText.c_str());
                    ibus_engine_commit_text(engine, commit);
                }
            }
            // preedit 显示按键符号本身
            const gchar* keyName = ibus_keyval_name(keyval);
            std::string key = (keyName && std::strlen(keyName) == 1)
                              ? keyName : std::string(1, static_cast<char>(keyval));
            session->input.startPunctuation(puncts, key);
            syncUi(engine, session);
            return TRUE;
        }
    }

    const auto result = session->input.handle(keyval, state, bindings);
    switch (result.action) {
        case cnime::KeyResult::Updated:
            syncUi(engine, session);
            return TRUE;
        case cnime::KeyResult::Cleared:
            clearPreedit(engine);
            setAuxText(engine, "");
            ibus_lookup_table_clear(session->table);
            ibus_engine_update_lookup_table(engine, session->table, FALSE);
            return TRUE;
        case cnime::KeyResult::Committed: {
            if (!result.commitText.empty()) {
                IBusText* commit = ibus_text_new_from_string(result.commitText.c_str());
                ibus_engine_commit_text(engine, commit);
            }
            clearPreedit(engine);
            setAuxText(engine, "");
            ibus_lookup_table_clear(session->table);
            ibus_engine_update_lookup_table(engine, session->table, FALSE);
            return TRUE;
        }
        case cnime::KeyResult::PartialCommit: {
            // 逐字上屏：提交一个字，剩余拼音继续显示候选
            if (!result.commitText.empty()) {
                IBusText* commit = ibus_text_new_from_string(result.commitText.c_str());
                ibus_engine_commit_text(engine, commit);
            }
            syncUi(engine, session);
            return TRUE;
        }
        case cnime::KeyResult::Ignored:
        default:
            return FALSE;
    }
}

static void cnime_engine_reset_session(IBusEngine* engine) {
    EngineState* session = CNIME_ENGINE(engine)->state;
    session->input.clear();
    clearPreedit(engine);
    setAuxText(engine, "");
    ibus_lookup_table_clear(session->table);
    ibus_engine_update_lookup_table(engine, session->table, FALSE);
}

static void cnime_engine_property_activate(IBusEngine* engine, const gchar* name, guint) {
    EngineState* session = CNIME_ENGINE(engine)->state;
    if (g_strcmp0(name, "InputMode") == 0) {
        session->input.setEnglishMode(!session->input.englishMode());
        refreshMode(engine, session);
        syncUi(engine, session);
        return;
    }
    if (g_strcmp0(name, "Preferences") != 0) {
        return;
    }
    GError* error = nullptr;
    if (!g_spawn_command_line_async(CNIME_SETUP_BIN, &error)) {
        g_warning("无法启动 cnime 设置: %s", error ? error->message : "未知错误");
        if (error) {
            g_error_free(error);
        }
    }
}

static void registerUi(IBusEngine* engine, EngineState* session) {
    if (session->props) {
        ibus_engine_register_properties(engine, session->props);
    }
}

static void cnime_engine_enable(IBusEngine* engine) {
    registerUi(engine, CNIME_ENGINE(engine)->state);
}

static void cnime_engine_focus_in(IBusEngine* engine) {
    registerUi(engine, CNIME_ENGINE(engine)->state);
}

static void cnime_engine_focus_out(IBusEngine* engine) {
    cnime_engine_reset_session(engine);
}

static void cnime_engine_reset(IBusEngine* engine) {
    cnime_engine_reset_session(engine);
}

static void cnime_engine_finalize(GObject* object) {
    CnimeEngine* self = CNIME_ENGINE(object);
    if (self->state) {
        g_clear_object(&self->state->table);
        g_clear_object(&self->state->props);
        delete self->state;
        self->state = nullptr;
    }
    G_OBJECT_CLASS(cnime_engine_parent_class)->finalize(object);
}

static void cnime_engine_init(CnimeEngine* self) {
    self->state = new EngineState();
    self->state->pageSize = cnime::Pinyin::pageSize();
    self->state->table = ibus_lookup_table_new(
        static_cast<guint>(self->state->pageSize), 0, TRUE, FALSE);
    g_object_ref_sink(self->state->table);
    ibus_lookup_table_set_orientation(
        self->state->table,
        cnime::Pinyin::horizontalLayout() ? IBUS_ORIENTATION_HORIZONTAL
                                          : IBUS_ORIENTATION_VERTICAL);

    self->state->props = cnime::properties::build(&self->state->modeProperty);
    g_object_ref_sink(self->state->props);  // 长期持有，register 只加引用不接管
}

static void cnime_engine_class_init(CnimeEngineClass* klass) {
    G_OBJECT_CLASS(klass)->finalize = cnime_engine_finalize;
    auto* engine_class = IBUS_ENGINE_CLASS(klass);
    engine_class->process_key_event = cnime_engine_process_key_event;
    engine_class->property_activate = cnime_engine_property_activate;
    engine_class->enable = cnime_engine_enable;
    engine_class->focus_in = cnime_engine_focus_in;
    engine_class->focus_out = cnime_engine_focus_out;
    engine_class->reset = cnime_engine_reset;
}

CnimeEngine* cnime_engine_new(IBusBus* bus, const gchar* engine_name) {
    static guint serial = 0;
    gchar* path = g_strdup_printf("/org/freedesktop/IBus/Engine/%u", ++serial);
    IBusEngine* engine = ibus_engine_new_with_type(
        CNIME_TYPE_ENGINE,
        engine_name ? engine_name : "cnime-pinyin",
        path,
        ibus_bus_get_connection(bus));
    g_free(path);
    return CNIME_ENGINE(engine);
}
