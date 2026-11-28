#include "resume_store.hpp"
#include "local_file.hpp"
#include "settings_directory.hpp"
#include <algorithm>
#include <array>
#include <bcrypt.h>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <nlohmann/json.hpp>
#include <vector>

namespace lp {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using local::Handle;
constexpr DWORD maxFileBytes = 32768;
constexpr DWORD writerLockTimeoutMs = 1200;
constexpr double maxTime = 2147483647.0;
constexpr wchar_t storeName[] = L"resume.json";
constexpr wchar_t stagingName[] = L"resume.pending";
constexpr DWORD rejectedAttributes = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE;

struct Entry {
    std::string key;
    double position;
};
struct State {
    ResumeSettings settings;
    std::vector<Entry> entries; // Oldest first, including across restarts.
};
bool validKey(const std::string &key) {
    return key.size() == 64 && std::all_of(key.begin(), key.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}
bool validTime(double value) { return std::isfinite(value) && value > 0 && value <= maxTime; }
bool usable(const State &state, std::uint64_t epoch) {
    return epoch && state.settings.enabled && state.settings.epoch == epoch;
}
bool plainFile(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    return GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
           !(info.dwFileAttributes & (rejectedAttributes | FILE_ATTRIBUTE_DIRECTORY));
}
enum class Directory { Ready, Missing, Invalid };
Directory profileDirectory(const fs::path &path, bool create) {
    if (!local::localDrivePath(path.native()))
        return Directory::Invalid;
    auto current = path.root_path();
    for (const auto &part : path.relative_path()) {
        current /= part;
        DWORD attr = GetFileAttributesW(current.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            const auto error = GetLastError();
            if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
                return Directory::Invalid;
            if (!create)
                return Directory::Missing;
            if (!CreateDirectoryW(current.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
                return Directory::Invalid;
            attr = GetFileAttributesW(current.c_str());
        }
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & rejectedAttributes))
            return Directory::Invalid;
    }
    return Directory::Ready;
}
Handle writerLock(const fs::path &directory) {
    if (profileDirectory(directory, true) != Directory::Ready)
        return {};
    // The lock file is only ever locked, never read or written, so it can be opened for overlapped
    // I/O. A blocking LockFileEx request then completes the moment the other writer releases the
    // range, and the wait is bounded without polling.
    Handle file(CreateFileW((directory / L"resume.lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL | FILE_FLAG_OVERLAPPED,
                            nullptr));
    if (!file || !plainFile(file.get()))
        return {};
    Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event)
        return {};
    OVERLAPPED request{};
    request.hEvent = event.get();
    if (LockFileEx(file.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &request))
        return file;
    if (GetLastError() != ERROR_IO_PENDING)
        return {};
    DWORD ignored{};
    if (WaitForSingleObject(event.get(), writerLockTimeoutMs) == WAIT_OBJECT_0)
        return GetOverlappedResult(file.get(), &request, &ignored, FALSE) ? std::move(file) : Handle{};
    // Withdraw the request. If it was granted while being cancelled, the lock is held and usable.
    CancelIoEx(file.get(), &request);
    if (GetOverlappedResult(file.get(), &request, &ignored, TRUE))
        return file;
    return {};
}
std::optional<State> readState(const fs::path &directory) {
    const auto dir = profileDirectory(directory, false);
    if (dir == Directory::Missing)
        return State{};
    if (dir != Directory::Ready)
        return {};
    Handle file(CreateFileW((directory / storeName).c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr));
    if (!file) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND)
            return State{};
        return {};
    }
    LARGE_INTEGER size{};
    if (!plainFile(file.get()) || !GetFileSizeEx(file.get(), &size) || size.QuadPart <= 0 ||
        size.QuadPart > maxFileBytes)
        return {};
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got{};
    if (!ReadFile(file.get(), data.data(), static_cast<DWORD>(data.size()), &got, nullptr) ||
        got != data.size())
        return {};
    try {
        auto limitDepth = [](int depth, Json::parse_event_t, Json &) {
            if (depth > 5)
                throw std::length_error("resume state nesting");
            return true;
        };
        const auto root = Json::parse(data, limitDepth, false);
        if (!root.is_object() || root.size() != 4 || !root.at("version").is_number_unsigned() ||
            root.at("version") != 1 || !root.at("enabled").is_boolean() ||
            !root.at("epoch").is_number_unsigned() || !root.at("positions").is_array() ||
            root.at("positions").size() > ResumeStore::capacity)
            return {};
        State state{{root.at("enabled").get<bool>(), root.at("epoch").get<std::uint64_t>()}, {}};
        if (!state.settings.epoch || (!state.settings.enabled && !root.at("positions").empty()))
            return {};
        for (const auto &item : root.at("positions")) {
            if (!item.is_array() || item.size() != 2 || !item[0].is_string() || !item[1].is_number())
                return {};
            auto key = item[0].get<std::string>();
            const double position = item[1].get<double>();
            if (!validKey(key) || !validTime(position) ||
                std::ranges::find(state.entries, key, &Entry::key) != state.entries.end())
                return {};
            state.entries.push_back({std::move(key), position});
        }
        return state;
    } catch (const Json::exception &) {
        return {};
    } catch (const std::length_error &) {
        return {};
    }
}
bool publishState(Handle &out, const fs::path &pending, const fs::path &target) {
    // Keep the same staging file bound to this transaction. Once published, a new reader
    // shares delete access with this handle, without having to grant write access.
    Handle renameFile(
        ReOpenFile(out.get(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0));
    out.reset();
    if (!renameFile)
        return false;
    const auto &name = target.native();
    if (name.size() >= 32768)
        return false;
    const auto nameBytes = static_cast<DWORD>(name.size() * sizeof(wchar_t));
    std::vector<std::byte> storage(sizeof(FILE_RENAME_INFO) + nameBytes);
    auto *info = reinterpret_cast<FILE_RENAME_INFO *>(storage.data());
    info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    info->RootDirectory = nullptr;
    info->FileNameLength = nameBytes;
    std::memcpy(storage.data() + offsetof(FILE_RENAME_INFO, FileName), name.c_str(),
                nameBytes + sizeof(wchar_t));
    if (SetFileInformationByHandle(renameFile.get(), FileRenameInfoEx, info,
                                   static_cast<DWORD>(storage.size())))
        return true;
    const auto error = GetLastError();
    if (error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION && error != ERROR_INVALID_PARAMETER)
        return false;
    // Retain the previous same-directory rename on volumes without extended rename support.
    renameFile.reset();
    return MoveFileExW(pending.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
bool writeState(const fs::path &directory, const State &state) {
    auto positions = Json::array();
    for (const auto &entry : state.entries)
        positions.push_back({entry.key, entry.position});
    const auto data = Json{{"version", 1},
                           {"enabled", state.settings.enabled},
                           {"epoch", state.settings.epoch},
                           {"positions", std::move(positions)}}
                          .dump();
    if (data.size() > maxFileBytes)
        return false;
    const auto pending = directory / stagingName;
    // The stable lock serializes recovery of an interrupted write. Never truncate a
    // preexisting staging file, which could be a link to an unrelated file.
    if (!DeleteFileW(pending.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
        return false;
    Handle out(CreateFileW(pending.c_str(), GENERIC_WRITE, FILE_SHARE_DELETE, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr));
    DWORD written{};
    const bool ready =
        out && WriteFile(out.get(), data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
        written == data.size() && FlushFileBuffers(out.get());
    if (ready && publishState(out, pending, directory / storeName))
        return true;
    out.reset();
    DeleteFileW(pending.c_str());
    return false;
}
std::optional<ResumeSettings> change(const fs::path &directory, std::optional<bool> enabled) {
    auto lock = writerLock(directory);
    if (!lock)
        return {};
    auto state = readState(directory);
    if (!state && enabled.value_or(false))
        return {};
    if (state && enabled && state->settings.enabled == *enabled)
        return state->settings;
    if (!state)
        state.emplace(); // Explicit erasure also repairs a damaged profile in the off state.
    std::uint64_t epoch{};
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&epoch), sizeof(epoch),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0 ||
        !epoch || epoch == state->settings.epoch)
        return {};
    state->settings = {enabled.value_or(state->settings.enabled), epoch};
    state->entries.clear();
    return writeState(directory, *state) ? std::optional(state->settings) : std::nullopt;
}
bool update(const fs::path &directory, const std::string &key, std::uint64_t epoch,
            std::optional<double> position) {
    if (!epoch || !validKey(key) || profileDirectory(directory, false) != Directory::Ready)
        return false;
    auto lock = writerLock(directory);
    if (!lock)
        return false;
    auto state = readState(directory);
    if (!state || !usable(*state, epoch))
        return false;
    auto old = std::ranges::find(state->entries, key, &Entry::key);
    if (!position && old == state->entries.end())
        return true;
    if (old != state->entries.end())
        state->entries.erase(old);
    if (position) {
        if (state->entries.size() == ResumeStore::capacity)
            state->entries.erase(state->entries.begin());
        state->entries.push_back({key, *position});
    }
    return writeState(directory, *state);
}
} // namespace

ResumeStore::ResumeStore() : ResumeStore(defaultSettingsDirectory()) {}
ResumeStore::ResumeStore(fs::path directory) : directory_(directory.lexically_normal().make_preferred()) {}
std::optional<std::string> ResumeStore::keyFor(const fs::path &media) {
    auto source = local::openLocalFile(media.native(), FILE_READ_ATTRIBUTES,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!source.file || !GetFileInformationByHandle(source.file.get(), &info))
        return {};
    // Fixed-size Windows integers keep the digest independent of filename, path and locale.
    std::array<std::uint64_t, 7> identity{};
    FILE_ID_INFO full{};
    if (GetFileInformationByHandleEx(source.file.get(), FileIdInfo, &full, sizeof(full))) {
        identity[0] = 1;
        identity[1] = full.VolumeSerialNumber;
        std::memcpy(identity.data() + 2, full.FileId.Identifier, sizeof(full.FileId.Identifier));
        if (!(identity[2] || identity[3]))
            return {};
    } else {
        identity[0] = 2;
        identity[1] = info.dwVolumeSerialNumber;
        identity[2] = (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
        if (!identity[2])
            return {};
    }
    identity[4] = (std::uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    identity[5] =
        (std::uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
    identity[6] =
        (std::uint64_t(info.ftCreationTime.dwHighDateTime) << 32) | info.ftCreationTime.dwLowDateTime;
    std::array<BYTE, 32> digest{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(identity.data()),
                   sizeof(identity), digest.data(), static_cast<ULONG>(digest.size())) < 0)
        return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string key;
    key.reserve(64);
    for (auto b : digest) {
        key.push_back(hex[b >> 4]);
        key.push_back(hex[b & 15]);
    }
    return key;
}
ResumeSettings ResumeStore::settings() const {
    auto state = readState(directory_);
    return state ? state->settings : ResumeSettings{};
}
std::optional<ResumeSettings> ResumeStore::setEnabled(bool enabled) const {
    return change(directory_, enabled);
}
std::optional<ResumeSettings> ResumeStore::clear() const { return change(directory_, std::nullopt); }
std::optional<double> ResumeStore::lookup(const std::string &key, double duration,
                                          std::uint64_t epoch) const {
    if (!epoch || !validKey(key) || !validTime(duration))
        return {};
    auto state = readState(directory_);
    if (!state || !usable(*state, epoch))
        return {};
    auto it = std::ranges::find(state->entries, key, &Entry::key);
    return it != state->entries.end() && it->position < duration ? std::optional(it->position) : std::nullopt;
}
bool ResumeStore::save(const std::string &key, double position, double duration, std::uint64_t epoch) const {
    return validTime(position) && validTime(duration) && position < duration &&
           update(directory_, key, epoch, position);
}
bool ResumeStore::erase(const std::string &key, std::uint64_t epoch) const {
    return update(directory_, key, epoch, std::nullopt);
}
} // namespace lp
