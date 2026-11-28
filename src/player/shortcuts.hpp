#pragma once

#include "commands.hpp"
#include <compare>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lp::ui {
struct Chord {
    unsigned key{}, modifiers{};
    auto operator<=>(const Chord &) const = default;
};
struct ShortcutProfile {
    bool editor{};
    bool implicitDefaultOverrides{};
    std::string json;
    std::map<Chord, commands::Id> bindings;
    std::map<commands::Id, std::vector<Chord>> byCommand;
    const commands::Entry *resolve(unsigned key, unsigned modifiers) const;
    std::wstring label(commands::Id command) const;
    std::wstring keyLines(commands::Id command) const;
};
struct ShortcutResult {
    ShortcutProfile profile;
    std::wstring error;
    std::wstring notice{};
};
enum class ShortcutLoad { Strict, ExistingSettings };
inline constexpr char defaultShortcuts[] = R"({"schemaVersion":2,"preset":"player","overrides":{}})";
ShortcutResult parseShortcuts(const std::string &text, ShortcutLoad load = ShortcutLoad::Strict);
ShortcutResult changePreset(const ShortcutProfile &current, bool editor);
ShortcutResult editKeys(const ShortcutProfile &current, commands::Id command,
                        std::optional<std::wstring> lines);
} // namespace lp::ui
