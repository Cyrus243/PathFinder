#pragma once

#include <chrono>

namespace rover::video {

// Notices a camera that stopped delivering frames (a loose cable, a pipeline
// error), so the program can exit and be restarted instead of showing a frozen
// picture.
class StallWatch {
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto kFirstFrameTimeout = std::chrono::seconds(5);
    static constexpr auto kTimeout = std::chrono::seconds(2);

    explicit StallWatch(Time started) : started_(started) {}

    void frame(Time now) {
        last_frame_ = now;
        seen_frame_ = true;
    }

    bool stalled(Time now) const {
        return seen_frame_ ? now - last_frame_ > kTimeout : now - started_ > kFirstFrameTimeout;
    }

private:
    Time started_;
    Time last_frame_{};
    bool seen_frame_ = false;
};

}  // namespace rover::video
