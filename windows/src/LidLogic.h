#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace graft::lid {
enum class Direction { None, Opening, Closing };

// The first power notification is an initial sample, not a transition. Duplicate
// values must not replay the effect. Angle hysteresis avoids threshold chatter.
class Transitions {
public:
    Direction observe(bool open) {
        auto previous = open_;
        open_ = open;
        if (!previous || *previous == open) return Direction::None;
        return open ? Direction::Opening : Direction::Closing;
    }
    Direction observeAngle(double angle, double startAngle) {
        if (!std::isfinite(angle) || angle < 0 || angle > 360 || !std::isfinite(startAngle))
            return Direction::None;
        startAngle = std::clamp(startAngle, 20., 120.);
        if (!open_) return observe(angle >= startAngle);
        if (*open_ && angle < startAngle - 2.) return observe(false);
        if (!*open_ && angle > startAngle + 2.) return observe(true);
        return Direction::None;
    }
    void reset() { open_.reset(); }
    std::optional<bool> current() const { return open_; }
private:
    std::optional<bool> open_;
};
}
