#pragma once

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace lp {
struct DirectUrlLimits {
    uint64_t bytes = 64 * 1024 * 1024;
    std::chrono::milliseconds time{30000};
};

bool validDirectUrl(std::wstring_view url);
bool validRtmpUrl(std::wstring_view url);
bool selfContainedDirectMp4(HANDLE file, const std::function<bool()> &cancelled);
bool strongDirectUrlEtag(std::wstring_view value);
bool matchesDirectUrlRange(std::wstring_view value, uint64_t offset, uint64_t total);

class DirectUrlFile {
  public:
    ~DirectUrlFile();
    DirectUrlFile(const DirectUrlFile &) = delete;
    DirectUrlFile &operator=(const DirectUrlFile &) = delete;
    const std::filesystem::path &path() const { return path_; }

  private:
    friend struct DirectUrlWriter;
    DirectUrlFile(std::filesystem::path path, HANDLE file) : path_(std::move(path)), file_(file) {}
    std::filesystem::path path_;
    HANDLE file_;
};

struct DirectUrlResult {
    std::shared_ptr<const DirectUrlFile> file;
    std::wstring error;
};

struct DirectUrlPreview {
    std::shared_ptr<const DirectUrlFile> file;
    double duration{}, lastFrame{}, totalDuration{};
};

class DirectUrlFetch {
  public:
    explicit DirectUrlFetch(std::wstring url, DirectUrlLimits limits = {}, bool earlyPlayback = false);
    ~DirectUrlFetch();
    DirectUrlFetch(const DirectUrlFetch &) = delete;
    DirectUrlFetch &operator=(const DirectUrlFetch &) = delete;
    HANDLE event() const;
    HANDLE recoveryEvent() const;
    HANDLE previewEvent() const;
    DirectUrlPreview takePreview();
    void cancel() noexcept;
    DirectUrlResult take();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace lp
