#pragma once

#include <algorithm>
#include <limits>

namespace lp {
// A composition of timeline inputs, evaluated against the engine's actual
// clock when it can seek. Clamping each nudge matters when direction reverses
// at either endpoint before the worker has drained the queue.
struct SeekTarget {
    double offset = 0, low = 0, high = std::numeric_limits<double>::max();

    double resolve(double position) const { return std::clamp(position + offset, low, high); }

    void append(double seconds, bool relative, double duration) {
        const double limit = duration > 0 ? duration : std::numeric_limits<double>::max();
        if (relative) {
            offset = std::clamp(offset + seconds, -std::numeric_limits<double>::max(),
                                std::numeric_limits<double>::max());
            low = std::clamp(low + seconds, 0.0, limit);
            high = std::clamp(std::min(high, limit) + seconds, 0.0, limit);
        } else {
            low = high = std::clamp(seconds, 0.0, limit);
            offset = 0;
        }
    }
};

// Skip independent queued work, retaining the order of commands that act on
// a particular moment, such as frame stepping and capture.
template <class Queue, class Seek, class Independent>
auto supersededSeek(Queue &commands, Seek seek, Independent independent) {
    auto i = commands.end();
    while (i != commands.begin()) {
        --i;
        if (seek(*i))
            return i;
        if (!independent(*i))
            break;
    }
    return commands.end();
}
} // namespace lp
