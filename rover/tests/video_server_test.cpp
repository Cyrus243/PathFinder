#include "net/video_server.hpp"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "net/unique_fd.hpp"
#include "video/video_protocol.hpp"

using namespace rover;
using namespace std::chrono_literals;

namespace {

UniqueFd connect_to(std::uint16_t port, int receive_buffer = 0) {
    UniqueFd fd(::socket(AF_INET, SOCK_STREAM, 0));
    if (receive_buffer > 0)
        ::setsockopt(fd.get(), SOL_SOCKET, SO_RCVBUF, &receive_buffer, sizeof receive_buffer);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    REQUIRE(::connect(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0);
    return fd;
}

void wait_for_viewers(VideoServer& server, std::size_t count) {
    for (int i = 0; i < 200 && server.viewers() < count; ++i) {
        server.poll();
        std::this_thread::sleep_for(5ms);
    }
    REQUIRE(server.viewers() == count);
}

// Reads whatever has arrived within `wait`.
std::vector<std::uint8_t> read_available(const UniqueFd& fd, std::chrono::milliseconds wait) {
    ::fcntl(fd.get(), F_SETFL, ::fcntl(fd.get(), F_GETFL) | O_NONBLOCK);
    std::vector<std::uint8_t> out;
    std::vector<std::uint8_t> buffer(64 * 1024);
    const auto deadline = std::chrono::steady_clock::now() + wait;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto count = ::recv(fd.get(), buffer.data(), buffer.size(), 0);
        if (count > 0) {
            out.insert(out.end(), buffer.begin(), buffer.begin() + count);
        } else if (count == 0) {
            break;
        } else {
            std::this_thread::sleep_for(2ms);
        }
    }
    return out;
}

struct Message {
    std::uint8_t type;
    std::vector<std::uint8_t> payload;
};

// Splits a byte stream into messages; a cut-off message at the end is left out.
std::vector<Message> split(const std::vector<std::uint8_t>& bytes) {
    std::vector<Message> messages;
    std::size_t at = 0;
    while (at + 5 <= bytes.size()) {
        const std::size_t length = std::size_t{bytes[at + 1]} << 24 | std::size_t{bytes[at + 2]} << 16 |
                                   std::size_t{bytes[at + 3]} << 8 | bytes[at + 4];
        if (at + 5 + length > bytes.size()) break;
        messages.push_back({bytes[at], {bytes.begin() + static_cast<long>(at + 5),
                                        bytes.begin() + static_cast<long>(at + 5 + length)}});
        at += 5 + length;
    }
    return messages;
}

std::uint32_t seq_of(const Message& m) {
    return std::uint32_t{m.payload[0]} << 24 | std::uint32_t{m.payload[1]} << 16 |
           std::uint32_t{m.payload[2]} << 8 | m.payload[3];
}

}  // namespace

TEST_CASE("a viewer receives frames and sends commands") {
    VideoServer server(0);
    const auto viewer = connect_to(server.port());
    wait_for_viewers(server, 1);

    const std::vector<std::uint8_t> jpeg{0xFF, 0xD8};
    const auto frame = video::encode_frame(1, 2, jpeg);
    server.send_frame(frame);
    CHECK(read_available(viewer, 200ms) == frame);

    REQUIRE(::send(viewer.get(), "R", 1, 0) == 1);
    std::vector<video::ViewerCommand> commands;
    for (int i = 0; i < 100 && commands.empty(); ++i) {
        commands = server.poll();
        std::this_thread::sleep_for(5ms);
    }
    CHECK(commands == std::vector{video::ViewerCommand::StartRecording});
}

TEST_CASE("a viewer that doesn't read misses frames and never blocks") {
    VideoServer server(0);
    const auto lazy = connect_to(server.port(), 4096);
    const auto keen = connect_to(server.port());
    wait_for_viewers(server, 2);

    std::vector<std::uint8_t> keen_bytes;
    std::atomic<bool> done = false;
    std::thread reader([&] {
        std::vector<std::uint8_t> buffer(256 * 1024);
        while (!done) {
            const auto count = ::recv(keen.get(), buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (count > 0) keen_bytes.insert(keen_bytes.end(), buffer.begin(), buffer.begin() + count);
            else std::this_thread::sleep_for(1ms);
        }
    });

    const std::vector<std::uint8_t> jpeg(50 * 1024, 0xAB);
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t seq = 0; seq < 300; ++seq) {
        server.send_frame(video::encode_frame(seq, seq, jpeg));
        server.poll();
        std::this_thread::sleep_for(1ms);
    }
    const auto took = std::chrono::steady_clock::now() - start;
    for (int i = 0; i < 50; ++i) {  // let the keen viewer finish what's on its way
        server.poll();
        std::this_thread::sleep_for(2ms);
    }
    done = true;
    reader.join();

    CHECK(took < 2s);
    CHECK(server.viewers() == 2);

    const auto keen_frames = split(keen_bytes);
    const auto lazy_frames = split(read_available(lazy, 300ms));
    CHECK(keen_frames.size() >= 150);
    CHECK(lazy_frames.size() < keen_frames.size());
    for (const auto* frames : {&keen_frames, &lazy_frames}) {
        for (std::size_t i = 0; i < frames->size(); ++i) {
            CHECK((*frames)[i].payload.size() == 12 + jpeg.size());  // whole frames only
            if (i > 0) CHECK(seq_of((*frames)[i]) > seq_of((*frames)[i - 1]));
        }
    }
}

TEST_CASE("a viewer that vanishes mid-frame is dropped without error") {
    VideoServer server(0);
    {
        const auto viewer = connect_to(server.port(), 4096);
        wait_for_viewers(server, 1);
        server.send_frame(video::encode_frame(0, 0, std::vector<std::uint8_t>(1024 * 1024, 1)));
    }  // closed with most of the frame unsent

    for (int i = 0; i < 100 && server.viewers() > 0; ++i) {
        CHECK_NOTHROW(server.poll());
        CHECK_NOTHROW(server.send_frame(video::encode_frame(1, 1, std::vector<std::uint8_t>(10, 1))));
        std::this_thread::sleep_for(5ms);
    }
    CHECK(server.viewers() == 0);
}

TEST_CASE("a third viewer replaces the oldest") {
    // A viewer whose Wi-Fi dropped keeps its slot until TCP gives up, which can
    // take minutes: the viewer reconnecting must not be locked out.
    VideoServer server(0);
    const auto first = connect_to(server.port());
    wait_for_viewers(server, 1);
    const auto second = connect_to(server.port());
    wait_for_viewers(server, 2);
    const auto third = connect_to(server.port());
    for (int i = 0; i < 20; ++i) {
        server.poll();
        std::this_thread::sleep_for(5ms);
    }
    CHECK(server.viewers() == 2);
    timeval limit{1, 0};
    ::setsockopt(first.get(), SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    char byte = 0;
    CHECK(::recv(first.get(), &byte, 1, 0) == 0);  // closed by the server

    const auto frame = video::encode_frame(1, 2, std::vector<std::uint8_t>{0xFF, 0xD8});
    server.send_frame(frame);
    CHECK(read_available(third, 200ms) == frame);
    CHECK(read_available(second, 200ms) == frame);
}

TEST_CASE("status messages reach a viewer that is behind on frames") {
    VideoServer server(0);
    const auto viewer = connect_to(server.port(), 4096);
    wait_for_viewers(server, 1);
    server.send_frame(video::encode_frame(0, 0, std::vector<std::uint8_t>(200 * 1024, 1)));
    server.send_status(video::encode_status({}));

    std::vector<std::uint8_t> bytes;
    for (int i = 0; i < 200; ++i) {
        server.poll();
        const auto more = read_available(viewer, 5ms);
        bytes.insert(bytes.end(), more.begin(), more.end());
    }
    const auto messages = split(bytes);
    REQUIRE(messages.size() == 2);
    CHECK(messages[1].type == 2);
}
