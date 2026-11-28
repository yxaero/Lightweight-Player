#pragma once

#include "mp4_boxes.hpp"

namespace lp::direct_prefix {
struct Bounds {
    uint64_t next{8}, payload{};
};

// Return the next byte count needed to decide, or the beginning of the single terminal media box.
Bounds locate(HANDLE source, uint64_t received, uint64_t total, const std::function<bool()> &stop);

struct Plan {
    std::vector<uint8_t> header;
    uint64_t offset{}, bytes{};
    double duration{}, lastFrame{}, totalDuration{};
};

// The caller first runs complete-file metadata admission against the declared terminal media extent.
Plan prepare(mp4::Bytes movie, uint64_t payload, uint64_t total, const std::function<bool()> &stop);
void write(const Plan &plan, HANDLE source, HANDLE destination, const std::function<bool()> &stop);
} // namespace lp::direct_prefix
