#include "player/settings_directory.hpp"
#include <array>
#include <windows.h>

namespace lp {
std::filesystem::path defaultSettingsDirectory() {
    std::array<wchar_t, 32768> buffer{};
    auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size())
        return {};
    const std::filesystem::path executable(std::wstring_view(buffer.data(), length));
    if (executable.filename() != L"resume-ui-observer.exe")
        return {};
    const auto parent = executable.parent_path();
    if (GetFileAttributesW((parent / L"resume-observer.profile").c_str()) == INVALID_FILE_ATTRIBUTES)
        return {};
    return parent / L"isolated-resume-profile";
}
} // namespace lp
