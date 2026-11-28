#pragma once
#include "shortcuts.hpp"
#include <filesystem>

namespace lp::ui {
ShortcutResult loadSavedShortcuts();
ShortcutResult importShortcuts(const std::filesystem::path &source);
ShortcutResult saveShortcuts(ShortcutResult result);
} // namespace lp::ui
