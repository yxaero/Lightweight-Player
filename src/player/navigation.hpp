#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lp {
inline constexpr size_t maxPlaylistEntries = 4096, maxPlaylistPathUnits = 512 * 1024;
inline constexpr wchar_t mediaDialogFilter[] =
    L"Video and audio\0*.mp4;*.mkv;*.mov;*.mxf;*.avi;*.webm;*.m4v;*.mts;*.m2ts;*.ts;*.wmv;*.mpg;*.mpeg;"
    L"*.mp3;*.m4a;*.wav;*.flac;*.aac;*.ogg;*.opus\0All files\0*.*\0\0";

bool navigationMediaName(std::wstring_view name);
bool selectedMediaName(std::wstring_view name);
bool naturalNameLess(std::wstring_view a, std::wstring_view b);

struct FolderListing {
    uint64_t requestId{};
    std::wstring directory, error;
    std::vector<std::wstring> names;
    std::vector<std::wstring> paths; // An explicit selection can span directories.
    std::optional<size_t> current;
    size_t omitted{};
    std::optional<size_t> indexOf(std::wstring_view name) const;
    std::wstring pathAt(size_t index) const;
    std::optional<size_t> neighbor(int direction, std::optional<size_t> pending = {}) const;
};

class FolderScanner {
  public:
    // The completion callback posts a notification to its owner. The owner drains take() on its own thread.
    explicit FolderScanner(std::function<void()> onReady);
    ~FolderScanner();
    FolderScanner(const FolderScanner &) = delete;
    FolderScanner &operator=(const FolderScanner &) = delete;
    uint64_t request(std::wstring path, bool isFolder);
    uint64_t requestFiles(std::vector<std::wstring> paths);
    uint64_t requestFile(std::wstring path);
    void cancel();
    std::optional<FolderListing> take();

  private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
} // namespace lp
