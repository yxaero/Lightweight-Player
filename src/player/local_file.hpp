#pragma once

#include <windows.h>

#include "subtitle_language.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace lp::local {
class Handle {
  public:
    Handle() = default;
    explicit Handle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    ~Handle() { reset(); }
    Handle(Handle &&other) noexcept : h_(std::exchange(other.h_, nullptr)) {}
    Handle &operator=(Handle &&other) noexcept {
        if (this != &other) {
            reset();
            h_ = std::exchange(other.h_, nullptr);
        }
        return *this;
    }
    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
    void reset() {
        if (h_)
            CloseHandle(std::exchange(h_, nullptr));
    }

  private:
    HANDLE h_{};
};

inline bool drivePath(std::wstring_view path) {
    return path.size() >= 3 &&
           ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
           path[1] == L':' && path[2] == L'\\' && path.find(L':', 2) == path.npos &&
           path.find(L'\0') == path.npos;
}
inline bool localDriveType(UINT type) {
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_CDROM || type == DRIVE_RAMDISK;
}
inline bool localDrivePath(const std::wstring &path) {
    return drivePath(path) && localDriveType(GetDriveTypeW(path.substr(0, 3).c_str()));
}

struct OpenLocalFile {
    std::wstring path;
    Handle file;
};

// Check each ancestor before descending. A junction or cloud placeholder can trigger
// remote I/O even when a path starts with a local drive letter.
inline OpenLocalFile openLocalFile(std::wstring path, DWORD access, DWORD share) {
    if (path.starts_with(L"\\\\?\\"))
        path.erase(0, 4);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (!localDrivePath(path))
        return {};
    path = std::filesystem::path(path).lexically_normal().native();
    const DWORD rejectAttributes =
        FILE_ATTRIBUTE_REPARSE_POINT | ((access & GENERIC_READ) ? FILE_ATTRIBUTE_OFFLINE : 0u);
    size_t separator = 2;
    do {
        separator = path.find(L'\\', separator + 1);
        const DWORD attrs = GetFileAttributesW(path.substr(0, separator).c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & rejectAttributes))
            return {};
    } while (separator != path.npos);
    Handle file(CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || GetFileType(file.get()) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(file.get(), &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return {};
    std::wstring resolved(32768, L' ');
    const DWORD n = GetFinalPathNameByHandleW(file.get(), resolved.data(),
                                              static_cast<DWORD>(resolved.size()), FILE_NAME_NORMALIZED);
    if (!n || n >= resolved.size() || !resolved.starts_with(L"\\\\?\\"))
        return {};
    resolved.resize(n);
    resolved.erase(0, 4);
    if (!localDrivePath(resolved))
        return {};
    return {std::move(resolved), std::move(file)};
}

inline std::wstring localFile(std::wstring path) {
    return openLocalFile(std::move(path), FILE_READ_ATTRIBUTES,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
        .path;
}

inline constexpr DWORD subtitleByteLimit = 4 * 1024 * 1024;

inline OpenLocalFile openBoundedSubtitle(const std::wstring &candidate, DWORD &bytes) {
    auto opened = openLocalFile(candidate, GENERIC_READ, FILE_SHARE_READ);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!opened.file || _wcsicmp(opened.path.c_str(), candidate.c_str()) != 0 ||
        !GetFileInformationByHandle(opened.file.get(), &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_OFFLINE) || info.nFileSizeHigh != 0 ||
        info.nFileSizeLow == 0 || info.nFileSizeLow > subtitleByteLimit)
        return {};
    bytes = info.nFileSizeLow;
    return opened;
}
// Only exact sibling names of an already resolved video may be opened automatically: with a preferred
// language, "<video>.<code>.srt" for its validated codes first, then "<video>.srt". The folder is never
// listed. `preferredMatch` reports whether a language-named sidecar was chosen.
inline OpenLocalFile openSubtitleSidecar(const std::wstring &resolvedVideo, std::wstring_view preferred = {},
                                         bool *preferredMatch = nullptr) {
    if (preferredMatch)
        *preferredMatch = false;
    // Reject non-DOS paths before any filesystem access, including device and UNC names.
    if (!localDrivePath(resolvedVideo))
        return {};
    auto stem = std::filesystem::path(resolvedVideo);
    stem.replace_extension();
    const auto names = subtitles::sidecarNames(stem.native(), preferred);
    for (size_t i = 0; i < names.size(); ++i) {
        if (_wcsicmp(names[i].c_str(), resolvedVideo.c_str()) == 0)
            continue;
        DWORD bytes{};
        if (auto opened = openBoundedSubtitle(names[i], bytes); opened.file) {
            if (preferredMatch)
                *preferredMatch = i + 1 < names.size();
            return opened;
        }
    }
    return {};
}

enum class SubtitleFormat { Srt, Vtt, SubStation };
// Recognize the small text envelopes before mpv's general-purpose demuxer sees the path.
// The pinned subtitle reader handles real cue decoding, text layout and authored styles.
inline bool manualSubtitleText(std::string &data, SubtitleFormat format) {
    std::string_view text = data;
    if (text.starts_with("\xef\xbb\xbf"))
        text.remove_prefix(3);
    else if (text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff")) {
        if (format == SubtitleFormat::Vtt || data.size() % 2)
            return false;
        const bool little = static_cast<unsigned char>(data[0]) == 0xff;
        size_t count = 0;
        for (size_t i = 2; i < data.size(); i += 2) {
            const auto low = static_cast<unsigned char>(data[i + !little]);
            const auto high = static_cast<unsigned char>(data[i + little]);
            // All syntax markers are ASCII. Preserve non-ASCII text in the file sent to mpv.
            data[count++] = high || low >= 128 ? static_cast<char>(0x80) : static_cast<char>(low);
        }
        text = std::string_view(data).substr(0, count);
    }
    if (text.find('\0') != text.npos ||
        (format == SubtitleFormat::Vtt && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                                               static_cast<int>(text.size()), nullptr, 0)))
        return false;
    auto trimmed = [](std::string_view value) {
        const auto first = value.find_first_not_of(" \t");
        return first == value.npos ? std::string_view{}
                                   : value.substr(first, value.find_last_not_of(" \t") - first + 1);
    };
    const auto timestamp = [](std::string_view value) {
        return !value.empty() && value.front() >= '0' && value.front() <= '9' &&
               value.find(':') != value.npos;
    };
    const auto prefix = [](std::string_view line, std::string_view marker) {
        return line.size() >= marker.size() && _strnicmp(line.data(), marker.data(), marker.size()) == 0;
    };
    bool first = true, script = false, events = false;
    while (!text.empty()) {
        const auto eol = text.find_first_of("\r\n");
        const auto line = trimmed(text.substr(0, eol));
        text = eol == text.npos ? std::string_view{} : text.substr(eol + 1);
        if (first && format == SubtitleFormat::Vtt && line != "WEBVTT" && !line.starts_with("WEBVTT ") &&
            !line.starts_with("WEBVTT\t"))
            return false;
        first = false;
        if (format == SubtitleFormat::SubStation) {
            if (!script && !line.empty() && !line.starts_with(';') &&
                !(line.size() == 13 && prefix(line, "[Script Info]")))
                return false;
            if (line.starts_with('[')) {
                script |= line.size() == 13 && prefix(line, "[Script Info]");
                events = line.size() == 8 && prefix(line, "[Events]");
            } else if (script && events && prefix(line, "Dialogue:") &&
                       std::count(line.begin(), line.end(), ',') >= 9)
                return true;
        } else {
            const auto arrow = line.find("-->");
            if (arrow != line.npos && timestamp(trimmed(line.substr(0, arrow))) &&
                timestamp(trimmed(line.substr(arrow + 3))))
                return true;
            if (format == SubtitleFormat::Srt && line.find_first_not_of("0123456789") != line.npos)
                return false;
        }
    }
    return false;
}
inline OpenLocalFile openManualSubtitle(const std::wstring &path) {
    if (path.size() >= 32768 || !localDrivePath(path))
        return {};
    const auto candidate = std::filesystem::path(path).lexically_normal();
    const auto ext = candidate.extension();
    SubtitleFormat format;
    if (_wcsicmp(ext.c_str(), L".srt") == 0)
        format = SubtitleFormat::Srt;
    else if (_wcsicmp(ext.c_str(), L".vtt") == 0)
        format = SubtitleFormat::Vtt;
    else if (_wcsicmp(ext.c_str(), L".ass") == 0 || _wcsicmp(ext.c_str(), L".ssa") == 0)
        format = SubtitleFormat::SubStation;
    else
        return {};
    DWORD bytes{}, received{};
    auto opened = openBoundedSubtitle(candidate.native(), bytes);
    if (!opened.file)
        return {};
    std::string data(bytes, '\0');
    if (!ReadFile(opened.file.get(), data.data(), bytes, &received, nullptr) || received != bytes ||
        !manualSubtitleText(data, format) || !SetFilePointerEx(opened.file.get(), {}, nullptr, FILE_BEGIN))
        return {};
    return opened;
}
} // namespace lp::local
