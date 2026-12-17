#include "key_codes.h"

namespace cnime::keys {

bool isLetter(guint keyval) {
    return (keyval >= 'a' && keyval <= 'z') || (keyval >= 'A' && keyval <= 'Z');
}

bool isDigit(guint keyval) {
    return keyval >= IBUS_KEY_1 && keyval <= IBUS_KEY_9;
}

bool isRelease(guint state) {
    return (state & IBUS_RELEASE_MASK) != 0;
}

bool isIgnoredModifier(guint state) {
    constexpr guint kShortcutModifiers =
        IBUS_CONTROL_MASK | IBUS_MOD1_MASK | IBUS_SUPER_MASK | IBUS_HYPER_MASK;
    return (state & kShortcutModifiers) != 0;
}

}  // namespace cnime::keys
