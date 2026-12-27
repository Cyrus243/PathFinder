#pragma once

#include <cstdint>

namespace rover::video {

// The camera's light settings, as reported by it and as locked.
struct Exposure {
    int exposure_us = 0;
    double gain = 1;
    double red_gain = 1;   // white balance
    double blue_gain = 1;

    bool operator==(const Exposure&) const = default;
};

// The settings to lock, from what automatic exposure settled on. A long exposure
// blurs while driving, so it is shortened to max_exposure_us and the gain raised
// to keep the same brightness, up to max_gain.
Exposure lock_exposure(Exposure settled, int max_exposure_us = 10000, double max_gain = 16.0);

// Whether to record the large picture of this frame: one in `every`, starting with the first.
bool keep_large_frame(std::uint64_t frames_since_start, int every = 3);

}  // namespace rover::video
