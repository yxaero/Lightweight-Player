#include "player/shortcuts.hpp"
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size <= 65536) {
        const std::string text(reinterpret_cast<const char *>(data), size);
        for (auto mode : {lp::ui::ShortcutLoad::Strict, lp::ui::ShortcutLoad::ExistingSettings}) {
            auto parsed = lp::ui::parseShortcuts(text, mode);
            if (parsed.error.empty())
                lp::ui::changePreset(parsed.profile, !parsed.profile.editor);
        }
    }
    return 0;
}
