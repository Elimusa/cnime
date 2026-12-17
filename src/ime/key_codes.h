#pragma once

#include <ibus.h>

namespace cnime::keys {

bool isLetter(guint keyval);
bool isDigit(guint keyval);
bool isIgnoredModifier(guint state);
bool isRelease(guint state);

}  // namespace cnime::keys
