#include "net/control_server.hpp"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <optional>
#include <string>
#include <vector>

#include "fake_motors.hpp"

using namespace rover;
using namespace std::chrono_literals;

namespace {

const std::vector<std::uint8_t> kForward{8, 0xFF, 1, 2, 3, 0, 0, 6 << 3 | 7, 0};

UniqueFd connect_to(std::uint16_t port) {
    UniqueFd fd(::socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    REQUIRE(::connect(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0);
    return fd;
}

void send_forward(const UniqueFd& fd) {
    REQUIRE(::send(fd.get(), kForward.data(), kForward.size(), 0) ==
            static_cast<ssize_t>(kForward.size()));
}

struct Setup {
    FakeMotors motors;
    DriveController controller{motors};
    std::optional<ControlServer> server{std::in_place, std::uint16_t{0}, controller};
};

}  // namespace

TEST_CASE_FIXTURE(Setup, "a controller drives over TCP, and leaving stops the rover") {
    // Twice, because the server must outlive its first controller.
    for (int i = 0; i < 2; ++i) {
        auto client = connect_to(server->port());
        server->poll(1s);
        send_forward(client);
        server->poll(1s);
        CHECK_FALSE(motors.stopped());

        client = UniqueFd{};
        server->poll(1s);
        CHECK(motors.stopped());
    }
}

TEST_CASE_FIXTURE(Setup, "two controllers can be connected at once") {
    const auto first = connect_to(server->port());
    server->poll(1s);
    const auto second = connect_to(server->port());
    server->poll(1s);

    send_forward(first);
    server->poll(1s);
    CHECK(motors.stopped());
    send_forward(second);
    server->poll(1s);
    CHECK_FALSE(motors.stopped());
}

TEST_CASE_FIXTURE(Setup, "controllers are told when the rover shuts down") {
    const auto client = connect_to(server->port());
    server->poll(1s);
    server.reset();

    char buffer[16];
    const auto count = ::recv(client.get(), buffer, sizeof buffer, 0);
    REQUIRE(count > 0);
    CHECK(std::string(buffer, static_cast<std::size_t>(count)) == "quit\n");
}
