#include "video/exposure.hpp"

#include <algorithm>

namespace rover::video {

Exposure lock_exposure(Exposure settled, int max_exposure_us, double max_gain) {
    if (settled.exposure_us > max_exposure_us) {
        settled.gain = std::min(settled.gain * settled.exposure_us / max_exposure_us, max_gain);
        settled.exposure_us = max_exposure_us;
    }
    return settled;
}

bool keep_large_frame(std::uint64_t frames_since_start, int every) {
    return frames_since_start % static_cast<std::uint64_t>(every) == 0;
}

}  // namespace rover::video
