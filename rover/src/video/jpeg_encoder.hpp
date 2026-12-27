#pragma once

#include <cstdint>
#include <vector>

namespace rover::video {

// A YUV 4:2:0 picture in three planes, as libcamera delivers it. Rows can be
// longer than the picture (the strides), and the extra bytes are ignored.
struct Yuv420View {
    int width = 0;
    int height = 0;
    const std::uint8_t* y = nullptr;
    const std::uint8_t* u = nullptr;
    const std::uint8_t* v = nullptr;
    int y_stride = 0;
    int uv_stride = 0;
};

// Turns pictures into JPEG with libturbojpeg. Keep one per thread and reuse it.
class JpegEncoder {
public:
    JpegEncoder();
    ~JpegEncoder();

    JpegEncoder(const JpegEncoder&) = delete;
    JpegEncoder& operator=(const JpegEncoder&) = delete;

    // quality from 1 to 100. Throws std::runtime_error if libturbojpeg fails.
    std::vector<std::uint8_t> encode(const Yuv420View& frame, int quality);

private:
    void* handle_;
};

}  // namespace rover::video
