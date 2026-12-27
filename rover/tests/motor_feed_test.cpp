#include "net/motor_feed.hpp"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <string>
#include <thread>
#include <vector>

#include "fake_motors.hpp"
#include "net/unique_fd.hpp"

using namespace rover;
using namespace std::chrono_literals;

namespace {

// Reads until `count` lines arrived or a second passed.
std::vector<std::string> read_lines(MotorFeed& feed, MotorFeedClient& client, std::size_t count) {
    std::vector<std::string> lines;
    const auto deadline = std::chrono::steady_clock::now() + 1s;
    while (lines.size() < count && std::chrono::steady_clock::now() < deadline) {
        feed.poll();
        for (auto& line : client.read_lines()) lines.push_back(std::move(line));
        std::this_thread::sleep_for(5ms);
    }
    return lines;
}

// Connects a client and waits until the feed has accepted it.
void subscribe(MotorFeed& feed, MotorFeedClient& client) {
    const auto deadline = std::chrono::steady_clock::now() + 1s;
    while (feed.subscribers() == 0 && std::chrono::steady_clock::now() < deadline) {
        client.read_lines();
        feed.poll();
        std::this_thread::sleep_for(5ms);
    }
    REQUIRE(feed.subscribers() == 1);
    REQUIRE(client.connected());
}

std::uint16_t unused_port() {
    // Bind to a free port, then close it again: nobody listens there afterwards.
    UniqueFd fd(::socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0);
    socklen_t size = sizeof address;
    ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&address), &size);
    return ntohs(address.sin_port);
}

std::string ns_text(Clock::time_point t) {
    return std::to_string(
        std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count());
}

}  // namespace

TEST_CASE("format_motor_line") {
    const auto t = Clock::time_point(std::chrono::nanoseconds(1'500'000'000));
    CHECK(format_motor_line(t, {0.5, -1}) == "1500000000,0.500,-1.000\n");
}

TEST_CASE("a subscriber receives each change") {
    MotorFeed feed(0);
    MotorFeedClient client("127.0.0.1", feed.port());
    subscribe(feed, client);

    const auto t1 = Clock::now();
    feed.publish(t1, {0.25, 0.25});
    const auto t2 = Clock::now();
    feed.publish(t2, kStopped);

    CHECK(read_lines(feed, client, 2) ==
          std::vector<std::string>{ns_text(t1) + ",0.250,0.250", ns_text(t2) + ",0.000,0.000"});
}

TEST_CASE("ReportingMotors forwards first, then publishes") {
    MotorFeed feed(0);
    MotorFeedClient client("127.0.0.1", feed.port());
    subscribe(feed, client);
    FakeMotors inner;
    ReportingMotors motors(inner, feed);

    motors.set({1, -1});

    CHECK(inner.speeds == WheelSpeeds{1, -1});
    const auto lines = read_lines(feed, client, 1);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].ends_with(",1.000,-1.000"));
}

TEST_CASE("a subscriber that doesn't read is dropped and never blocks") {
    MotorFeed feed(0);
    UniqueFd lazy(::socket(AF_INET, SOCK_STREAM, 0));
    int small = 4096;
    ::setsockopt(lazy.get(), SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(feed.port());
    REQUIRE(::connect(lazy.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0);
    for (int i = 0; i < 100 && feed.subscribers() == 0; ++i) {
        feed.poll();
        std::this_thread::sleep_for(5ms);
    }
    REQUIRE(feed.subscribers() == 1);

    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100000; ++i) feed.publish(Clock::now(), {0.5, 0.5});

    CHECK(std::chrono::steady_clock::now() - start < 1s);
    CHECK(feed.subscribers() == 0);
}

TEST_CASE("a refused feed connection reports not connected") {
    MotorFeedClient client("127.0.0.1", unused_port());
    std::vector<std::string> lines;
    CHECK_NOTHROW(lines = client.read_lines());
    CHECK(lines.empty());
    std::this_thread::sleep_for(50ms);
    CHECK_NOTHROW(lines = client.read_lines());
    CHECK(lines.empty());
    CHECK_FALSE(client.connected());
}

TEST_CASE("a new subscriber first gets the current speeds") {
    MotorFeed feed(0);
    const auto t = Clock::now();
    feed.publish(t, {0.5, 0.5});  // before anyone listens
    MotorFeedClient client("127.0.0.1", feed.port());
    subscribe(feed, client);

    CHECK(read_lines(feed, client, 1) == std::vector<std::string>{ns_text(t) + ",0.500,0.500"});
}
