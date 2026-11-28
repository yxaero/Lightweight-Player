#include "player/media_range.hpp"

#include <cmath>
#include <iostream>
#include <limits>

int main() {
    using enum lp::RangeCommand;
    using lp::RangeIssue;
    int failures = 0;
    const auto check = [&](bool condition, const char *reason) {
        if (!condition) {
            std::cerr << reason << '\n';
            ++failures;
        }
    };
    lp::MediaRange range;
    check(!range.valid() && !range.duration() && !range.looping, "empty range");
    check(range.apply(Toggle).issue == RangeIssue::MissingStart, "empty loop rejected");
    check(range.apply(GotoIn).issue == RangeIssue::MissingStart && !range.apply(GotoOut).seek,
          "missing markers produce no seek");

    const double first = 0.042, last = 0.981, mediaEnd = 1.107;
    check(range.apply(SetA, first).issue == RangeIssue::None && !range.looping,
          "A establishes the first marker without enabling looping");
    check(range.apply(Toggle).issue == RangeIssue::MissingEnd && range.apply(GotoIn).seek == first,
          "a partial range lets the user return to the existing marker");
    check(range.apply(SetB, last).issue == RangeIssue::None && range.looping && range.valid(),
          "B enables a valid loop");
    check(range.duration() == last - first && range.apply(GotoOut).seek == last && !range.endOfMedia,
          "the exclusive end is the PTS of the out-picture");
    check(range.apply(Toggle).issue == RangeIssue::None && !range.looping && range.start == first &&
              range.end == last,
          "temporary disable retains both markers");
    range.apply(SetIn, 0.51);
    range.apply(SetOut, 0.903);
    check(!range.looping && range.start == 0.51 && range.end == 0.903, "I/O edit the disabled range");
    range.apply(Toggle);
    range.apply(SetOut, last);
    range.apply(SetIn, first);
    check(range.looping && range.duration() == last - first, "valid I/O edits preserve an enabled loop");

    for (double invalidStart : {last, last + 0.001}) {
        check(range.apply(SetIn, invalidStart).issue == RangeIssue::EndNotAfterStart && !range.looping &&
                  range.start == invalidStart && range.end == last && !range.duration(),
              "equal or crossed markers suspend without swapping");
        check(range.apply(GotoIn).seek == invalidStart && range.apply(GotoOut).seek == last &&
                  range.apply(Toggle).issue == RangeIssue::EndNotAfterStart,
              "an invalid range retains each entered marker for correction");
        range.apply(SetA, first);
        check(range.valid() && !range.looping, "correcting the start preserves suspension");
        range.apply(SetB, last);
    }
    check(range.apply(SetEndOfMedia, mediaEnd).issue == RangeIssue::None && range.looping &&
              range.endOfMedia && range.duration() == mediaEnd - first &&
              range.apply(GotoOut).seek == mediaEnd,
          "explicit EOS retains the final frame inside the half-open range");
    range.apply(SetIn, last);
    check(range.duration() == mediaEnd - last && range.endOfMedia, "last frame through EOS is valid");
    range.apply(SetOut, last);
    check(!range.looping && !range.valid() && !range.endOfMedia && range.end == last,
          "an O on the last frame replaces the EOS boundary");

    range.apply(Clear);
    check(range == lp::MediaRange{}, "clear discards both markers and EOS state");
    check(range.apply(SetB, last).issue == RangeIssue::MissingStart && range.end == last && !range.looping,
          "B before A remains visible and disabled");
    range.apply(SetA, 0);
    check(range.valid() && !range.looping && range.start == 0, "zero is a valid PTS");
    range.apply(SetB, last);
    const auto active = range;
    for (auto command : {SetA, SetB, SetIn, SetOut, SetEndOfMedia}) {
        for (const auto timestamp : {std::optional<double>{}, std::optional{-1.0},
                                     std::optional{std::numeric_limits<double>::infinity()},
                                     std::optional{std::numeric_limits<double>::quiet_NaN()}}) {
            check(range.apply(command, timestamp).issue == RangeIssue::NoTimestamp && range == active,
                  "an unavailable timestamp preserves the active loop and its boundaries");
        }
    }
    check(range.apply(SetEndOfMedia, 0).issue == RangeIssue::NoTimestamp && range == active,
          "a zero duration cannot stand in for EOS");

    const double a = 30000.0 * 1001 / 24000;
    const double b = std::nextafter(a, std::numeric_limits<double>::infinity());
    range.apply(Clear);
    range.apply(SetIn, a);
    range.apply(SetOut, b);
    check(range.valid() && !range.looping && range.duration() == b - a,
          "distinct source times remain distinct even when their displayed times round identically");
    return failures ? 1 : 0;
}
