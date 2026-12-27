#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "video/exposure.hpp"
#include "video/jpeg_encoder.hpp"

namespace rover::camera {

// One moment from the camera, in two sizes.
struct CapturedFrame {
    std::uint32_t seq = 0;        // counts from 0 when the camera starts
    std::uint64_t sensor_ns = 0;  // when it was taken, on the steady (monotonic) clock
    video::Yuv420View small;      // 768x432, for live view and SLAM
    video::Yuv420View large;      // 2304x1296, for the 3D model
    video::Exposure metadata;     // the light settings it was taken with
};

// The Camera Module 3 through libcamera, at 30 frames a second with fixed focus.
// libcamera works on its own thread; everything here runs on the caller's.
class LibcameraSource {
public:
    static constexpr int kSmallWidth = 768, kSmallHeight = 432;
    static constexpr int kLargeWidth = 2304, kLargeHeight = 1296;

    // lens_position in dioptres (1 / distance in metres). Throws std::runtime_error
    // if there is no camera or it can't be set up.
    explicit LibcameraSource(double lens_position);
    ~LibcameraSource();

    LibcameraSource(const LibcameraSource&) = delete;
    LibcameraSource& operator=(const LibcameraSource&) = delete;

    // The next frame, or nothing within max_wait. Call release() when done with it:
    // its pictures stay valid until then.
    std::optional<CapturedFrame> next(std::chrono::milliseconds max_wait);
    void release();

    // Lock these settings, from the next frame on.
    void set_exposure(const video::Exposure& exposure);
    // Let exposure and white balance follow the light again.
    void set_auto_exposure();

    // How the camera is set up, as JSON, for a recording's camera.json.
    std::string describe() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace rover::camera
