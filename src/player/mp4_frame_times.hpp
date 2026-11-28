#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace lp {
// Coding format of an H.264 video track, from the optional chroma and bit-depth fields of its
// AVCDecoderConfigurationRecord (ISO/IEC 14496-15).
struct AvcFormat {
    uint8_t profile{}, chromaFormat{}, lumaBits{}, chromaBits{};
    // FFmpeg offers DXVA2 and D3D11VA for H.264 only as 8-bit 4:2:0.
    bool dxvaIncapable() const { return chromaFormat > 1 || lumaBits > 8 || chromaBits > 8; }
};

class Mp4FrameSource;
// Empty unless the movie has exactly one video track, it is H.264, and its configuration record
// states chroma format and bit depth. Reads only the movie box.
std::optional<AvcFormat> avcFormat(std::span<const uint8_t> movie);
std::optional<AvcFormat> avcFormat(const Mp4FrameSource &source);

class Mp4FrameSource {
  public:
    // Acquire before the playback engine opens the path. Keep the lease for its session.
    static std::optional<Mp4FrameSource> bind(const std::wstring &path);

  private:
    struct Pins;
    std::shared_ptr<const Pins> pins_;
    friend class Mp4FrameTimes;
    friend std::optional<AvcFormat> avcFormat(const Mp4FrameSource &source);
};

class Mp4FrameTimes {
  public:
    static std::optional<Mp4FrameTimes> load(const Mp4FrameSource &source,
                                             const std::function<bool()> &cancelled);
    // Parse only the payload of one movie box, with the same limits as the file reader.
    static std::optional<Mp4FrameTimes> parse(std::span<const uint8_t> movie,
                                              const std::function<bool()> &cancelled);
    std::optional<double> exact(double seconds) const;
    std::optional<double> adjacent(double seconds, int direction) const;
    std::optional<double> at(size_t index) const;
    double last() const { return static_cast<double>(ticks_->back()) / scale_; }
    size_t size() const { return ticks_->size(); }
    uint32_t trackId() const { return track_; }

  private:
    std::optional<size_t> index(double seconds) const;
    Mp4FrameTimes(uint32_t track, uint32_t scale, std::vector<int64_t> ticks)
        : track_(track), scale_(scale),
          ticks_(std::make_shared<const std::vector<int64_t>>(std::move(ticks))) {}
    uint32_t track_, scale_;
    std::shared_ptr<const std::vector<int64_t>> ticks_;
};
} // namespace lp
