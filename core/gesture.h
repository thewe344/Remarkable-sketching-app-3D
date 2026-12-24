#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "core/session.h"

// Finger control of the view: one finger turns it, two move it and pinch to zoom, and a
// two-finger tap undoes, a three-finger tap redoes. Times are in microseconds.
class TouchGesture {
public:
    explicit TouchGesture(Session& session) : session_(session) {}

    // A finger was put down or moved; the first report of an id counts as putting it
    // down. Without `allowed`, everything is ignored until all fingers have lifted.
    void touch(int id, Vec2 pixel, int64_t now, bool allowed);
    // Returns where a one-finger tap was, if this ended one.
    std::optional<Vec2> release(int id, int64_t now);
    void cancel();
    bool idle() const { return fingers_.empty(); }

    // Whether fingers are moving the view, or were a moment ago.
    bool moving(int64_t now) const;
    // When moving() turns false if nothing else happens.
    int64_t restsAt() const;

private:
    struct Finger {
        int id;
        Vec2 position, start;
        int64_t seen;
    };
    Vec2 centre() const;
    float spread() const;

    Session& session_;
    std::vector<Finger> fingers_;
    size_t mostFingers_ = 0;
    bool moved_ = false, ignored_ = false, zooming_ = false;
    float startSpread_ = 0;
    int64_t started_ = 0, lastTouch_ = 0;
};
