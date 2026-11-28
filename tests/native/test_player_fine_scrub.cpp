// Variable-rate timeline scrubbing arithmetic.
#include "player/fine_scrub.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char *name) {
    if (!value) {
        ++failures;
        std::cerr << name << '\n';
    }
}
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
} // namespace

int main() {
    using lp::ui::FineScrub;
    check(FineScrub::rateFor(0) == 1 && FineScrub::rateFor(55) == 1 && FineScrub::rateFor(-30) == 1,
          "near the rail the scrub follows the pointer");
    check(FineScrub::rateFor(56) == 0.5 && FineScrub::rateFor(-120) == 0.25 &&
              FineScrub::rateFor(500) == 0.125,
          "bands slow the scrub in either direction");

    constexpr double rail = 1000;
    FineScrub s;
    s.begin(0.30, 300);
    check(near(s.move(400, 0.40, 10, rail), 0.40) && near(s.move(250, 0.25, 0, rail), 0.25),
          "at full speed the position is absolute");
    // Slide up into the half-speed band without moving sideways: no jump.
    check(near(s.move(250, 0.25, 70, rail), 0.25), "changing band does not move the thumb");
    check(near(s.move(450, 0.45, 70, rail), 0.35), "half speed moves half as far");
    check(near(s.move(450, 0.45, 200, rail), 0.35), "entering fine scrubbing keeps the position");
    check(near(s.move(530, 0.53, 200, rail), 0.36) && s.rate() == 0.125, "fine scrubbing moves an eighth");
    // Back near the rail the scrub continues relatively instead of snapping to the pointer.
    check(near(s.move(530, 0.53, 0, rail), 0.36) && near(s.move(630, 0.63, 0, rail), 0.46),
          "returning to full speed continues from the current position");
    s.begin(0.98, 980);
    check(near(s.move(980, 0.98, 80, rail), 0.98) && near(s.move(1200, 1.2, 80, rail), 1.0) &&
              near(s.move(-500, -0.5, 80, rail), 0.24),
          "position stays within the rail");
    check(near(s.move(-500, -0.5, 80, 0), 0.24), "a zero-width rail keeps the position");
    check(std::wstring(lp::ui::scrubRateLabel(0.125)) == L"Fine scrubbing", "labels");
    return failures ? 1 : 0;
}
