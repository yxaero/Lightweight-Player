#pragma once

#include "view_transform.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <optional>

namespace lp::ui {

struct TouchPoint {
    double x, y;
};
struct TouchLimits {
    double dragX, dragY, doubleX, doubleY;
    std::uint32_t doubleMs, holdMs;
};
struct TouchMotion {
    TouchPoint startCenter, center;
    double scale;
};
enum class TouchTap { None, Single, Double };

// All contacts on a player share one recognizer, including contacts that start on separate controls.
// Windows can recycle a 16-bit pointer ID after release. It need not match between two separate taps.
class TouchContacts {
  public:
    void down(std::uint16_t id, TouchPoint p, std::uint32_t time, std::uintptr_t target, bool surface,
              TouchLimits limits) {
        if (held_[id])
            return;
        held_.set(id);
        ++count_;
        if (count_ == 1) {
            first_ = {id, p, p, target, surface};
            limits_ = limits;
            started_ = time;
            multi_ = moved_ = consumed_ = false;
            return;
        }
        previous_.reset();
        const bool eligible =
            count_ == 2 && !multi_ && !consumed_ && surface && first_.surface && first_.target == target;
        multi_ = true;
        pair_ = eligible;
        if (eligible) {
            first_.start = first_.point;
            second_ = {id, p, p, target, surface};
        }
    }

    void move(std::uint16_t id, TouchPoint p) {
        if (!held_[id])
            return;
        if (first_.id == id) {
            first_.point = p;
            // A finger that left the tap rectangle stays a drag even if it moves back.
            if (std::abs(p.x - first_.start.x) >= limits_.dragX ||
                std::abs(p.y - first_.start.y) >= limits_.dragY)
                moved_ = true;
        } else if (pair_ && second_.id == id)
            second_.point = p;
    }

    TouchTap up(std::uint16_t id, TouchPoint p, std::uint32_t time, bool inside) {
        if (!held_[id])
            return TouchTap::None;
        move(id, p);
        const bool tap = single(id) && inside && !moved_ && !consumed_ &&
                         (!first_.surface || time - started_ < limits_.holdMs);
        release(id);
        if (!tap || !first_.surface) {
            previous_.reset();
            return tap ? TouchTap::Single : TouchTap::None;
        }
        // Compare the two down positions and times, as Windows does for double clicks.
        if (previous_ && previous_->target == first_.target &&
            started_ - previous_->time <= limits_.doubleMs &&
            std::abs(previous_->point.x - first_.start.x) <= limits_.doubleX &&
            std::abs(previous_->point.y - first_.start.y) <= limits_.doubleY) {
            previous_.reset();
            return TouchTap::Double;
        }
        previous_ = TapRecord{first_.target, first_.start, started_};
        return TouchTap::Single;
    }

    bool hold(std::uint32_t time) {
        if (!single(first_.id) || !first_.surface || moved_ || consumed_ || time - started_ < limits_.holdMs)
            return false;
        consumed_ = true;
        previous_.reset();
        return true;
    }

    bool active() const { return count_ != 0; }
    bool single(std::uint16_t id) const { return count_ == 1 && !multi_ && held_[id]; }

    std::optional<TouchMotion> transform() const {
        if (!pair_)
            return {};
        const auto distance = [](TouchPoint a, TouchPoint b) { return std::hypot(a.x - b.x, a.y - b.y); };
        const auto center = [](TouchPoint a, TouchPoint b) {
            return TouchPoint{(a.x + b.x) / 2, (a.y + b.y) / 2};
        };
        const double span = distance(first_.start, second_.start);
        if (span < 1)
            return {};
        return TouchMotion{center(first_.start, second_.start), center(first_.point, second_.point),
                           distance(first_.point, second_.point) / span};
    }

    void cancel(std::uint16_t id) {
        if (!held_[id])
            return;
        release(id);
        previous_.reset();
    }
    void reset() {
        held_.reset();
        count_ = 0;
        pair_ = false;
        previous_.reset();
    }

  private:
    struct Contact {
        std::uint16_t id;
        TouchPoint start, point;
        std::uintptr_t target;
        bool surface;
    };
    struct TapRecord {
        std::uintptr_t target;
        TouchPoint point;
        std::uint32_t time;
    };
    void release(std::uint16_t id) {
        held_.reset(id);
        --count_;
        pair_ = false;
    }
    // Only two geometry records are needed. The bitmap drains every ignored ID after extra contacts.
    std::bitset<65536> held_;
    unsigned count_ = 0;
    Contact first_{}, second_{};
    TouchLimits limits_{};
    std::uint32_t started_ = 0;
    bool multi_ = false, moved_ = false, consumed_ = false, pair_ = false;
    std::optional<TapRecord> previous_;
};

inline ViewTransform touchViewTransform(ViewTransform original, TouchMotion motion, TouchPoint viewport,
                                        double aspect, double displayHeight = 0) {
    if (viewport.x <= 0 || viewport.y <= 0 || !std::isfinite(aspect) || aspect <= 0 ||
        !std::isfinite(motion.scale) || motion.scale < 0)
        return original;
    const double fittedHeight = std::min(viewport.x / aspect, viewport.y);
    if (original.nativeSize && (!std::isfinite(displayHeight) || displayHeight <= 0))
        return original;
    const double baseHeight = original.nativeSize ? displayHeight : fittedHeight;
    const double minScale = std::min(1.0, fittedHeight / baseHeight);
    const double oldScale = std::exp2(original.zoom);
    const double newScale = std::clamp(oldScale * motion.scale, minScale, std::exp2(maxViewZoom));
    auto pan = [&](double fitted, double size, double start, double current, double originalPan) {
        const double oldPixels = fitted * oldScale, newPixels = fitted * newScale;
        // Keep the same source point under the moving centroid. A letterboxed dimension stays centered.
        const double originalPoint = (start - size / 2) / oldPixels - originalPan;
        const double limit = std::max(0.0, (newPixels - size) / (2 * newPixels));
        return std::clamp((current - size / 2) / newPixels - originalPoint, -limit, limit);
    };
    return {std::log2(newScale),
            pan(baseHeight * aspect, viewport.x, motion.startCenter.x, motion.center.x, original.panX),
            pan(baseHeight, viewport.y, motion.startCenter.y, motion.center.y, original.panY),
            original.nativeSize};
}

} // namespace lp::ui
