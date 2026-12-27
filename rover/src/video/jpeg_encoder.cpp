#include "video/jpeg_encoder.hpp"

#include <turbojpeg.h>

#include <stdexcept>
#include <string>

namespace rover::video {

JpegEncoder::JpegEncoder() : handle_(tjInitCompress()) {
    if (handle_ == nullptr) throw std::runtime_error("Can't start the JPEG encoder");
}

JpegEncoder::~JpegEncoder() {
    tjDestroy(handle_);
}

std::vector<std::uint8_t> JpegEncoder::encode(const Yuv420View& frame, int quality) {
    const unsigned char* planes[3] = {frame.y, frame.u, frame.v};
    const int strides[3] = {frame.y_stride, frame.uv_stride, frame.uv_stride};
    unsigned char* jpeg = nullptr;
    unsigned long size = 0;
    if (tjCompressFromYUVPlanes(handle_, planes, frame.width, strides, frame.height, TJSAMP_420, &jpeg,
                                &size, quality, TJFLAG_FASTDCT) != 0) {
        const std::string reason = tjGetErrorStr2(handle_);
        tjFree(jpeg);
        throw std::runtime_error("JPEG encoding failed: " + reason);
    }
    std::vector<std::uint8_t> out(jpeg, jpeg + size);
    tjFree(jpeg);
    return out;
}

}  // namespace rover::video
