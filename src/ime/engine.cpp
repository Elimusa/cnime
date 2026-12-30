#include "engine.h"

#include "core/key_bindings.h"
#include "input_state.h"
#include "key_codes.h"
#include "properties.h"
#include "pinyin/pinyin.h"

#include <string>

#ifndef CNIME_SETUP_BIN
#define CNIME_SETUP_BIN "cnime-setup"
#endif

namespace {

struct EngineState {
    cnime::InputState input;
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
    for (const auto& word : state->input.candidates()) {
        IBusText* item = ibus_text_new_from_string(word.c_str());
        ibus_lookup_table_append_candidate(state->table, item);
    }
    // InputState 是候选光标的唯一来源，IBus 表只负责显示
    ibus_lookup_table_set_cursor_pos(state->table, state->input.cursor());
}

void syncUi(IBusEngine* engine, EngineState* state) {
    clearPreedit(engine);  // 输入框内不显示拼音
    setAuxText(engine, state->input.displayBuffer());
    rebuildTable(state);
    ibus_engine_update_lookup_table(
        engine, state->table, !state->input.candidates().empty());
}

void clearUi(IBusEngine* engine, EngineState* state) {
    clearPreedit(engine);
    setAuxText(engine, "");
    ibus_lookup_table_clear(state->table);
    ibus_lookup_table_set_cursor_pos(state->table, 0);
    ibus_engine_update_lookup_table(engine, state->table, FALSE);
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

    auto commit = [engine](const std::string& text) {
        if (!text.empty()) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string(text.c_str()));
        }
    };

    // 按键语义统一由 InputState 解释，engine 只负责上屏与 UI 同步
    const auto result = session->input.handle(keyval, state, bindings);
    switch (result.action) {
        case cnime::KeyResult::Updated:
            syncUi(engine, session);
            return TRUE;
        case cnime::KeyResult::Swallowed:
            return TRUE;
        case cnime::KeyResult::Cleared:
            clearUi(engine, session);
            return TRUE;
        case cnime::KeyResult::Committed:
            commit(result.commitText);
            clearUi(engine, session);
            return TRUE;
        case cnime::KeyResult::PartialCommit:
            commit(result.commitText);
            syncUi(engine, session);
            return TRUE;
        case cnime::KeyResult::Dismissed:
            clearUi(engine, session);
            return FALSE;
        case cnime::KeyResult::Ignored:
        default:
            return FALSE;
    }
}

static void cnime_engine_reset_session(IBusEngine* engine) {
    EngineState* session = CNIME_ENGINE(engine)->state;
    session->input.clear();
    clearUi(engine, session);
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
