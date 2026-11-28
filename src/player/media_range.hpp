#pragma once

#include <cmath>
#include <optional>

namespace lp {
enum class RangeCommand { SetA, SetB, SetIn, SetOut, SetEndOfMedia, Toggle, Clear, GotoIn, GotoOut };
enum class RangeIssue { None, NoTimestamp, MissingStart, MissingEnd, EndNotAfterStart };

struct RangeResult {
    RangeIssue issue = RangeIssue::None;
    std::optional<double> seek;
};

// The caller supplies verified presentation times in seconds on the current media timeline.
// An exclusive end may be either the PTS of a picture or an explicit end-of-media boundary.
struct MediaRange {
    std::optional<double> start, end;
    bool endOfMedia{}, looping{};
    bool operator==(const MediaRange &) const = default;

    bool valid() const { return start && end && *start < *end; }
    std::optional<double> duration() const { return valid() ? std::optional(*end - *start) : std::nullopt; }

    RangeResult apply(RangeCommand command, std::optional<double> seconds = {}) {
        switch (command) {
        case RangeCommand::Clear:
            *this = {};
            return {};
        case RangeCommand::GotoIn:
            return {start ? RangeIssue::None : RangeIssue::MissingStart, start};
        case RangeCommand::GotoOut:
            return {end ? RangeIssue::None : RangeIssue::MissingEnd, end};
        case RangeCommand::Toggle:
            if (const auto issue = validationIssue(); issue != RangeIssue::None)
                return {issue, {}};
            looping = !looping;
            return {};
        case RangeCommand::SetA:
        case RangeCommand::SetB:
        case RangeCommand::SetIn:
        case RangeCommand::SetOut:
        case RangeCommand::SetEndOfMedia:
            break;
        }

        const bool eos = command == RangeCommand::SetEndOfMedia;
        if (!seconds || !std::isfinite(*seconds) || *seconds < 0 || (eos && *seconds == 0))
            return {RangeIssue::NoTimestamp, {}};
        if (command == RangeCommand::SetA || command == RangeCommand::SetIn)
            start = seconds;
        else {
            end = seconds;
            endOfMedia = eos;
        }

        const auto issue = validationIssue();
        if (issue != RangeIssue::None) {
            looping = false;
            // Setting just the first marker is the normal first step of A/B or I/O.
            if (issue == RangeIssue::MissingEnd)
                return {};
            return {issue, {}};
        }
        if (command == RangeCommand::SetB)
            looping = true;
        return {};
    }

  private:
    RangeIssue validationIssue() const {
        if (!start)
            return RangeIssue::MissingStart;
        if (!end)
            return RangeIssue::MissingEnd;
        return valid() ? RangeIssue::None : RangeIssue::EndNotAfterStart;
    }
};
} // namespace lp
