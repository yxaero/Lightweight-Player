#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lp {
struct ThumbnailPixels {
    unsigned width{}, height{};
    std::vector<uint8_t> bgra;
};

// One instance per preview worker. No calls are made on the player UI or playback thread.
class ThumbnailDecoder {
  public:
    // cancelEvent is optional. When supplied, waits wake as soon as it is signaled; cancelled() is
    // still consulted after every wake. Without it, waits use short slices so cancelled() stays responsive.
    std::optional<ThumbnailPixels> decode(const std::wstring &path, double seconds, int videoTrack,
                                          unsigned sourceWidth, unsigned sourceHeight, double sourceGamma,
                                          const std::function<bool()> &cancelled,
                                          void *cancelEvent = nullptr);
    bool retryable() const { return retryable_; }
    // Drops the held runtime image so a repaired or replaced runtime is not kept locked between sources.
    void releaseRuntime() { runtimeLock_.reset(); }

  private:
    bool retryable_{};
    std::wstring runtimePath_;
    std::shared_ptr<void> runtimeLock_;
    std::shared_ptr<void> previousProcess_;
};
} // namespace lp
