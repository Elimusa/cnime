#pragma once

#include <ibus.h>

namespace cnime::properties {

// 构建语言栏属性列表。modeOut 可选，用于返回中英模式状态项，供运行时更新。
IBusPropList* build(IBusProperty** modeOut = nullptr);
void setMode(IBusProperty* mode, bool english);

}  // namespace cnime::properties
