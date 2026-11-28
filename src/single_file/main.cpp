#include "single_file_payload.hpp"

#include <windows.h>

#include <bcrypt.h>
#include <compressapi.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;
namespace package = lp::single_file;

constexpr ULONG maxPayloadBytes = 256 * 1024 * 1024;
struct Payload {
    WORD resource;
    ULONG bytes;
    const char *sha;
};
static_assert(package::playerSize > 0 && package::playerSize <= maxPayloadBytes);
static_assert(package::runtimeSize > 0 && package::runtimeSize <= maxPayloadBytes);
constexpr Payload player{101, static_cast<ULONG>(package::playerSize), package::playerSha256};
constexpr Payload runtime{102, static_cast<ULONG>(package::runtimeSize), package::runtimeSha256};

struct Failure {
    const wchar_t *message;
};
void require(bool ok, const wchar_t *message) {
    if (!ok)
        throw Failure{message};
}

struct Close {
    void operator()(void *value) const { CloseHandle(value); }
};
using Handle = std::unique_ptr<void, Close>;
Handle handle(HANDLE value) { return Handle(value == INVALID_HANDLE_VALUE ? nullptr : value); }
struct Unmap {
    void operator()(void *value) const { UnmapViewOfFile(value); }
};
using View = std::unique_ptr<void, Unmap>;

bool regular(HANDLE value, bool directory) {
    BY_HANDLE_FILE_INFORMATION info{};
    return GetFileType(value) == FILE_TYPE_DISK && GetFileInformationByHandle(value, &info) &&
           !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory;
}

fs::path localAppData() {
    std::array<wchar_t, 32768> buffer{};
    const DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), buffer.size());
    require(count && count < buffer.size(), L"Windows could not locate your local application data folder.");
    fs::path path(std::wstring(buffer.data(), count));
    require(path.is_absolute() && path.root_name().native().size() == 2 &&
                GetDriveTypeW(path.root_path().c_str()) == DRIVE_FIXED &&
                std::none_of(path.begin(), path.end(), [](const auto &part) { return part == L".."; }),
            L"The local application data folder must be on a local fixed drive.");
    return path;
}

// Holding each package directory without delete sharing keeps its path stable during publication and launch.
Handle directory(const fs::path &path, bool create) {
    if (create && !CreateDirectoryW(path.c_str(), nullptr))
        require(GetLastError() == ERROR_ALREADY_EXISTS, L"Windows could not create the player cache.");
    auto dir = handle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    require(dir && regular(dir.get(), true),
            L"Windows could not open a regular local player cache directory.");
    return dir;
}

Handle lockCache(const fs::path &path) {
    auto file = handle(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                   FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OVERLAPPED, nullptr));
    require(file && regular(file.get(), false), L"The player cache could not be locked.");
    auto event = handle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    require(static_cast<bool>(event), L"Windows could not prepare the player cache lock.");
    OVERLAPPED op{};
    op.hEvent = event.get();
    if (!LockFileEx(file.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &op)) {
        require(GetLastError() == ERROR_IO_PENDING, L"Windows could not lock the player cache.");
        DWORD transferred{};
        if (WaitForSingleObject(event.get(), 60000) != WAIT_OBJECT_0) {
            CancelIoEx(file.get(), &op);
            GetOverlappedResult(file.get(), &op, &transferred, TRUE);
            throw Failure{L"Another launch is still preparing the player. Try opening it again."};
        }
        require(GetOverlappedResult(file.get(), &op, &transferred, FALSE),
                L"Windows could not lock the player cache.");
    }
    return file; // Closing this handle also releases its byte-range lock, including after interruption.
}

bool matches(void *bytes, const Payload &part) {
    std::array<UCHAR, 32> digest{};
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<PUCHAR>(bytes), part.bytes,
                       digest.data(), digest.size()) >= 0,
            L"Windows could not verify the player files.");
    constexpr char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < digest.size(); ++i) {
        if (part.sha[2 * i] != hex[digest[i] >> 4] || part.sha[2 * i + 1] != hex[digest[i] & 15])
            return false;
    }
    return true;
}

Handle verified(const fs::path &path, const Payload &part) {
    auto file = handle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) {
        require(GetLastError() == ERROR_FILE_NOT_FOUND, L"Windows could not open a cached player file.");
        return {};
    }
    require(regular(file.get(), false), L"A player cache entry is not a regular file.");
    LARGE_INTEGER size{};
    require(GetFileSizeEx(file.get(), &size), L"Windows could not inspect the cached player files.");
    if (size.QuadPart != part.bytes)
        return {};
    auto mapping = handle(CreateFileMappingW(file.get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    View bytes(mapping ? MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, part.bytes) : nullptr);
    require(static_cast<bool>(bytes), L"Windows could not read a cached player file.");
    if (!matches(bytes.get(), part))
        return {};
    return file;
}

void unpack(const fs::path &temporary, const Payload &part) {
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(part.resource), RT_RCDATA);
    const auto compressedBytes = resource ? SizeofResource(nullptr, resource) : 0u;
    auto loaded = resource ? LoadResource(nullptr, resource) : nullptr;
    auto compressed = loaded ? LockResource(loaded) : nullptr;
    require(compressed && compressedBytes && compressedBytes <= maxPayloadBytes,
            L"This copy of the single-file player is incomplete.");

    auto output = handle(CreateFileW(temporary.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
    require(static_cast<bool>(output), L"Windows could not stage a player file in the local cache.");
    auto mapping = handle(CreateFileMappingW(output.get(), nullptr, PAGE_READWRITE, 0, part.bytes, nullptr));
    View bytes(mapping ? MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, part.bytes) : nullptr);
    require(static_cast<bool>(bytes), L"Windows could not reserve enough space to unpack the player.");
    DECOMPRESSOR_HANDLE decoder{};
    require(CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decoder),
            L"The Windows decompression service is unavailable.");
    SIZE_T actual{};
    const bool ok = Decompress(decoder, compressed, compressedBytes, bytes.get(), part.bytes, &actual);
    CloseDecompressor(decoder);
    require(ok && actual == part.bytes && matches(bytes.get(), part),
            L"The embedded player failed its integrity check.");
    require(FlushViewOfFile(bytes.get(), part.bytes) && FlushFileBuffers(output.get()),
            L"Windows could not finish writing the player cache.");
}

void removeStage(const fs::path &temporary) {
    if (!DeleteFileW(temporary.c_str()))
        require(GetLastError() == ERROR_FILE_NOT_FOUND,
                L"Windows could not clear an interrupted player extraction.");
}

Handle prepare(const fs::path &path, const Payload &part) {
    fs::path temporary(path);
    temporary += L".partial";
    removeStage(temporary);
    if (auto existing = verified(path, part))
        return existing;
    try {
        unpack(temporary, part);
        require(
            MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
            L"Windows could not activate a verified player file.");
    } catch (...) {
        DeleteFileW(temporary.c_str());
        throw;
    }
    auto file = verified(path, part);
    require(static_cast<bool>(file), L"The cached player file did not pass verification.");
    return file;
}

std::wstring tag(const char *hash) { return {hash, hash + 16}; }

void checkContents(const fs::path &path, std::initializer_list<std::wstring_view> names) {
    for (const auto &entry : fs::directory_iterator(path)) {
        const auto name = entry.path().filename().wstring();
        require(std::find(names.begin(), names.end(), name) != names.end(),
                L"The versioned player cache contains unexpected files. Move that cache folder aside and "
                L"reopen the player.");
    }
}

// Windows surrounds arguments in quotes. Backslashes require doubling only before a quote or the closing
// delimiter.
void appendArgument(std::wstring &command, std::wstring_view argument) {
    command.push_back(L'"');
    size_t slashes = 0;
    for (wchar_t ch : argument) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        command.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        command.push_back(ch);
        slashes = 0;
    }
    command.append(slashes * 2, L'\\');
    command.push_back(L'"');
}

std::wstring playerCommand(const fs::path &executable) {
    int count{};
    const auto freeArgs = [](wchar_t **args) { LocalFree(args); };
    std::unique_ptr<wchar_t *, decltype(freeArgs)> args(CommandLineToArgvW(GetCommandLineW(), &count),
                                                        freeArgs);
    require(args && count > 0, L"Windows could not read the player arguments.");
    std::wstring command;
    appendArgument(command, executable.native());
    for (int i = 1; i < count; ++i) {
        std::wstring_view argument(args.get()[i]);
        std::wstring absolute;
        if (!argument.empty() && argument != L"--help" && argument != L"--version" &&
            fs::path(argument).is_relative()) {
            absolute = fs::absolute(fs::path(argument)).native();
            argument = absolute;
        }
        command.push_back(L' ');
        appendArgument(command, argument);
        require(command.size() < 32767, L"The selected media paths exceed the Windows command-line limit.");
    }
    return command;
}

void run(int show) {
    require(SetDllDirectoryW(L""), L"Windows could not prepare the playback environment.");
    const auto local = localAppData();
    const auto base = local / L"LightweightPlayer";
    const auto packages = base / L"SingleFile";
    const auto version = packages / (tag(player.sha) + L"-" + tag(runtime.sha));
    const auto runtimeDir = version / L"runtime";
    auto localPin = directory(local, false), basePin = directory(base, true),
         packagesPin = directory(packages, true);
    auto versionPin = directory(version, true);
    auto lock = lockCache(version / L"prepare.lock");
    auto runtimePin = directory(runtimeDir, true);
    const auto executable = version / L"Lightweight Player.exe";
    auto app = prepare(executable, player);
    auto media = prepare(runtimeDir / L"mpv.exe", runtime);
    checkContents(version, {L"Lightweight Player.exe", L"runtime", L"prepare.lock"});
    checkContents(runtimeDir, {L"mpv.exe"});

    std::wstring args = playerCommand(executable);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = static_cast<WORD>(show);
    PROCESS_INFORMATION child{};
    require(CreateProcessW(executable.c_str(), args.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                           &startup, &child),
            L"Windows could not start the verified player.");
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int show) {
    const wchar_t *error = L"Windows could not prepare the single-file player.";
    try {
        run(show);
        return 0;
    } catch (const Failure &failure) {
        error = failure.message;
    } catch (...) {
        // Allocation or path construction failed before launch.
    }
    MessageBoxW(nullptr, error, L"Lightweight Player", MB_OK | MB_ICONERROR);
    return 1;
}
