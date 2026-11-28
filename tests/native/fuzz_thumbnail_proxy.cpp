#include "player/thumbnail_metadata.hpp"
#include "thumbnail_movie_fixture.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <random>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
    lp::thumbnailTimeline({bytes, length}, [] { return false; });
    return 0;
}
int main() {
    using namespace preview_fixture;
    const auto corpus = movie();
    const std::array<char, 4> marker{'x', 'm', 'l', ' '};
    const auto xmlStart =
        static_cast<size_t>(std::search(corpus.begin(), corpus.end(), marker.begin(), marker.end()) -
                            corpus.begin()) +
        8;
    std::mt19937 generator(20261126);
    const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    uint64_t count{};
    do {
        Bytes bytes = corpus;
        const auto changes = 1 + generator() % 8;
        for (unsigned i = 0; i < changes; ++i) {
            const auto at = generator() % 2 ? generator() % bytes.size()
                                            : xmlStart + generator() % (bytes.size() - xmlStart);
            bytes[at] ^= static_cast<uint8_t>(1 + generator() % 255);
        }
        if (generator() % 4 == 0)
            bytes.resize(generator() % bytes.size());
        LLVMFuzzerTestOneInput(bytes.data(), bytes.size());
        ++count;
    } while (std::chrono::steady_clock::now() < until);
    std::cout << "Checked " << count << " generated MP4 metadata mutations in 300 seconds (seed 20261126).\n";
}
