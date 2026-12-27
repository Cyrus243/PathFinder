#include "video/jpeg_encoder.hpp"

#include <doctest/doctest.h>
#include <turbojpeg.h>

#include <vector>

using namespace rover::video;

TEST_CASE("encodes a padded grey frame") {
    constexpr int kWidth = 768, kHeight = 432, kYStride = 832, kUvStride = 416;
    // Padding is 0, the picture is 128: a mix-up of stride and width would show.
    std::vector<std::uint8_t> y(kYStride * kHeight, 0), u(kUvStride * kHeight / 2, 0),
        v(kUvStride * kHeight / 2, 0);
    for (int row = 0; row < kHeight; ++row)
        for (int col = 0; col < kWidth; ++col) y[static_cast<std::size_t>(row * kYStride + col)] = 128;
    for (int row = 0; row < kHeight / 2; ++row)
        for (int col = 0; col < kWidth / 2; ++col) {
            u[static_cast<std::size_t>(row * kUvStride + col)] = 128;
            v[static_cast<std::size_t>(row * kUvStride + col)] = 128;
        }
    const Yuv420View frame{kWidth, kHeight, y.data(), u.data(), v.data(), kYStride, kUvStride};

    JpegEncoder encoder;
    const auto jpeg = encoder.encode(frame, 75);

    REQUIRE(jpeg.size() > 2);
    CHECK(jpeg[0] == 0xFF);
    CHECK(jpeg[1] == 0xD8);

    tjhandle decoder = tjInitDecompress();
    int width = 0, height = 0, subsampling = 0, colourspace = 0;
    REQUIRE(tjDecompressHeader3(decoder, jpeg.data(), static_cast<unsigned long>(jpeg.size()), &width,
                                &height, &subsampling, &colourspace) == 0);
    std::vector<std::uint8_t> grey(static_cast<std::size_t>(width * height));
    REQUIRE(tjDecompress2(decoder, jpeg.data(), static_cast<unsigned long>(jpeg.size()), grey.data(),
                          width, 0, height, TJPF_GRAY, 0) == 0);
    tjDestroy(decoder);
    CHECK(width == kWidth);
    CHECK(height == kHeight);
    CHECK(grey[static_cast<std::size_t>(width * height - 1)] == doctest::Approx(128).epsilon(0.02));
}
