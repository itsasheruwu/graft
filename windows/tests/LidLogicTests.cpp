#include "LidLogic.h"
#include <iostream>
#include <limits>
#include <stdexcept>

using graft::lid::Direction;
void check(bool value, char const* message) { if (!value) throw std::runtime_error(message); }
int main() {
    try {
        graft::lid::Transitions state;
        check(state.observe(true) == Direction::None, "Initial open sample must not animate");
        check(state.observe(true) == Direction::None, "Duplicate open sample must not animate");
        check(state.observe(false) == Direction::Closing, "Open to closed transition missing");
        check(state.observe(false) == Direction::None, "Duplicate closed sample must not animate");
        check(state.observe(true) == Direction::Opening, "Closed to open transition missing");
        state.reset();
        check(state.observe(false) == Direction::None, "Initial closed sample must not animate");
        check(state.observeAngle(std::numeric_limits<double>::quiet_NaN(),90) == Direction::None, "Invalid angle accepted");
        check(state.current() == false, "Invalid angle altered current state");
        state.reset();
        check(state.observeAngle(100,90) == Direction::None, "Initial angle must not animate");
        check(state.observeAngle(89,90) == Direction::None, "Threshold jitter should be ignored");
        check(state.observeAngle(87,90) == Direction::Closing, "Closing angle threshold missing");
        check(state.observeAngle(91,90) == Direction::None, "Reverse jitter should be ignored");
        check(state.observeAngle(93,90) == Direction::Opening, "Opening angle threshold missing");
        check(state.observeAngle(-1,90) == Direction::None && state.observeAngle(361,90) == Direction::None, "Out-of-range angle accepted");
        std::cout << "PASS: initial lid samples, duplicate suppression, transitions, angle bounds and hysteresis\n";
        return 0;
    } catch (std::exception const& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
}
