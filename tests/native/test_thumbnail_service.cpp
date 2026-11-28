#include "player/thumbnail_proxy.hpp"
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
std::atomic<unsigned> calls{}, active{}, peak{}, proxyCalls{};
std::atomic<bool> stall{}, oversized{}, temporaryFailure{};

void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
template <class Predicate> void waitFor(Predicate ready) {
    const auto until = std::chrono::steady_clock::now() + 4s;
    while (!ready()) {
        require(std::chrono::steady_clock::now() < until, "timed out");
        std::this_thread::sleep_for(1ms);
    }
}
} // namespace

// Control decoder completion and pixel size in this scheduler unit test. The interactive
// and decoder tests exercise the pinned runtime, local files and actual frame content.
namespace lp {
ThumbnailProxyChoice findThumbnailProxy(const ThumbnailSource &, const std::function<bool()> &) {
    ++proxyCalls;
    return {};
}
std::optional<ThumbnailPixels> ThumbnailDecoder::decode(const std::wstring &, double, int, unsigned, unsigned,
                                                        double, const std::function<bool()> &cancelled,
                                                        void *) {
    const auto count = ++active;
    peak = std::max(peak.load(), count);
    ++calls;
    retryable_ = temporaryFailure;
    while (stall && !cancelled())
        std::this_thread::sleep_for(1ms);
    --active;
    if (cancelled() || temporaryFailure)
        return {};
    const unsigned w = oversized ? 321u : 320u;
    return ThumbnailPixels{w, 320, std::vector<uint8_t>(w * 320 * 4)};
}
} // namespace lp

int main() {
    try {
        lp::ThumbnailSource a{L"A.mp4", 1, 1280, 720, 2.4}, b = a;
        b.path = L"B.mp4";
        std::atomic<unsigned> notices{};
        lp::ThumbnailService service([&] { ++notices; });
        auto result = [&](uint64_t id) {
            std::optional<lp::ThumbnailResult> value;
            waitFor([&] {
                value = service.take();
                return value.has_value();
            });
            require(value->id == id, "received stale completion");
            return *value;
        };
        auto request = [&](const lp::ThumbnailSource &s, double seconds) {
            return service.request(s, seconds, 120);
        };
        require(result(request(a, 12.21)).image != nullptr && calls == 1, "first thumbnail");
        service.cancel();
        require(result(request(a, 12.22)).image != nullptr && calls == 1, "same-bin cache after leave");
        stall = true;
        request(a, 20);
        waitFor([] { return active == 1; });
        const auto first = calls.load();
        for (int i = 0; i < 200; ++i)
            request(a, 40 + i * .25);
        const auto last = request(b, 12.21);
        stall = false;
        require(result(last).image != nullptr && calls <= first + 2, "latest pending and source replacement");
        require(peak == 1, "concurrent decoders");
        const auto afterReplace = calls.load();
        require(result(request(b, 12.01)).image != nullptr && calls == afterReplace, "new source cache");
        service.reset();
        require(result(request(b, 12.01)).image != nullptr && calls == afterReplace + 1, "source reset");
        // 41 full-size controlled frames exceed the 16 MiB budget. Revisit the newest and oldest.
        for (unsigned i = 0; i < 43; ++i)
            require(result(request(b, i)).image != nullptr, "cache fill");
        const auto filled = calls.load();
        require(result(request(b, 42)).image != nullptr && calls == filled, "recent cache hit");
        require(result(request(b, 0)).image != nullptr && calls == filled + 1, "LRU eviction");
        oversized = true;
        require(!result(request(b, 59)).image, "invalid result dimensions");
        oversized = false;
        temporaryFailure = true;
        const auto failed = result(request(b, 61));
        require(!failed.image && failed.retryable, "transient failure indication");
        temporaryFailure = false;
        require(result(request(b, 61)).image != nullptr, "retry a failed bucket");
        require(result(request(b, 120)).seconds == 119.75, "last frame bucket");
        stall = true;
        request(b, 65);
        waitFor([] { return active == 1; });
        service.cancel();
        waitFor([] { return active == 0; });
        require(!service.take(), "cancelled result published");
        stall = false;
        // The proxy decision is made once per source while the preview stays open.
        lp::ThumbnailSource c = a;
        c.path = L"C.mp4";
        const auto proxyBefore = proxyCalls.load();
        for (int i = 0; i < 3; ++i)
            require(result(request(c, 70 + i)).image != nullptr, "proxy cache decode");
        require(proxyCalls == proxyBefore + 1, "proxy decision reused within a source");
        service.cancel();
        require(result(request(c, 80)).image != nullptr && proxyCalls == proxyBefore + 2,
                "dismissal re-verifies the proxy");
        // A coarser rail interval reuses one decode for nearby pointer positions.
        const auto coarse = calls.load();
        require(result(service.request(c, 90.1, 120, 2.0)).image != nullptr, "coarse bin decode");
        require(result(service.request(c, 91.9, 120, 2.0)).image != nullptr && calls == coarse + 1,
                "coarse bin reuse");
        require(result(service.request(c, 92.0, 120, 0.01)).seconds == 92.0, "bin never finer than default");
        require(notices > 0, "completion notification");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
