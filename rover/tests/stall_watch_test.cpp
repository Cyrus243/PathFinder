#include "video/stall_watch.hpp"

#include <doctest/doctest.h>

using namespace rover::video;
using namespace std::chrono_literals;
using Time = std::chrono::steady_clock::time_point;

TEST_CASE("the camera counts as stalled after 2 s without a frame") {
    const Time start{};
    StallWatch watch(start);
    watch.frame(start + 1s);
    CHECK_FALSE(watch.stalled(start + 2900ms));
    CHECK(watch.stalled(start + 3100ms));
}

TEST_CASE("the camera gets 5 s to deliver its first frame") {
    const Time start{};
    StallWatch watch(start);
    CHECK_FALSE(watch.stalled(start + 4s));
    CHECK(watch.stalled(start + 5100ms));
}
