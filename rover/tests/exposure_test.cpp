#include "video/exposure.hpp"

#include <doctest/doctest.h>

using namespace rover::video;

TEST_CASE("short exposures are kept as they are") {
    CHECK(lock_exposure({8000, 2.0, 1.8, 1.5}) == Exposure{8000, 2.0, 1.8, 1.5});
}

TEST_CASE("long exposures are shortened and the gain raised to match") {
    CHECK(lock_exposure({20000, 2.0, 1.8, 1.5}) == Exposure{10000, 4.0, 1.8, 1.5});
}

TEST_CASE("gain never passes the limit") {
    CHECK(lock_exposure({40000, 8.0, 1, 1}).gain == 16.0);
}

TEST_CASE("every third large frame is kept") {
    CHECK(keep_large_frame(0));
    CHECK_FALSE(keep_large_frame(1));
    CHECK_FALSE(keep_large_frame(2));
    CHECK(keep_large_frame(3));
}
