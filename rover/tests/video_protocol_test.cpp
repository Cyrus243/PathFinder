#include "video/video_protocol.hpp"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace rover::video;

TEST_CASE("frame message layout") {
    const std::vector<std::uint8_t> jpeg{0xFF, 0xD8, 0xFF, 0xD9};
    const auto m = encode_frame(7, 0x0102030405060708, jpeg);
    CHECK(m == std::vector<std::uint8_t>{1, 0, 0, 0, 16, 0, 0, 0, 7,
                                         1, 2, 3, 4, 5, 6, 7, 8, 0xFF, 0xD8, 0xFF, 0xD9});
}

TEST_CASE("status message is JSON") {
    const auto m = encode_status({true, "2026-12-27_10-00-00", 1.5, 15, 0, false, "disk \"full\""});
    CHECK(m[0] == 2);
    const std::string json(m.begin() + 5, m.end());
    CHECK(json ==
          R"({"recording":true,"folder":"2026-12-27_10-00-00","seconds":1.5,"large_frames":15,"dropped":0,"motors":false,"error":"disk \"full\""})");
    CHECK(m[1] == 0);
    CHECK(m[2] == 0);
    CHECK(static_cast<std::size_t>(m[3] << 8 | m[4]) == json.size());
}

TEST_CASE("status strings escape backslashes") {
    const auto m = encode_status({false, "", 0, 0, 0, true, R"(C:\x)"});
    CHECK(std::string(m.begin() + 5, m.end()).ends_with(R"("error":"C:\\x"})"));
}

TEST_CASE("viewer commands") {
    const std::vector<std::uint8_t> bytes{'R', 'x', 'S', 'L'};
    CHECK(decode_commands(bytes) == std::vector{ViewerCommand::StartRecording,
                                                ViewerCommand::StopRecording, ViewerCommand::Relock});
}
