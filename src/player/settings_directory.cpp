#include "settings_directory.hpp"
#include <shlobj.h>

namespace lp {
std::filesystem::path defaultSettingsDirectory() {
    PWSTR root{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &root)))
        return {};
    std::filesystem::path directory(root);
    CoTaskMemFree(root);
    return directory / L"LightweightPlayer" / L"Settings";
}
} // namespace lp
