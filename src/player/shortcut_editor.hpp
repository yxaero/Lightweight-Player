#pragma once
#include "shortcuts.hpp"
namespace lp::ui {
std::optional<ShortcutProfile> editShortcuts(HWND owner, const ShortcutProfile &current);
}
