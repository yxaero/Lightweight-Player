#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace lp {
struct ResumeSettings {
    bool enabled{};
    std::uint64_t epoch{};
};

// All operations are synchronous and belong on the playback/settings worker.
// A source retains the epoch at which remembering was enabled for that session.
class ResumeStore {
  public:
    ResumeStore();
    explicit ResumeStore(std::filesystem::path directory);
    static constexpr size_t capacity = 128;
    static std::optional<std::string> keyFor(const std::filesystem::path &media);
    ResumeSettings settings() const;
    std::optional<ResumeSettings> setEnabled(bool enabled) const;
    std::optional<ResumeSettings> clear() const;
    std::optional<double> lookup(const std::string &key, double duration, std::uint64_t epoch) const;
    bool save(const std::string &key, double position, double duration, std::uint64_t epoch) const;
    bool erase(const std::string &key, std::uint64_t epoch) const;

  private:
    std::filesystem::path directory_;
};
} // namespace lp
