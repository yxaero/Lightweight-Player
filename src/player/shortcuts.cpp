#include "shortcuts.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>

namespace lp::ui {
using namespace commands;
namespace {
using Json = nlohmann::json;
struct KeyName {
    unsigned key;
    const char *name;
    const char *alias;
};
constexpr KeyName named[] = {{VK_SPACE, "Space", ""},
                             {VK_CAPITAL, "Caps Lock", "CapsLock"},
                             {VK_RETURN, "Enter", "Return"},
                             {VK_LEFT, "Left", ""},
                             {VK_RIGHT, "Right", ""},
                             {VK_UP, "Up", ""},
                             {VK_DOWN, "Down", ""},
                             {VK_HOME, "Home", ""},
                             {VK_END, "End", ""},
                             {VK_PRIOR, "PageUp", ""},
                             {VK_NEXT, "PageDown", ""},
                             {VK_INSERT, "Insert", ""},
                             {VK_DELETE, "Delete", ""},
                             {VK_NUMPAD0, "Num0", "Numpad0"},
                             {VK_OEM_COMMA, ",", "VK_OEM_COMMA"},
                             {VK_OEM_PERIOD, ".", "VK_OEM_PERIOD"},
                             {VK_OEM_PLUS, "=", "VK_OEM_PLUS"},
                             {VK_OEM_MINUS, "-", "VK_OEM_MINUS"},
                             {VK_OEM_4, "[", "VK_OEM_4"},
                             {VK_OEM_6, "]", "VK_OEM_6"},
                             {VK_OEM_5, "\\", "VK_OEM_5"},
                             {VK_OEM_1, ";", "VK_OEM_1"},
                             {VK_OEM_2, "/", "VK_OEM_2"},
                             {VK_OEM_3, "`", "VK_OEM_3"},
                             {VK_OEM_7, "'", "VK_OEM_7"}};
bool equal(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::toupper(static_cast<unsigned char>(x)) ==
                      std::toupper(static_cast<unsigned char>(y));
           });
}
std::optional<Chord> parseChord(std::string_view text) {
    unsigned mods = 0;
    for (auto pos = text.find('+'); pos != text.npos; pos = text.find('+')) {
        const auto part = text.substr(0, pos);
        unsigned bit = equal(part, "Ctrl")    ? Ctrl
                       : equal(part, "Alt")   ? Alt
                       : equal(part, "Shift") ? Shift
                                              : 0;
        if (!bit || (mods & bit))
            return {};
        mods |= bit;
        text.remove_prefix(pos + 1);
    }
    unsigned key = 0;
    if (text.size() == 1 && std::isalnum(static_cast<unsigned char>(text[0])))
        key = static_cast<unsigned>(std::toupper(static_cast<unsigned char>(text[0])));
    else if (text.size() >= 2 && (text[0] == 'F' || text[0] == 'f')) {
        unsigned number{};
        auto [end, err] = std::from_chars(text.data() + 1, text.data() + text.size(), number);
        if (err == std::errc{} && end == text.data() + text.size() && number >= 1 && number <= 24)
            key = VK_F1 + number - 1;
    }
    for (const auto &n : named)
        if (equal(text, n.name) || (*n.alias && equal(text, n.alias)))
            key = n.key;
    if (!key || key == VK_F10 || (mods & (Ctrl | Alt)) == (Ctrl | Alt) ||
        ((mods & Alt) && (key == VK_F4 || key == VK_SPACE)) || (key == VK_DELETE && mods == Ctrl + Alt))
        return {};
    return Chord{key, mods};
}
std::wstring chordText(Chord chord) {
    std::wstring result;
    if (chord.modifiers & Ctrl)
        result += L"Ctrl+";
    if (chord.modifiers & Alt)
        result += L"Alt+";
    if (chord.modifiers & Shift)
        result += L"Shift+";
    if (chord.key >= VK_F1 && chord.key <= VK_F24)
        return result + L"F" + std::to_wstring(chord.key - VK_F1 + 1);
    for (const auto &n : named)
        if (n.key == chord.key) {
            const std::string_view name(n.name);
            return result + std::wstring(name.begin(), name.end());
        }
    return result + static_cast<wchar_t>(chord.key);
}
} // namespace
const Entry *ShortcutProfile::resolve(unsigned key, unsigned modifiers) const {
    auto match = bindings.find({key, modifiers});
    return match == bindings.end() ? nullptr : commands::find(match->second);
}
std::wstring ShortcutProfile::keyLines(Id command) const {
    std::wstring result;
    auto keys = byCommand.find(command);
    if (keys != byCommand.end())
        for (const auto &chord : keys->second) {
            if (!result.empty())
                result += L"\r\n";
            result += chordText(chord);
        }
    return result;
}
std::wstring ShortcutProfile::label(Id command) const {
    auto result = keyLines(command);
    for (size_t i = 0; (i = result.find(L"\r\n", i)) != result.npos; i += 3)
        result.replace(i, 2, L" / ");
    return result;
}
namespace {
unsigned defaultGeneration(Id command) {
    if (command == pasteUrl)
        return 12;
    if (command >= regularWindow && command <= fitWindowToScreen)
        return 11;
    if (command == openUrl)
        return 10;
    if (command >= systemCaptions && command <= aiBilingual)
        return 9;
    if (command == compactInspector || command == detailedInspector)
        return 8;
    if (command == togglePlaylist)
        return 7;
    if (command >= audioNext && command <= audioReset)
        return 6;
    if (command == undoSeek || command == redoSeek)
        return 5;
    if (command == actualSize)
        return 4;
    if (command == repeatFile)
        return 3;
    if (command >= rangeSetA && command <= rangeEndOfMedia)
        return 2;
    if (command == openFolder || command == previousFile || command == nextFile)
        return 1;
    return 0;
}
ShortcutResult parseProfile(const std::string &text, ShortcutLoad load,
                            const ShortcutProfile *previous = nullptr, std::optional<Id> restoring = {}) {
    auto bad = [](std::wstring message) { return ShortcutResult{{}, std::move(message)}; };
    if (text.empty() || text.size() > 65536)
        return bad(L"Shortcut profiles must be between 1 byte and 64 KiB.");
    Json doc;
    try {
        std::array<std::set<std::string>, 12> seen;
        doc = Json::parse(text, [&](int depth, Json::parse_event_t event, Json &value) {
            if (depth < 0 || static_cast<size_t>(depth + 1) >= seen.size())
                throw std::invalid_argument("depth");
            if (event == Json::parse_event_t::object_start)
                seen[depth + 1].clear();
            if (event == Json::parse_event_t::key && !seen[depth].insert(value.get<std::string>()).second)
                throw std::invalid_argument("duplicate key");
            return true;
        });
    } catch (const std::exception &) {
        return bad(L"Invalid shortcut JSON, duplicate key or excess nesting.");
    }
    if (!doc.is_object() || !doc.contains("schemaVersion") || !doc["schemaVersion"].is_number_integer() ||
        doc["schemaVersion"] != 2)
        return bad(L"Unsupported shortcut schema. This preview reads version 2.");
    if (!doc.contains("preset") || (doc["preset"] != "player" && doc["preset"] != "editor"))
        return bad(L"Choose the player or editor preset in the profile.");
    if (!doc.contains("overrides"))
        doc["overrides"] = Json::object();
    if (!doc["overrides"].is_object() || doc["overrides"].size() > 256)
        return bad(L"Overrides must be an object with at most 256 commands.");
    ShortcutProfile p;
    p.editor = doc["preset"] == "editor";
    for (const auto &e : entries)
        if (e.key)
            p.byCommand[e.id].push_back({e.key, e.modifiers});
    p.byCommand[chooseCamera].push_back({'J', Ctrl});
    p.byCommand[redoSeek].push_back({'Z', Ctrl | Shift});
    p.byCommand[compactInspector].push_back({'I', Ctrl});
    p.byCommand[fitView].push_back({VK_NUMPAD0, Ctrl});
    p.byCommand[fullScreen].push_back({'F', 0});
    p.byCommand[fullScreen].push_back({VK_RETURN, Alt});
    if (p.editor) {
        p.byCommand[seekBack] = {{VK_LEFT, Ctrl}};
        p.byCommand[seekNext] = {{VK_RIGHT, Ctrl}};
        p.byCommand[seekLongBack] = {{VK_LEFT, Alt}};
        p.byCommand[seekLongNext] = {{VK_RIGHT, Alt}};
        p.byCommand[previousFrame].push_back({VK_LEFT, 0});
        p.byCommand[nextFrame].push_back({VK_RIGHT, 0});
    }
    std::map<Chord, Id> previousOverrides;
    for (const auto &[name, values] : doc["overrides"].items()) {
        if (name.empty() || name.size() > 96 || !values.is_array() || values.size() > 8)
            return bad(L"Each command needs an array of up to eight shortcuts.");
        std::vector<Chord> keys;
        for (const auto &value : values) {
            if (!value.is_string())
                return bad(L"Each shortcut must be a key name.");
            auto chord = parseChord(value.get_ref<const std::string &>());
            if (!chord)
                return bad(L"Invalid or reserved shortcut in the profile.");
            if (std::find(keys.begin(), keys.end(), *chord) != keys.end())
                return bad(L"Duplicate shortcut: " + chordText(*chord));
            keys.push_back(*chord);
        }
        for (const auto &e : entries)
            if (e.name == name) {
                if (load == ShortcutLoad::ExistingSettings || previous) {
                    for (const auto &key : keys)
                        previousOverrides.emplace(key, e.id);
                }
                p.byCommand[e.id] = std::move(keys);
                break;
            }
    }
    // These defaults were introduced after the first shortcut profiles. Keep existing assignments
    // active on upgrade, and make the resulting profile valid for editing and export.
    std::wstring notice;
    for (Id command :
         {openFolder,        previousFile,   nextFile,         rangeSetA,         rangeSetB,    rangeToggle,
          rangeClear,        rangeSetIn,     rangeSetOut,      rangeGotoIn,       rangeGotoOut, repeatFile,
          actualSize,        undoSeek,       redoSeek,         audioNext,         audioEarlier, audioLater,
          audioReset,        togglePlaylist, compactInspector, detailedInspector, aiCaptions,   aiTranslation,
          aiBilingual,       openUrl,        regularWindow,    halfWindow,        largeWindow,  doubleWindow,
          fitWindowToScreen, pasteUrl}) {
        const auto *entry = find(command);
        const std::string name(entry->name);
        if (doc["overrides"].contains(name) || command == restoring)
            continue;
        auto &keys = p.byCommand[command];
        const auto removed = std::erase_if(keys, [&](Chord key) {
            const auto existing = previousOverrides.find(key);
            if (existing == previousOverrides.end() ||
                defaultGeneration(existing->second) >= defaultGeneration(command) ||
                (previous && previous->resolve(key.key, key.modifiers) != find(existing->second)))
                return false;
            if (!notice.empty())
                notice += L"\n";
            notice += chordText(key) + L" stays assigned to " + find(existing->second)->label + L". " +
                      entry->label + L" can be assigned in the shortcut editor.";
            return true;
        });
        if (removed) {
            auto &remaining = doc["overrides"][name] = Json::array();
            for (const auto &chord : keys) {
                const auto label = chordText(chord);
                remaining.push_back(std::string(label.begin(), label.end()));
            }
        }
    }
    for (const auto &[id, keys] : p.byCommand)
        for (const auto &key : keys) {
            auto [at, inserted] = p.bindings.emplace(key, id);
            if (!inserted)
                return bad(chordText(key) + L" conflicts in playback: " + find(at->second)->label + L" / " +
                           find(id)->label);
        }
    p.json = doc.dump();
    if (p.json.size() > 65536 || doc["overrides"].size() > 256) {
        // A full, valid legacy profile may have no room for synthetic empty command arrays.
        // Keep its bounded representation. Future edits may grandfather only the same assignments.
        p.json = text;
        p.implicitDefaultOverrides = !notice.empty();
    }
    return {std::move(p), {}, std::move(notice)};
}
} // namespace
ShortcutResult parseShortcuts(const std::string &text, ShortcutLoad load) { return parseProfile(text, load); }
ShortcutResult changePreset(const ShortcutProfile &current, bool editor) {
    auto doc = Json::parse(current.json);
    doc["preset"] = editor ? "editor" : "player";
    return parseProfile(doc.dump(), ShortcutLoad::Strict,
                        current.implicitDefaultOverrides ? &current : nullptr);
}
ShortcutResult editKeys(const ShortcutProfile &current, Id command, std::optional<std::wstring> lines) {
    auto doc = Json::parse(current.json);
    std::string name(find(command)->name);
    if (!lines) {
        doc["overrides"].erase(name);
    } else {
        auto &keys = doc["overrides"][name] = Json::array();
        std::wstring_view rest(*lines);
        while (!rest.empty()) {
            auto end = rest.find_first_of(L"\r\n");
            const auto line = rest.substr(0, end);
            auto first = line.find_first_not_of(L" \t"), last = line.find_last_not_of(L" \t");
            if (first != line.npos) {
                auto key = line.substr(first, last - first + 1);
                if (key.size() > 48 || std::any_of(key.begin(), key.end(), [](wchar_t c) { return c > 127; }))
                    return {{}, L"Enter a key name such as Ctrl+F8."};
                keys.push_back(std::string(key.begin(), key.end()));
            }
            if (end == rest.npos)
                break;
            rest.remove_prefix(end + 1);
        }
    }
    return parseProfile(doc.dump(), ShortcutLoad::Strict,
                        current.implicitDefaultOverrides ? &current : nullptr,
                        lines ? std::nullopt : std::optional(command));
}
} // namespace lp::ui
