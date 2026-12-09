// Test-only Unicode text provider for the real keyboard and playback paths on a shared desktop.
// The production reader is independently exercised against a fresh, non-visible Windows station.
#include "player/clipboard_address.hpp"
#include "player/settings_directory.hpp"

#include <array>
#include <filesystem>
#include <fstream>

namespace {
std::filesystem::path fixtureRoot() {
    std::array<wchar_t, 32768> path{};
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size())
        return {};
    const std::filesystem::path executable(std::wstring_view(path.data(), length));
    if (executable.filename() != L"rtmp-paste-observer.exe")
        return {};
    if (GetFileAttributesW((executable.parent_path() / L"rtmp-clipboard.fixture").c_str()) ==
        INVALID_FILE_ATTRIBUTES)
        return {};
    return executable.parent_path();
}
} // namespace

namespace lp {
std::filesystem::path defaultSettingsDirectory() {
    const auto root = fixtureRoot();
    if (root.empty())
        return {};
    return root / L"isolated-rtmp-profile";
}
} // namespace lp

namespace lp::ui {
std::wstring readClipboardAddress(DWORD) {
    const auto root = fixtureRoot();
    if (root.empty())
        return {};
    std::ifstream text(root / L"rtmp-clipboard.fixture", std::ios::binary);
    std::array<char, 1025> bytes{};
    text.read(bytes.data(), bytes.size());
    const auto n = text.gcount();
    if (!text.eof() || n < 1 || n >= static_cast<std::streamsize>(bytes.size()))
        return {};
    const std::string_view item(bytes.data(), static_cast<size_t>(n));
    if (!item.starts_with("rtmp://127.0.0.1:") && !item.starts_with("http://127.0.0.1:") &&
        item != "generated-invalid-text")
        return {};
    return {item.begin(), item.end()};
}
} // namespace lp::ui
