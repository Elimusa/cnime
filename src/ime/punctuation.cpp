#include "punctuation.h"

namespace cnime {

std::vector<std::string> Punctuation::candidates(guint keyval) const {
    switch (keyval) {
        case IBUS_KEY_comma: return {"，", "、", "‚", ","};
        case IBUS_KEY_period: return {"。", "．", ".", "·", "…"};
        case IBUS_KEY_slash: return {"、", "／", "/", "∕"};
        case IBUS_KEY_semicolon: return {"；", "﹔", ";"};
        case IBUS_KEY_colon: return {"：", "﹕", "∶", ":"};
        case IBUS_KEY_question: return {"？", "?", "﹖", "¿"};
        case IBUS_KEY_exclam: return {"！", "!", "‼", "¡"};
        case IBUS_KEY_parenleft: return {"（", "(", "〔", "〖"};
        case IBUS_KEY_parenright: return {"）", ")", "〕", "〗"};
        case IBUS_KEY_bracketleft: return {"【", "「", "『", "〔", "["};
        case IBUS_KEY_bracketright: return {"】", "」", "』", "〕", "]"};
        case IBUS_KEY_braceleft: return {"｛", "{"};
        case IBUS_KEY_braceright: return {"｝", "}"};
        case IBUS_KEY_less: return {"《", "〈", "「", "『", "<"};
        case IBUS_KEY_greater: return {"》", "〉", "」", "』", ">"};
        case IBUS_KEY_asciitilde: return {"～", "~", "〜", "∼"};
        case IBUS_KEY_grave:
        case IBUS_KEY_dead_grave: return {"`", "｀", "ˋ", "˙"};
        case IBUS_KEY_at: return {"＠", "@"};
        case IBUS_KEY_numbersign: return {"＃", "#"};
        case IBUS_KEY_dollar: return {"￥", "＄", "€", "$"};
        case IBUS_KEY_percent: return {"％", "%"};
        case IBUS_KEY_asciicircum: return {"……", "…", "＾", "^"};
        case IBUS_KEY_ampersand: return {"＆", "&"};
        case IBUS_KEY_asterisk: return {"＊", "×", "*"};
        case IBUS_KEY_minus: return {"－", "—", "–", "-", "﹣"};
        case IBUS_KEY_underscore: return {"——", "＿", "_", "﹍"};
        case IBUS_KEY_plus: return {"＋", "+", "﹢"};
        case IBUS_KEY_equal: return {"＝", "=", "﹦"};
        case IBUS_KEY_bar: return {"｜", "|", "‖", "│"};
        case IBUS_KEY_backslash: return {"、", "＼", "\\", "∖"};
        case IBUS_KEY_quotedbl: return {"“", "”", "「", "」", "『", "』", "\""};
        case IBUS_KEY_apostrophe: return {"‘", "’", "「", "」", "'"};
        default:
            return {};
    }
}

bool Punctuation::isPageKey(guint keyval) {
    // 这些键在有拼音缓冲时用作翻页/候选导航，让它们优先
    return keyval == IBUS_KEY_minus || keyval == IBUS_KEY_equal
           || keyval == IBUS_KEY_bracketleft || keyval == IBUS_KEY_bracketright
           || keyval == IBUS_KEY_Page_Up || keyval == IBUS_KEY_Page_Down
           || keyval == IBUS_KEY_Up || keyval == IBUS_KEY_Down;
}

bool Punctuation::isSeparator(guint keyval) {
    return keyval == IBUS_KEY_apostrophe;
}

}  // namespace cnime
