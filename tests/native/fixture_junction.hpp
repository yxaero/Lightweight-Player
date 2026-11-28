#pragma once

#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace lp::test {
// Mount-point junctions on NTFS can be created without the symbolic-link privilege.
inline void createFixtureJunction(const std::filesystem::path &link, const std::filesystem::path &target) {
    namespace fs = std::filesystem;
    auto require = [](bool ok, const char *why) {
        if (!ok)
            throw std::runtime_error(why);
    };
    require(link.parent_path() == target.parent_path() && fs::is_directory(target) &&
                fs::create_directory(link),
            "junction fixture must point to a sibling synthetic directory");
    struct MountPointData {
        DWORD tag;
        WORD bytes, reserved, substituteOffset, substituteBytes, printOffset, printBytes;
        WCHAR names[MAXIMUM_REPARSE_DATA_BUFFER_SIZE / sizeof(WCHAR)];
    } data{};
    static_assert(offsetof(MountPointData, names) == 16);
    const auto &print = target.native();
    const auto substitute = L"\\??\\" + print;
    std::wstring names = substitute + L'\0' + print + L'\0';
    const auto bytes = static_cast<DWORD>(offsetof(MountPointData, names) + names.size() * sizeof(WCHAR));
    require(bytes <= MAXIMUM_REPARSE_DATA_BUFFER_SIZE, "junction fixture target too long");
    data.tag = IO_REPARSE_TAG_MOUNT_POINT;
    data.bytes = static_cast<WORD>(bytes - 8);
    data.substituteBytes = static_cast<WORD>(substitute.size() * sizeof(WCHAR));
    data.printOffset = static_cast<WORD>(data.substituteBytes + sizeof(WCHAR));
    data.printBytes = static_cast<WORD>(print.size() * sizeof(WCHAR));
    std::copy(names.begin(), names.end(), data.names);
    const auto dir = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    require(dir != INVALID_HANDLE_VALUE, "cannot open synthetic junction directory");
    DWORD written{};
    const auto ok =
        DeviceIoControl(dir, FSCTL_SET_REPARSE_POINT, &data, bytes, nullptr, 0, &written, nullptr);
    CloseHandle(dir);
    require(ok, "cannot create local junction fixture");
}
} // namespace lp::test
