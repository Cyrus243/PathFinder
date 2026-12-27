#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "drive/drive_controller.hpp"
#include "hardware/simulated_motors.hpp"
#include "net/control_server.hpp"
#include "net/motor_feed.hpp"
#ifdef ROVER_HAS_LGPIO
#include "hardware/lgpio_motors.hpp"
#endif

namespace {

constexpr auto kTick = std::chrono::milliseconds(50);
constexpr std::string_view kUsage =
    "Usage: pathfinder-rover [options]\n"
    "  --port N       TCP port for the controllers (default 3000)\n"
    "  --motor-feed-port N  TCP port that reports the wheel speeds (default 3002)\n"
    "  --gpiochip N   GPIO chip the motors are on (default 0)\n"
    "  --simulate     print motor speeds instead of moving\n"
    "  --stop-motors  turn the motors off and exit\n"
    "  --help         show this help\n";

struct Options {
    std::uint16_t port = 3000;
    std::uint16_t motor_feed_port = 3002;
    int gpiochip = 0;
    bool simulate = false;
    bool stop_motors = false;
    bool help = false;
};

template <typename Number>
Number parse_number(std::string_view flag, std::string_view text) {
    Number value{};
    const auto* end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || parsed_to != end) {
        throw std::invalid_argument(std::string(flag) + " needs a number, not '" +
                                    std::string(text) + "'");
    }
    return value;
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        const auto value = [&]() -> std::string_view { return i + 1 < argc ? argv[++i] : ""; };
        if (flag == "--port") {
            options.port = parse_number<std::uint16_t>(flag, value());
        } else if (flag == "--motor-feed-port") {
            options.motor_feed_port = parse_number<std::uint16_t>(flag, value());
        } else if (flag == "--gpiochip") {
            options.gpiochip = parse_number<int>(flag, value());
        } else if (flag == "--simulate") {
            options.simulate = true;
        } else if (flag == "--stop-motors") {
            options.stop_motors = true;
        } else if (flag == "--help") {
            options.help = true;
        } else {
            throw std::invalid_argument("Unknown option '" + std::string(flag) + "'");
        }
    }
    return options;
}

std::unique_ptr<rover::Motors> make_motors(const Options& options) {
    if (options.simulate) return std::make_unique<rover::SimulatedMotors>();
#ifdef ROVER_HAS_LGPIO
    return std::make_unique<rover::LgpioMotors>(options.gpiochip);
#else
    throw std::runtime_error("Built without lgpio, so only --simulate works");
#endif
}

volatile std::sig_atomic_t stop_requested = 0;

void request_stop(int) {
    stop_requested = 1;
}

void run(const Options& options) {
    const auto motors = make_motors(options);
    if (options.stop_motors) {
        motors->set(rover::kStopped);
        return;
    }

    rover::MotorFeed feed(options.motor_feed_port);
    rover::ReportingMotors reporting(*motors, feed);
    rover::DriveController controller(reporting);
    rover::ControlServer server(options.port, controller);
    std::cout << "Waiting for controllers on port " << server.port() << ", motor feed on port "
              << feed.port() << std::endl;
    while (!stop_requested) {
        server.poll(kTick);
        feed.poll();
        controller.tick(rover::Clock::now());
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, request_stop);
    std::signal(SIGTERM, request_stop);
    std::signal(SIGHUP, request_stop);
    std::signal(SIGPIPE, SIG_IGN);  // a lost controller is not fatal

    try {
        const Options options = parse_options(argc, argv);
        if (options.help) {
            std::cout << kUsage;
        } else {
            run(options);
        }
    } catch (const std::invalid_argument& e) {
        std::cerr << e.what() << "\n" << kUsage;
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
}
