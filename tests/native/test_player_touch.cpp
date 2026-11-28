#include "player/touch.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace lp::ui;

int main() {
    int failures = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass) {
            ++failures;
            std::cerr << name << '\n';
        }
    };
    constexpr TouchLimits limits{5, 6, 12, 14, 500, 650};
    constexpr TouchPoint origin{125, 200};
    TouchContacts contacts;
    auto down = [&](std::uint16_t id, std::uint32_t time, bool surface = true, std::uintptr_t target = 1) {
        contacts.down(id, origin, time, target, surface, limits);
    };
    auto tap = [&](std::uint16_t id, std::uint32_t time, bool surface = true, std::uintptr_t target = 1) {
        down(id, time, surface, target);
        return contacts.up(id, origin, time + 20, true);
    };
    check(tap(1, 100) == TouchTap::Single, "first tap");
    contacts.cancel(1); // Capture-loss notification after a completed release.
    check(tap(9, 350) == TouchTap::Double, "new pointer ID on second tap");
    check(tap(9, 450) == TouchTap::Single, "triple tap starts a fresh pair");
    check(tap(3, 600, true, 2) == TouchTap::Single, "different surface");
    check(tap(4, 1300, true, 2) == TouchTap::Single, "late second tap");
    contacts.down(5, {140, 200}, 1400, 2, true, limits);
    check(contacts.up(5, {140, 200}, 1430, true) == TouchTap::Single, "distant tap");
    check(tap(4, 1450, false, 3) == TouchTap::Single && tap(4, 1550, false, 3) == TouchTap::Single,
          "buttons never receive a double-tap gesture");
    down(1, 1700);
    contacts.move(1, {131, 200});
    contacts.move(1, origin);
    check(contacts.single(1) && contacts.up(1, origin, 1800, true) == TouchTap::None, "drag out and back");
    down(1, 1900);
    check(contacts.up(99, origin, 1920, true) == TouchTap::None && contacts.single(1), "foreign release");
    check(contacts.up(1, origin, 1940, false) == TouchTap::None, "outside release");
    down(1, 2000);
    check(!contacts.hold(2400) && contacts.hold(2650) && !contacts.hold(2700), "hold fires exactly once");
    check(contacts.up(1, origin, 2800, true) == TouchTap::None, "hold release has no tap");
    down(1, 3000);
    check(contacts.up(1, origin, 4000, true) == TouchTap::None, "late release cannot become a tap");
    down(1, 4500);
    contacts.cancel(1);
    check(!contacts.active() && contacts.up(1, origin, 4600, true) == TouchTap::None, "canceled release");
    constexpr auto maxTick = std::numeric_limits<std::uint32_t>::max();
    check(tap(1, maxTick - 200) == TouchTap::Single && tap(5, 50) == TouchTap::Double, "tick rollover");

    contacts.down(8, {100, 200}, 100, 1, true, limits);
    contacts.move(8, {110, 200});
    contacts.down(12, {210, 200}, 105, 1, true, limits);
    contacts.move(8, {100, 210});
    contacts.move(12, {230, 210});
    auto motion = contacts.transform();
    check(motion && motion->startCenter.x == 160 && motion->center.x == 165 && motion->center.y == 210 &&
              std::abs(motion->scale - 1.3) < 1e-9,
          "centroid and pinch span from time of second contact");
    check(!contacts.single(8) && !contacts.hold(4000), "pair suppresses taps and hold");
    check(contacts.up(12, {230, 210}, 220, true) == TouchTap::None && !contacts.transform() &&
              !contacts.single(8),
          "lifting first finger consumes remaining contact");
    check(contacts.up(8, {100, 210}, 250, true) == TouchTap::None && !contacts.active(), "pair drained");
    down(7, 1000, false, 7);
    down(8, 1001);
    check(!contacts.transform() && !contacts.single(7), "control and canvas combination");
    contacts.cancel(8);
    check(contacts.up(7, origin, 1100, true) == TouchTap::None, "interrupted control never clicks");
    down(1, 1200);
    contacts.down(2, {140, 200}, 1210, 1, true, limits);
    down(3, 1220);
    check(!contacts.transform(), "third finger cancels transform");
    contacts.cancel(3);
    check(!contacts.transform(), "third-finger release cannot restart a transform");
    contacts.reset();
    check(!contacts.active() && contacts.up(2, origin, 1300, true) == TouchTap::None, "reset ends capture");
    down(1, 2000);
    down(1, 2000);
    check(contacts.single(1) && contacts.up(1, origin, 2020, true) == TouchTap::Single && !contacts.active(),
          "duplicate down cannot leave a stuck contact");

    const TouchPoint canvas{800, 600};
    const lp::ViewTransform actual{0, 0, 0, true};
    const auto cropped = touchViewTransform(actual, {{400, 300}, {1400, 1300}, 1}, canvas, 2, 600);
    check(cropped.atActualSize() && std::abs(cropped.panX - 1. / 6) < 1e-9 && cropped.panY == 0,
          "actual size pans only across the cropped portion of the native raster");
    check(touchViewTransform(cropped, {{600, 300}, {600, 300}, 1}, {1200, 600}, 2, 600) == actual,
          "enlarging the viewport recenters a native raster that now fits");
    auto nativeZoom = touchViewTransform(actual, {{400, 300}, {400, 300}, 2}, canvas, 2, 100);
    check(nativeZoom.nativeSize && nativeZoom.zoom == 1 && !nativeZoom.atActualSize(),
          "zooming a small native image starts at its displayed size");
    const auto zoom = touchViewTransform({}, {{300, 300}, {300, 300}, 2}, canvas, 2);
    check(zoom.zoom == 1 && std::abs(zoom.panX - .0625) < 1e-9 && zoom.panY == 0, "zoom at pinch anchor");
    auto shifted = touchViewTransform(zoom, {{300, 300}, {340, 320}, 1}, canvas, 2);
    check(shifted.zoom == 1 && std::abs(shifted.panX - .0875) < 1e-9 && std::abs(shifted.panY - .025) < 1e-9,
          "two-finger pan in scaled image dimensions");
    check(touchViewTransform(zoom, {{300, 300}, {340, 320}, 0}, canvas, 2) == lp::ViewTransform{},
          "pinch inward restores fit and centers");
    auto limit = touchViewTransform({}, {{400, 300}, {1e5, 1e5}, 1000}, canvas, 2);
    check(limit.zoom == lp::maxViewZoom && limit.panX < .5 && limit.panY < .5, "zoom and pan bounded");
    check(touchViewTransform({}, {{400, 300}, {630, 540}, 1}, canvas, 2) == lp::ViewTransform{},
          "pan at fit");
    check(touchViewTransform(zoom, {{400, 300}, {400, 300}, 2}, canvas, 0) == zoom, "missing source aspect");
    return failures == 0 ? 0 : 1;
}
