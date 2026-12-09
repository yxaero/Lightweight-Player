#include "player/seek_history.hpp"

#include <iostream>
#include <limits>

int main() {
    using Action = lp::SeekHistoryAction;
    lp::SeekHistory history;
    int id = 0, failures = 0;
    const auto check = [&](bool ok, const char *message) {
        if (!ok) {
            std::cerr << message << '\n';
            ++failures;
        }
    };
    const auto complete = [&](Action action, double from, double arrived) {
        history.begin(++id, action, from);
        history.complete(id, arrived);
    };
    check(!history.target(false) && !history.target(true), "empty on open");
    complete(Action::Record, 0, 1.28);
    complete(Action::Record, 1.28, 6.64);
    check(history.target(false) == 1.28 && !history.target(true), "independent confirmed clocks");
    complete(Action::Undo, 7.4, 1.28);
    check(history.target(true) == 6.64 && history.target(false) == 0,
          "redo keeps the settled arrival despite subsequent ordinary playback");
    complete(Action::Undo, 1.28, 0);
    check(!history.target(false) && history.target(true) == 1.28, "earliest undo");
    complete(Action::Redo, 0, 1.28);
    complete(Action::Record, 1.28, 1.28);
    complete(Action::Record, 1.28, std::numeric_limits<double>::quiet_NaN());
    check(history.target(true) == 6.64, "no-op and unconfirmed seeks retain the branch");
    history.begin(++id, Action::Redo, 1.28);
    history.cancel();
    history.complete(id, 6.64);
    check(history.target(true) == 6.64, "failed or timed-out navigation cannot consume an entry");
    history.begin(++id, Action::Record, 1.28);
    history.begin(++id, Action::Record, 1.28);
    history.complete(id - 1, 4);
    check(history.target(true) == 6.64, "an obsolete readback cannot commit");
    history.complete(id, 9);
    check(!history.target(true) && history.target(false) == 1.28, "new successful seek branches");
    complete(Action::Undo, 9, 1.28);
    check(history.target(false) == 0 && history.target(true) == 9, "superseded seek never entered history");

    history.begin(++id, Action::Record, 9);
    history = {};
    history.complete(id, 13);
    check(!history.target(false) && !history.target(true), "new session discards pending and committed work");
    for (int i = 0; i < 80; ++i)
        complete(Action::Record, i, i + 1);
    for (int i = 80; i > 80 - static_cast<int>(lp::SeekHistory::capacity); --i) {
        check(history.target(false) == i - 1, "bounded undo order");
        complete(Action::Undo, i, i - 1);
    }
    check(!history.target(false), "old entries evicted");
    for (int i = 48; i < 80; ++i) {
        check(history.target(true) == i + 1, "bounded redo order");
        complete(Action::Redo, i, i + 1);
    }
    check(!history.target(true), "redo ends at newest entry");
    history = {};
    complete(Action::Record, 0, 10);
    for (int i = 10; i < 80; ++i) {
        history.begin(++id, Action::Record, i, 7);
        history.complete(id, i + 1);
    }
    check(history.target(false) == 10, "one held shuttle is one history entry");
    complete(Action::Undo, 80, 10);
    check(history.target(false) == 0 && history.target(true) == 80, "shuttle preserves prior history");
    complete(Action::Redo, 10, 80);
    history.begin(++id, Action::Record, 80, 8);
    history.complete(id, 81);
    check(history.target(false) == 80, "new button press starts another jump");
    history.begin(++id, Action::Record, 81, 8);
    history.complete(id, 80);
    check(history.target(false) == 10, "returning exactly to start removes a no-op shuttle");
    return failures ? 1 : 0;
}
