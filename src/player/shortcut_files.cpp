#include "shortcut_files.hpp"
#include "local_file.hpp"
#include "settings_directory.hpp"
#include <shlobj.h>

namespace lp::ui {
namespace fs = std::filesystem;
namespace {
constexpr DWORD maxProfileBytes = 65536;
fs::path savedPath() {
    const auto directory = lp::defaultSettingsDirectory();
    return directory.empty() ? fs::path{} : directory / L"shortcuts.json";
}
// Validate and read through the same handle. Reopening by name after validation would follow a
// junction or replacement created in between, and could recall a cloud placeholder.
ShortcutResult readProfile(const fs::path &source, ShortcutLoad load) {
    auto opened = local::openLocalFile(source.native(), GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    if (!opened.file)
        return {{}, L"Choose a readable local shortcut file."};
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(opened.file.get(), &size) || size.QuadPart <= 0 || size.QuadPart > maxProfileBytes)
        return {{}, L"Shortcut file is empty, unreadable or over 64 KiB."};
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD received{};
    if (!ReadFile(opened.file.get(), data.data(), static_cast<DWORD>(data.size()), &received, nullptr) ||
        received != data.size())
        return {{}, L"Could not read the shortcut file."};
    return parseShortcuts(data, load);
}
// Create the settings folder one component at a time and refuse links or placeholders, as the
// resume store does, so the profile is never written through a redirected directory.
bool settingsFolder(const fs::path &directory) {
    if (!local::localDrivePath(directory.native()))
        return false;
    auto current = directory.root_path();
    constexpr DWORD reject = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE;
    for (const auto &part : directory.relative_path()) {
        if (part.empty())
            continue;
        current /= part;
        DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const auto error = GetLastError();
            if ((error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) ||
                (!CreateDirectoryW(current.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
                return false;
            attributes = GetFileAttributesW(current.c_str());
        }
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & reject))
            return false;
    }
    return true;
}
} // namespace
ShortcutResult importShortcuts(const fs::path &source) { return readProfile(source, ShortcutLoad::Strict); }
ShortcutResult loadSavedShortcuts() {
    auto path = savedPath();
    const DWORD attributes = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES && !path.empty() &&
        (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND))
        return parseShortcuts(defaultShortcuts);
    return readProfile(path, ShortcutLoad::ExistingSettings);
}
ShortcutResult saveShortcuts(ShortcutResult result) {
    if (!result.error.empty())
        return result;
    auto path = savedPath();
    if (path.empty() || !settingsFolder(path.parent_path()))
        return {{}, L"Could not create the shortcut settings folder."};
    GUID id{};
    wchar_t tag[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, tag, 40))
        return {{}, L"Could not stage the shortcut profile."};
    const auto temp = path.parent_path() / (std::wstring(tag) + L".tmp");
    HANDLE file =
        CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {{}, L"Could not write to the shortcut settings folder."};
    const auto &bytes = result.profile.json;
    DWORD written{};
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                    written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return result;
    DeleteFileW(temp.c_str());
    return {{}, L"Could not save shortcuts. The previous profile is still active."};
}
} // namespace lp::ui
