#include "navigation.hpp"
#include "local_file.hpp"
#include "share_path.hpp"

#include <process.h>
#include <windows.h>
#include <winnetwk.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <utility>

namespace lp {
namespace {
namespace fs = std::filesystem;
constexpr size_t maxVisited = 16384, maxMedia = 4096, maxNameUnits = 512 * 1024, maxAncestors = 256;
constexpr DWORD unavailableAttributes = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE |
                                        FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
constexpr auto folderLimit = L"This folder is too large for navigation. Open a smaller folder.";
constexpr auto localFolder = L"Choose a readable folder on a local drive.";

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h) : value(h) {}
    Handle(Handle &&other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
    Handle(const Handle &) = delete;
    ~Handle() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
struct Search {
    HANDLE value;
    ~Search() {
        if (value != INVALID_HANDLE_VALUE)
            FindClose(value);
    }
};

bool sameName(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size() || a.size() > 32767 || a.empty())
        return a == b;
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()),
                                TRUE) == CSTR_EQUAL;
}

struct Request {
    uint64_t id{};
    std::wstring path;
    bool isFolder{};
    std::optional<std::vector<std::wstring>> files;
};

// Hold each ancestor without delete sharing through enumeration. A directory cannot be replaced by a
// junction between validation and the Find calls, and placeholders are never opened for data.
// Windows applies share checks only to opens with read, write, execute or delete access, so the
// handle requests FILE_TRAVERSE: an attribute-only handle would not stop a rename of the directory
// itself (verified on NTFS). An ACL that denies traverse access falls back to the attribute-only pin.
bool holdDirectory(std::vector<Handle> &locks, const fs::path &directory) {
    constexpr DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
    auto raw = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES | FILE_TRAVERSE | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, flags, nullptr);
    // Fall back to the previous attribute-only pin when access is denied or an existing handle conflicts.
    if (raw == INVALID_HANDLE_VALUE &&
        (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION))
        raw = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          nullptr, OPEN_EXISTING, flags, nullptr);
    locks.emplace_back(raw);
    BY_HANDLE_FILE_INFORMATION info{};
    return raw != INVALID_HANDLE_VALUE && GetFileType(raw) == FILE_TYPE_DISK &&
           GetFileInformationByHandle(raw, &info) && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(info.dwFileAttributes & unavailableAttributes);
}

const wchar_t *holdAncestors(std::vector<Handle> &locks, const fs::path &directory, uint64_t id,
                             const std::atomic<uint64_t> &generation) {
    auto ancestor = directory.root_path();
    if (!holdDirectory(locks, ancestor))
        return localFolder;
    for (const auto &part : directory.relative_path()) {
        if (part.empty())
            continue;
        if (generation.load() != id)
            return localFolder;
        if (locks.size() >= maxAncestors)
            return L"The folder path is too deep for navigation.";
        ancestor /= part;
        if (!holdDirectory(locks, ancestor))
            return localFolder;
    }
    return nullptr;
}
// Selections usually come from one folder. Keep the ancestor pins of the most recent parent and
// reuse them for consecutive files there instead of reopening every ancestor for every file.
struct ParentPins {
    fs::path directory;
    std::vector<Handle> locks;
    bool valid = false;
    bool hold(const fs::path &parent, uint64_t id, const std::atomic<uint64_t> &generation) {
        if (!locks.empty() && directory.native().size() == parent.native().size() &&
            CompareStringOrdinal(directory.c_str(), static_cast<int>(directory.native().size()),
                                 parent.c_str(), static_cast<int>(parent.native().size()),
                                 TRUE) == CSTR_EQUAL)
            return valid;
        locks.clear();
        directory = parent;
        valid = holdAncestors(locks, parent, id, generation) == nullptr;
        return valid;
    }
};

struct ShareBudget {
    ULONGLONG remaining = 30000; // Across the entire explicit selection.
    bool timedOut = false;
};

// SMB can outlive CancelSynchronousIo (for example during name resolution). Keep at most one
// share open in flight, independent of the scanner, so Close and newer local files can proceed.
// Only the operation owns its input/result; a late completion cannot call the UI or publish a list.
class ShareProbe {
    struct Operation {
        std::wstring input, readable;

        void run() {
            if (!input.starts_with(L"\\\\")) {
                const wchar_t drive[] = {input[0], L':', 0};
                std::wstring remote(32768, L'\0');
                DWORD length = static_cast<DWORD>(remote.size());
                if (WNetGetConnectionW(drive, remote.data(), &length) != NO_ERROR)
                    return;
                remote.resize(remote.find(L'\0'));
                input = remote + input.substr(2);
            }
            if (!shareMediaPath(input))
                return;
            // Probe only the named file and the directories below its share root. The root
            // itself is not a listable filesystem entry on all SMB servers.
            size_t separator = input.find(L'\\', input.find(L'\\', 2) + 1);
            std::vector<Handle> ancestors;
            while ((separator = input.find(L'\\', separator + 1)) != input.npos) {
                if (ancestors.size() >= maxAncestors || !holdDirectory(ancestors, input.substr(0, separator)))
                    return;
            }
            // mpv owns the sole data-reading open. A held media-file oplock must not strand a
            // player thread. The renderer reports the actual data access result after selection.
            WIN32_FILE_ATTRIBUTE_DATA info{};
            if (GetFileAttributesExW(input.c_str(), GetFileExInfoStandard, &info) &&
                !(info.dwFileAttributes &
                  (unavailableAttributes | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_DIRECTORY)))
                readable = std::move(input);
        }
    };
    local::Handle thread_;

  public:
    std::optional<std::wstring> open(std::wstring input, uint64_t id, const std::atomic<uint64_t> &generation,
                                     ShareBudget &budget) {
        if (!budget.remaining || generation.load() != id)
            return {};
        const auto start = GetTickCount64();
        const auto deadline = start + std::min<ULONGLONG>(5000, budget.remaining);
        const auto account = [&] {
            budget.remaining -= std::min(budget.remaining, GetTickCount64() - start);
        };
        const auto wait = [&] {
            for (;;) {
                const auto status = WaitForSingleObject(thread_.get(), 40);
                if (status != WAIT_TIMEOUT)
                    return status == WAIT_OBJECT_0;
                if (generation.load() != id || GetTickCount64() >= deadline) {
                    // Do not join or synchronously cancel a network redirector from the scanner.
                    // The single outstanding probe owns its inputs and can publish no result by itself.
                    budget.timedOut = true;
                    account();
                    return false;
                }
            }
        };
        if (thread_ && !wait())
            return {};
        auto operation = std::make_shared<Operation>(Operation{std::move(input), {}});
        auto owner = std::make_unique<std::shared_ptr<Operation>>(operation);
        thread_ = local::Handle(reinterpret_cast<HANDLE>(_beginthreadex(
            nullptr, 0,
            [](void *data) -> unsigned {
                std::unique_ptr<std::shared_ptr<Operation>> work(
                    static_cast<std::shared_ptr<Operation> *>(data));
                try {
                    (*work)->run();
                } catch (const std::exception &) {
                    // Unavailable, including allocation failures, is a normal selection failure.
                }
                return 0;
            },
            owner.get(), 0, nullptr)));
        if (!thread_)
            return {};
        owner.release();
        if (!wait())
            return {};
        account();
        if (operation->readable.empty() || generation.load() != id)
            return {};
        return std::move(operation->readable);
    }
};

std::optional<std::wstring> selectedFile(std::wstring input, uint64_t id,
                                         const std::atomic<uint64_t> &generation, ParentPins &pins,
                                         ShareProbe &shares, ShareBudget &budget, bool &shareSelected) {
    std::replace(input.begin(), input.end(), L'/', L'\\');
    if (input.size() > 32767 || !selectedMediaName(fs::path(input).filename().native()))
        return {};
    if (input.starts_with(L"\\\\")) {
        if (!shareMediaPath(input))
            return {};
        shareSelected = true;
        return shares.open(std::move(input), id, generation, budget);
    }
    if (!local::drivePath(input))
        return {};
    const auto type = GetDriveTypeW(input.substr(0, 3).c_str());
    if (type == DRIVE_REMOTE) {
        shareSelected = true;
        return shares.open(std::move(input), id, generation, budget);
    }
    if (!local::localDriveType(type))
        return {};
    const auto path = fs::path(input).lexically_normal();
    if (!pins.hold(path.parent_path(), id, generation))
        return {};
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (unavailableAttributes | FILE_ATTRIBUTE_DIRECTORY)))
        return {};
    auto opened = local::openLocalFile(path.native(), GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    if (!opened.file || !selectedMediaName(fs::path(opened.path).filename().native()))
        return {};
    return std::move(opened.path);
}
bool withinPlaylistBounds(const std::vector<std::wstring> &paths) {
    if (paths.size() > maxPlaylistEntries)
        return false;
    size_t units = 0;
    for (const auto &path : paths) {
        if (path.size() > maxPlaylistPathUnits - units)
            return false;
        units += path.size();
    }
    return true;
}
FolderListing scanSelection(const Request &request, const std::atomic<uint64_t> &generation,
                            ShareProbe &shares) {
    FolderListing result;
    result.requestId = request.id;
    size_t units = 0;
    ParentPins pins;
    ShareBudget budget;
    bool shareSelected = false;
    for (const auto &file : *request.files) {
        if (generation.load() != request.id)
            return result;
        auto path = selectedFile(file, request.id, generation, pins, shares, budget, shareSelected);
        if (!path) {
            ++result.omitted;
            continue;
        }
        if (path->size() > maxPlaylistPathUnits - units) {
            result.names.clear();
            result.paths.clear();
            result.error = L"The selected paths are too long for one playlist.";
            return result;
        }
        units += path->size();
        result.names.push_back(fs::path(*path).filename().native());
        result.paths.push_back(std::move(*path));
    }
    if (!result.names.empty())
        result.current = 0;
    else if (budget.timedOut)
        result.error = L"The network share did not respond. Check the connection and try again.";
    else if (shareSelected)
        result.error =
            L"Could not read the selected network file. Check the share and your access in Windows.";
    else
        result.error = L"No readable, supported media in the selection.";
    return result;
}

FolderListing scan(const Request &request, const std::atomic<uint64_t> &generation) {
    FolderListing result;
    result.requestId = request.id;
    const auto fail = [&](const wchar_t *error) {
        FolderListing failed;
        failed.requestId = request.id;
        failed.error = error;
        return failed;
    };
    auto input = request.path;
    if (input.starts_with(L"\\\\?\\"))
        input.erase(0, 4);
    std::replace(input.begin(), input.end(), L'/', L'\\');
    if (input.size() < 3 || input.size() > 32767 ||
        !((input[0] >= L'A' && input[0] <= L'Z') || (input[0] >= L'a' && input[0] <= L'z')) ||
        input[1] != L':' || input[2] != L'\\' || input.find(L':', 2) != input.npos ||
        input.find(L'\0') != input.npos)
        return fail(localFolder);
    auto path = fs::path(input).lexically_normal();
    const auto directory = request.isFolder ? path : path.parent_path();
    const auto anchor = request.isFolder ? std::wstring{} : path.filename().native();
    const auto root = directory.root_path();
    const UINT type = GetDriveTypeW(root.c_str());
    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_CDROM && type != DRIVE_RAMDISK)
        return fail(localFolder);
    std::vector<Handle> locks;
    if (auto error = holdAncestors(locks, directory, request.id, generation))
        return fail(error);
    result.directory = directory.native();
    WIN32_FIND_DATAW item{};
    // The 8.3 alias (cAlternateFileName) is still required for anchor matching, so the info level
    // stays standard. Large fetch reduces round trips on big folders and removable media.
    Search search{FindFirstFileExW((directory / L"*").c_str(), FindExInfoStandard, &item,
                                   FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH)};
    if (search.value == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? fail(L"No supported media in this folder.")
                                                      : fail(localFolder);
    std::wstring alias;
    size_t visited = 0, nameUnits = 0;
    do {
        if (generation.load() != request.id)
            return result;
        const std::wstring_view name(item.cFileName);
        if (name == L"." || name == L"..")
            continue;
        if (++visited > maxVisited)
            return fail(folderLimit);
        if ((item.dwFileAttributes &
             (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE | unavailableAttributes)) ||
            !navigationMediaName(name))
            continue;
        nameUnits += name.size();
        if (result.names.size() >= maxMedia || nameUnits > maxNameUnits)
            return fail(folderLimit);
        result.names.emplace_back(name);
        if (!anchor.empty() && item.cAlternateFileName[0] && sameName(anchor, item.cAlternateFileName))
            alias = name;
    } while (FindNextFileW(search.value, &item));
    if (GetLastError() != ERROR_NO_MORE_FILES)
        return fail(L"Could not finish reading this folder.");
    if (result.names.empty())
        return fail(L"No supported media in this folder.");
    if (generation.load() != request.id)
        return result;
    std::sort(result.names.begin(), result.names.end(), naturalNameLess);
    result.current = request.isFolder ? std::optional<size_t>{0} : result.indexOf(anchor);
    if (!result.current && !alias.empty())
        result.current = result.indexOf(alias);
    return result;
}
} // namespace

std::optional<size_t> FolderListing::indexOf(std::wstring_view name) const {
    std::optional<size_t> folded;
    bool ambiguous = false;
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == name)
            return i;
        if (sameName(names[i], name)) {
            ambiguous = folded.has_value();
            folded = i;
        }
    }
    return ambiguous ? std::nullopt : folded;
}
std::wstring FolderListing::pathAt(size_t index) const {
    if (!paths.empty())
        return index < paths.size() ? paths[index] : std::wstring{};
    return index < names.size() ? (fs::path(directory) / names[index]).native() : std::wstring{};
}
std::optional<size_t> FolderListing::neighbor(int direction, std::optional<size_t> pending) const {
    const auto at = pending ? pending : current;
    if (!at || *at >= names.size())
        return {};
    if (direction == -1 && *at > 0)
        return *at - 1;
    if (direction == 1 && *at + 1 < names.size())
        return *at + 1;
    return {};
}

struct FolderScanner::Impl {
    std::function<void()> onReady;
    std::mutex mutex;
    std::condition_variable changed;
    std::atomic<uint64_t> generation{};
    std::optional<Request> pending;
    std::optional<FolderListing> ready;
    Handle thread{INVALID_HANDLE_VALUE};
    bool closing = false;

    explicit Impl(std::function<void()> callback) : onReady(std::move(callback)) {}
    uint64_t submit(Request request, const wchar_t *failure = nullptr) {
        std::lock_guard lock(mutex);
        request.id = invalidate();
        const auto id = request.id;
        if (!failure && thread.value != INVALID_HANDLE_VALUE) {
            pending = std::move(request);
            changed.notify_one();
        } else {
            ready.emplace();
            ready->requestId = id;
            ready->error = failure ? failure : L"File navigation is unavailable.";
            onReady();
        }
        return id;
    }
    void run() noexcept {
        ShareProbe shares;
        for (;;) {
            try {
                Request work;
                {
                    std::unique_lock lock(mutex);
                    changed.wait(lock, [&] { return closing || pending.has_value(); });
                    if (closing)
                        return;
                    work = std::move(*pending);
                    pending.reset();
                }
                FolderListing listed;
                try {
                    listed = work.files ? scanSelection(work, generation, shares) : scan(work, generation);
                } catch (const std::exception &) {
                    listed = {};
                    listed.requestId = work.id;
                    listed.error =
                        work.files ? L"Could not open the selection." : L"Could not list this folder.";
                }
                std::lock_guard lock(mutex);
                if (!closing && generation.load() == work.id) {
                    ready.emplace(std::move(listed));
                    onReady();
                }
            } catch (...) {
                // Allocation failure while publishing. Drop this result; the next request retries.
            }
        }
    }
    uint64_t invalidate() {
        const auto id = ++generation;
        pending.reset();
        ready.reset();
        if (thread.value != INVALID_HANDLE_VALUE)
            CancelSynchronousIo(thread.value);
        return id;
    }
};

FolderScanner::FolderScanner(std::function<void()> onReady)
    : impl_(std::make_shared<Impl>(std::move(onReady))) {
    // The worker retains its own state so closing the UI never waits for removable-drive I/O.
    auto owner = std::make_unique<std::shared_ptr<Impl>>(impl_);
    const auto handle = _beginthreadex(
        nullptr, 0,
        [](void *arg) -> unsigned {
            std::unique_ptr<std::shared_ptr<Impl>> owner(static_cast<std::shared_ptr<Impl> *>(arg));
            (*owner)->run();
            return 0;
        },
        owner.get(), 0, nullptr);
    if (handle) {
        impl_->thread.value = reinterpret_cast<HANDLE>(handle);
        owner.release();
    }
}
FolderScanner::~FolderScanner() {
    std::lock_guard lock(impl_->mutex);
    impl_->closing = true;
    impl_->invalidate();
    impl_->changed.notify_one();
}
uint64_t FolderScanner::request(std::wstring path, bool isFolder) {
    return impl_->submit({0, std::move(path), isFolder, {}});
}
uint64_t FolderScanner::requestFiles(std::vector<std::wstring> paths) {
    if (!withinPlaylistBounds(paths))
        return impl_->submit({}, L"The selection exceeds the playlist limit.");
    return impl_->submit({0, {}, false, std::move(paths)});
}
uint64_t FolderScanner::requestFile(std::wstring path) {
    std::vector<std::wstring> files;
    files.push_back(std::move(path));
    return requestFiles(std::move(files));
}
void FolderScanner::cancel() {
    std::lock_guard lock(impl_->mutex);
    impl_->invalidate();
}
std::optional<FolderListing> FolderScanner::take() {
    std::lock_guard lock(impl_->mutex);
    return std::exchange(impl_->ready, std::nullopt);
}
} // namespace lp
