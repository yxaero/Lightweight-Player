#include "player/shortcuts.hpp"
#include <iostream>

int main() {
    using namespace lp::ui;
    using namespace commands;
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::cerr << what << '\n';
            ++failures;
        }
    };
    auto player = parseShortcuts(defaultShortcuts);
    check(player.error.empty() && player.profile.resolve(VK_LEFT, 0) == find(seekBack), "Player arrow");
    auto editor = changePreset(player.profile, true);
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('V', Ctrl) == find(pasteUrl) && find(pasteUrl)->repeat == Repeat::Once,
              "explicit paste-to-play in both playback presets");
    const auto oldPaste = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Ctrl+V"]}})",
        ShortcutLoad::ExistingSettings);
    check(oldPaste.error.empty() && oldPaste.profile.resolve('V', Ctrl) == find(saveFrame) &&
              oldPaste.profile.keyLines(pasteUrl).empty() &&
              parseShortcuts(oldPaste.profile.json).profile.resolve('V', Ctrl) == find(saveFrame),
          "existing Ctrl+V assignment survives paste-to-play migration and reload");
    for (const auto *preset : {&player.profile, &editor.profile}) {
        unsigned key = '1';
        for (const auto command : {regularWindow, halfWindow, largeWindow, doubleWindow, fitWindowToScreen}) {
            check(preset->resolve(key++, 0) == find(command) && find(command)->repeat == Repeat::Once,
                  "number-row window sizes in both keyboard presets");
        }
        check(!preset->resolve(VK_NUMPAD1, 0) && preset->resolve('Z', 0) == find(actualSize),
              "window sizes are independent of keypad input and picture framing");
    }
    const auto oldDigits = parseShortcuts(
        R"({"schemaVersion":2,"preset":"editor","overrides":{"capture.file.clean":["1","2","3","4","5"]}})",
        ShortcutLoad::ExistingSettings);
    check(oldDigits.error.empty(), "existing number key assignments remain valid");
    const auto persistedDigits = parseShortcuts(oldDigits.profile.json);
    for (unsigned key = '1'; key <= '5'; ++key)
        check(persistedDigits.error.empty() && persistedDigits.profile.resolve(key, 0) == find(saveFrame),
              "existing digit assignments survive export and reload");
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('U', Ctrl) == find(openUrl), "Open URL in both keyboard presets");
    const auto oldUrlBinding = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Ctrl+U"]}})",
        ShortcutLoad::ExistingSettings);
    check(oldUrlBinding.error.empty() && oldUrlBinding.profile.resolve('U', Ctrl) == find(saveFrame) &&
              oldUrlBinding.profile.keyLines(openUrl).empty(),
          "existing assignments survive introduction of Open URL");
    for (auto id : {subRaise, subLower, subPositionReset}) {
        const auto *entry = find(id);
        check(entry && entry->context == Availability::SubtitlePosition &&
                  player.profile.keyLines(id).empty() && editor.profile.keyLines(id).empty(),
              "subtitle position commands are available to bind in both presets");
    }
    const auto placementKey = editKeys(player.profile, subRaise, L"F6");
    check(placementKey.error.empty() && placementKey.profile.resolve(VK_F6, 0) == find(subRaise),
          "a custom shortcut uses the subtitle position command");
    for (const auto *preset : {&player.profile, &editor.profile}) {
        check(preset->resolve('C', Alt) == find(aiCaptions) &&
                  preset->resolve('T', Alt) == find(aiTranslation) &&
                  preset->resolve('B', Alt) == find(aiBilingual) && preset->keyLines(systemCaptions).empty(),
              "internal AI defaults and unbound Windows guidance in both presets");
        for (auto command : {systemCaptions, aiCaptions, aiTranslation, aiBilingual}) {
            const auto *entry = find(command);
            check(entry && entry->repeat == Repeat::Once && entry->context == Availability::Always,
                  "guidance and unavailable internal actions are discrete and independent of media");
        }
    }
    for (const auto *preset : {"player", "editor"}) {
        const auto oldSettings = std::string(R"({"schemaVersion":2,"preset":")") + preset +
                                 R"(","overrides":{"capture.file.clean":["Alt+C","Alt+T","Alt+B"]}})";
        const auto migrated = parseShortcuts(oldSettings, ShortcutLoad::ExistingSettings);
        check(migrated.error.empty() && !parseShortcuts(oldSettings).error.empty(),
              "existing AI-chord assignments migrate while conflicting explicit imports are rejected");
        if (migrated.error.empty()) {
            const auto reloaded = parseShortcuts(migrated.profile.json);
            const auto switched = changePreset(migrated.profile, !migrated.profile.editor);
            check(reloaded.error.empty() && switched.error.empty(), "migrated AI chords can be reopened");
            for (const auto *profile : {&migrated.profile, &reloaded.profile, &switched.profile})
                check(profile->resolve('C', Alt) == find(saveFrame) &&
                          profile->resolve('T', Alt) == find(saveFrame) &&
                          profile->resolve('B', Alt) == find(saveFrame) &&
                          profile->keyLines(aiCaptions).empty() && profile->keyLines(aiTranslation).empty() &&
                          profile->keyLines(aiBilingual).empty(),
                      "all three custom assignments survive reload and switching presets");
        }
    }
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve(VK_CAPITAL, 0) == find(compactInspector) &&
                  preset->resolve('I', Ctrl) == find(compactInspector) &&
                  preset->resolve('I', Ctrl | Shift) == find(detailedInspector) &&
                  !preset->resolve(VK_TAB, 0) && find(compactInspector)->repeat == Repeat::Once,
              "Caps Lock and Ctrl+I toggle compact information while Tab stays available for focus");
    const auto priorInfo = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Ctrl+I"]}})",
        ShortcutLoad::ExistingSettings);
    check(priorInfo.error.empty() && priorInfo.profile.resolve('I', Ctrl) == find(saveFrame) &&
              priorInfo.profile.resolve(VK_CAPITAL, 0) == find(compactInspector) &&
              parseShortcuts(priorInfo.profile.json).error.empty(),
          "existing Ctrl+I customization retains the Caps Lock information binding");
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('P', Ctrl) == find(togglePlaylist) &&
                  find(togglePlaylist)->repeat == Repeat::Once,
              "both presets open the playlist once per press");
    const auto priorPlaylist = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Ctrl+P"]}})",
        ShortcutLoad::ExistingSettings);
    check(priorPlaylist.error.empty() && priorPlaylist.profile.resolve('P', Ctrl) == find(saveFrame) &&
              priorPlaylist.profile.keyLines(togglePlaylist).empty() &&
              parseShortcuts(priorPlaylist.profile.json).error.empty(),
          "a customized Ctrl+P survives adding the playlist");
    for (const auto *preset : {&player.profile, &editor.profile}) {
        check(preset->resolve('M', Shift) == find(audioNext) && preset->resolve('M', 0) == find(mute) &&
                  preset->resolve(VK_OEM_4, Ctrl | Shift) == find(audioEarlier) &&
                  preset->resolve(VK_OEM_6, Ctrl | Shift) == find(audioLater) &&
                  preset->resolve(VK_OEM_5, Ctrl | Shift) == find(audioReset) &&
                  preset->resolve(VK_OEM_4, Ctrl) == find(subEarlier) &&
                  find(audioNext)->repeat == Repeat::Once && find(audioReset)->repeat == Repeat::Once &&
                  find(audioEarlier)->repeat == Repeat::Controlled &&
                  find(audioLater)->repeat == Repeat::Controlled,
              "both audio presets retain independent subtitle and mute controls and repeat policies");
    }
    const auto priorAudio = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Shift+M","Ctrl+Shift+]"]}})",
        ShortcutLoad::ExistingSettings);
    check(priorAudio.error.empty() && priorAudio.profile.resolve('M', Shift) == find(saveFrame) &&
              priorAudio.profile.resolve(VK_OEM_6, Ctrl | Shift) == find(saveFrame) &&
              priorAudio.profile.keyLines(audioNext).empty() &&
              priorAudio.profile.keyLines(audioLater).empty() &&
              parseShortcuts(priorAudio.profile.json).error.empty() &&
              changePreset(priorAudio.profile, true).error.empty(),
          "prior explicit bindings survive new audio defaults, saving and preset changes");
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('Z', Ctrl) == find(undoSeek) && preset->resolve('Y', Ctrl) == find(redoSeek) &&
                  preset->resolve('Z', Ctrl | Shift) == find(redoSeek) &&
                  find(undoSeek)->repeat == Repeat::Controlled &&
                  find(redoSeek)->repeat == Repeat::Controlled,
              "seek undo and both redo aliases in both presets");
    const auto savedRedoAlias = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["Ctrl+Shift+Z"]}})",
        ShortcutLoad::ExistingSettings);
    check(savedRedoAlias.error.empty() && savedRedoAlias.profile.resolve('Y', Ctrl) == find(redoSeek) &&
              savedRedoAlias.profile.resolve('Z', Ctrl | Shift) == find(saveFrame) &&
              parseShortcuts(savedRedoAlias.profile.json).profile.bindings == savedRedoAlias.profile.bindings,
          "custom assignment of one redo alias preserves the other alias and round-trips");
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('Z', 0) == find(actualSize) && find(actualSize)->repeat == Repeat::Once,
              "Z toggles actual size once in both presets");
    const auto customZ =
        parseShortcuts(R"({"schemaVersion":2,"preset":"editor","overrides":{"loop.file.toggle":["Z"]}})",
                       ShortcutLoad::ExistingSettings);
    check(customZ.error.empty() && customZ.profile.resolve('Z', 0) == find(repeatFile) &&
              customZ.profile.keyLines(actualSize).empty() &&
              parseShortcuts(customZ.profile.json).error.empty(),
          "an explicit Z binding survives the actual-size default and round-trips");
    for (const auto *preset : {&player.profile, &editor.profile})
        check(preset->resolve('R', 0) == find(repeatFile) && find(repeatFile)->repeat == Repeat::Once,
              "R toggles whole-file repeat once in both presets");
    const auto customR =
        parseShortcuts(R"({"schemaVersion":2,"preset":"player","overrides":{"loop.ab.toggle":["R"]}})",
                       ShortcutLoad::ExistingSettings);
    check(customR.error.empty() && customR.profile.resolve('R', 0) == find(rangeToggle) &&
              customR.profile.keyLines(repeatFile).empty() &&
              parseShortcuts(customR.profile.json).error.empty(),
          "a saved custom R binding survives the new file-repeat default and round-trips");
    for (const auto *preset : {&player.profile, &editor.profile}) {
        for (auto command : {rangeSetA, rangeSetB, rangeToggle, rangeClear, rangeSetIn, rangeSetOut,
                             rangeGotoIn, rangeGotoOut}) {
            const auto *entry = find(command);
            check(entry && preset->resolve(entry->key, entry->modifiers) == entry &&
                      entry->repeat == Repeat::Once,
                  "range default in both presets");
        }
    }
    const std::string priorRangeKey =
        R"({"schemaVersion":2,"preset":"editor","overrides":{"media.next":["I"]}})";
    auto rangeUpgrade = parseShortcuts(priorRangeKey, ShortcutLoad::ExistingSettings);
    check(!parseShortcuts(priorRangeKey).error.empty() && rangeUpgrade.error.empty() &&
              rangeUpgrade.profile.resolve('I', 0) == find(nextFile) &&
              rangeUpgrade.profile.keyLines(rangeSetIn).empty() &&
              parseShortcuts(rangeUpgrade.profile.json).error.empty(),
          "an older folder override keeps its key when range defaults are introduced");
    const std::string eightKeys =
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["A","B","Shift+B","Ctrl+L","I","O","Shift+I","Shift+O"]}})";
    auto allReserved = parseShortcuts(eightKeys, ShortcutLoad::ExistingSettings);
    check(allReserved.error.empty() && !parseShortcuts(eightKeys).error.empty(),
          "startup retains eight existing bindings and explicit import reports their collisions");
    if (allReserved.error.empty()) {
        auto reloaded = parseShortcuts(allReserved.profile.json);
        auto switched = changePreset(allReserved.profile, true);
        check(reloaded.error.empty() && switched.error.empty(),
              "migrated range profile survives save and preset change");
        for (auto command : {rangeSetA, rangeSetB, rangeToggle, rangeClear, rangeSetIn, rangeSetOut,
                             rangeGotoIn, rangeGotoOut}) {
            const auto *entry = find(command);
            for (const auto *profile : {&allReserved.profile, &reloaded.profile, &switched.profile})
                check(profile->resolve(entry->key, entry->modifiers) == find(saveFrame) &&
                          profile->keyLines(command).empty(),
                      "all eight legacy choices survive startup, strict round trip and preset switch");
            check(!editKeys(allReserved.profile, command, std::nullopt).error.empty(),
                  "a deliberate restore cannot steal an explicitly assigned key");
        }
    }
    const std::string twoExplicit =
        R"({"schemaVersion":2,"preset":"editor","overrides":{"range.goto_in":["Shift+I"],"capture.file.clean":["shift+i"]}})";
    const std::string twoLegacy =
        R"({"schemaVersion":2,"preset":"editor","overrides":{"media.next":["A"],"capture.file.clean":["a"]}})";
    for (auto mode : {ShortcutLoad::Strict, ShortcutLoad::ExistingSettings}) {
        check(!parseShortcuts(twoExplicit, mode).error.empty() &&
                  !parseShortcuts(twoLegacy, mode).error.empty(),
              "explicit range conflicts and competing legacy claims both retain their errors");
        auto remapped = parseShortcuts(
            R"({"schemaVersion":2,"preset":"player","overrides":{"media.next":["I"],"range.set_in":["F6"],"future.example":["O"]}})",
            mode);
        check(remapped.error.empty() && remapped.profile.resolve('I', 0) == find(nextFile) &&
                  remapped.profile.resolve(VK_F6, 0) == find(rangeSetIn) &&
                  remapped.profile.resolve('O', 0) == find(rangeSetOut),
              "distinct explicit mappings coexist, and an inert future ID does not reserve a range key");
        for (const auto *collision :
             {R"({"schemaVersion":2,"preset":"player","overrides":{"range.set_in":["PageDown"]}})",
              R"({"schemaVersion":2,"preset":"player","overrides":{"range.set_in":["A"]}})",
              R"({"schemaVersion":2,"preset":"player","overrides":{"media.next":["PageUp"]}})"})
            check(!parseShortcuts(collision, mode).error.empty(),
                  "a later or same-generation override cannot silently claim an older or peer default");
        auto resolved = parseShortcuts(
            R"({"schemaVersion":2,"preset":"player","overrides":{"range.set_in":["PageDown"],"media.next":[]}})",
            mode);
        check(resolved.error.empty() && resolved.profile.resolve(VK_NEXT, 0) == find(rangeSetIn),
              "explicitly releasing the old binding allows a deliberate reassignment");
    }
    check(editor.error.empty() && editor.profile.resolve(VK_LEFT, 0) == find(previousFrame) &&
              editor.profile.resolve(VK_LEFT, Ctrl) == find(seekBack) &&
              editor.profile.resolve(VK_LEFT, Alt) == find(seekLongBack) &&
              editor.profile.resolve(VK_LEFT, Shift) == find(seekFineBack),
          "Editor exact modifier matrix");
    auto imported = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["F6","Shift+Q"],"capture.clipboard.clean":[],"future.example":["F7"]}})");
    check(imported.error.empty() && imported.profile.resolve(VK_F6, 0) == find(saveFrame) &&
              imported.profile.resolve('Q', Shift) == find(saveFrame) &&
              !imported.profile.resolve('S', Ctrl) && !imported.profile.resolve('C', Ctrl) &&
              !imported.profile.resolve(VK_F7, 0),
          "independent overrides and unbinding");
    auto changed = changePreset(imported.profile, true);
    check(changed.profile.json.find("future.example") != std::string::npos &&
              changed.profile.resolve('W', Ctrl) == find(chooseCamera),
          "inert future ID and camera alias");
    const std::string legacy =
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["pagedown","Shift+Ctrl+O"],"future.example":["PageUp"]}})";
    auto upgraded = parseShortcuts(legacy, ShortcutLoad::ExistingSettings);
    check(!parseShortcuts(legacy).error.empty(), "ordinary import must report new default conflicts");
    check(upgraded.error.empty() && !upgraded.notice.empty() &&
              upgraded.profile.resolve(VK_NEXT, 0) == find(saveFrame) &&
              upgraded.profile.resolve('O', Ctrl | Shift) == find(saveFrame) &&
              upgraded.profile.resolve(VK_PRIOR, 0) == find(previousFile) &&
              upgraded.profile.keyLines(nextFile).empty() && upgraded.profile.keyLines(openFolder).empty(),
          "previously saved overrides retain their keys when navigation defaults are introduced");
    if (upgraded.error.empty()) {
        auto roundTrip = parseShortcuts(upgraded.profile.json);
        auto otherPreset = changePreset(upgraded.profile, true);
        auto reassigned = editKeys(upgraded.profile, nextFile, L"F8");
        check(roundTrip.error.empty() && roundTrip.profile.bindings == upgraded.profile.bindings &&
                  roundTrip.profile.json.find("future.example") != std::string::npos &&
                  otherPreset.error.empty() && otherPreset.profile.resolve(VK_NEXT, 0) == find(saveFrame) &&
                  reassigned.error.empty() && reassigned.profile.resolve(VK_F8, 0) == find(nextFile),
              "upgraded profile supports export, preset changes and edits");
    }
    auto explicitConflict = parseShortcuts(
        R"({"schemaVersion":2,"preset":"player","overrides":{"media.next":["PageDown"],"capture.file.clean":["PageDown"]}})",
        ShortcutLoad::ExistingSettings);
    check(!explicitConflict.error.empty(), "two explicit bindings must conflict even during startup");
    std::string full =
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["PageDown"])";
    for (int i = 1; i < 256; ++i)
        full += ",\"future." + std::to_string(i) + "\":[]";
    full += "}}";
    auto atLimit = parseShortcuts(full, ShortcutLoad::ExistingSettings);
    check(atLimit.error.empty() && atLimit.profile.json == full,
          "a full saved profile stays within its bound");
    if (atLimit.error.empty()) {
        auto switched = changePreset(atLimit.profile, true);
        auto released = editKeys(atLimit.profile, saveFrame, L"F6");
        auto restore = editKeys(atLimit.profile, nextFile, std::nullopt);
        check(switched.error.empty() && switched.profile.resolve(VK_NEXT, 0) == find(saveFrame) &&
                  parseShortcuts(switched.profile.json, ShortcutLoad::ExistingSettings).error.empty() &&
                  released.error.empty() && released.profile.resolve(VK_NEXT, 0) == find(nextFile) &&
                  !restore.error.empty(),
              "bounded settings support preset changes, explicit rebind, relaunch and conflict detection");
    }
    std::string nearLimit =
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["PageDown"]},"metadata":")";
    nearLimit.append(65536 - nearLimit.size() - 2, 'a');
    nearLimit += "\"}";
    auto atByteLimit = parseShortcuts(nearLimit, ShortcutLoad::ExistingSettings);
    check(atByteLimit.error.empty() && atByteLimit.profile.json == nearLimit &&
              atByteLimit.profile.resolve(VK_NEXT, 0) == find(saveFrame),
          "a valid 64 KiB profile remains readable on the next launch");
    for (auto input :
         {"[]", "{", R"({"schemaVersion":1,"preset":"player"})",
          R"({"schemaVersion":2,"preset":"player","preset":"editor"})",
          R"({"schemaVersion":2,"preset":"player","overrides":{"speed.reset":["Alt+F4"]}})",
          R"({"schemaVersion":2,"preset":"player","overrides":{"speed.reset":["Ctrl+j"]}})",
          R"({"schemaVersion":2,"preset":"player","overrides":{"speed.reset":["F8","f8"]}})",
          R"({"schemaVersion":2,"preset":"player","overrides":{"captions.system.guide":["Win+Ctrl+L"]}})",
          R"({"schemaVersion":2,"preset":"player","overrides":{"speed.reset":["Win+L"]}})"})
        check(!parseShortcuts(input).error.empty() &&
                  !parseShortcuts(input, ShortcutLoad::ExistingSettings).error.empty(),
              "invalid profile was accepted");
    return failures ? 1 : 0;
}
