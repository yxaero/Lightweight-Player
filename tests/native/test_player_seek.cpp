#include "player/seek_target.hpp"

#include <deque>
#include <iostream>

int main() {
    int failures = 0;
    const auto check = [&](bool condition, const char *message) {
        if (!condition) {
            std::cerr << message << '\n';
            ++failures;
        }
    };
    constexpr double duration = 12;
    // Compare composition to an independent, sequential clamp at every start,
    // including alternating signs that reach the endpoints before reversing.
    for (int start = 0; start <= duration; ++start) {
        for (int a = -15; a <= 15; ++a) {
            for (int b = -15; b <= 15; ++b) {
                lp::SeekTarget plan;
                plan.append(a, true, duration);
                plan.append(b, true, duration);
                const auto first = std::clamp(double(start + a), 0.0, duration);
                check(plan.resolve(start) == std::clamp(first + b, 0.0, duration), "relative clamping");
            }
        }
    }
    lp::SeekTarget absolute;
    absolute.append(-5, true, duration);
    absolute.append(6, false, duration);
    absolute.append(2, true, duration);
    check(absolute.resolve(0) == 8 && absolute.resolve(12) == 8, "absolute supersedes previous nudges");
    absolute.append(50, false, duration);
    check(absolute.resolve(3) == duration, "newest absolute target and EOF clamping");

    enum class Task { Seek, Volume, Mute, Frame, Capture, Open, Close };
    const auto seek = [](Task task) { return task == Task::Seek; };
    const auto independent = [](Task task) { return task == Task::Volume || task == Task::Mute; };
    std::deque<Task> inputs;
    const auto submit = [&](Task task) {
        if (task == Task::Open || task == Task::Close)
            inputs.clear();
        if (task == Task::Seek) {
            auto prior = lp::supersededSeek(inputs, seek, independent);
            if (prior != inputs.end())
                inputs.erase(prior);
        }
        inputs.push_back(task);
    };
    for (int n = 0; n < 200; ++n) {
        if (n == 40)
            submit(Task::Volume);
        if (n == 80)
            submit(Task::Mute);
        submit(Task::Seek);
    }
    check(inputs == std::deque{Task::Volume, Task::Mute, Task::Seek},
          "one pending seek across unrelated work");
    submit(Task::Frame);
    submit(Task::Seek);
    submit(Task::Capture);
    submit(Task::Seek);
    check(inputs == std::deque{Task::Volume, Task::Mute, Task::Seek, Task::Frame, Task::Seek, Task::Capture,
                               Task::Seek},
          "frame and capture retain their specific timeline order");
    submit(Task::Open);
    check(inputs == std::deque{Task::Open}, "replacement discards earlier timeline");
    submit(Task::Seek);
    submit(Task::Close);
    check(inputs == std::deque{Task::Close}, "close supersedes pending work");
    return failures ? 1 : 0;
}
