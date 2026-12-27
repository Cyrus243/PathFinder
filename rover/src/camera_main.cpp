// pathfinder-camera: live video for the viewers, and recordings on the Pi.
// Runs beside pathfinder-rover as its own process, so the camera can never delay
// a stop command.

#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "camera/libcamera_source.hpp"
#include "net/motor_feed.hpp"
#include "net/video_server.hpp"
#include "video/exposure.hpp"
#include "video/jpeg_encoder.hpp"
#include "video/recorder.hpp"
#include "video/stall_watch.hpp"
#include "video/video_protocol.hpp"

namespace {

constexpr int kSettleFrames = 60;  // 2 seconds of automatic exposure before locking
constexpr int kSmallQuality = 75;
constexpr int kLargeQuality = 90;
constexpr auto kStatusInterval = std::chrono::seconds(1);

constexpr std::string_view kUsage =
    "Usage: pathfinder-camera [options]\n"
    "  --video-port N        TCP port for viewers (default 3001)\n"
    "  --motor-feed HOST:N   the rover's motor feed (default 127.0.0.1:3002)\n"
    "  --recordings DIR      where recordings go (default ~/recordings)\n"
    "  --lens-position D     focus, in dioptres: 1 / distance in metres (default 1.0)\n"
    "  --help                show this help\n";

struct Options {
    std::uint16_t video_port = 3001;
    std::string motor_host = "127.0.0.1";
    std::uint16_t motor_port = 3002;
    std::filesystem::path recordings;
    double lens_position = 1.0;
    bool help = false;
};

template <typename Number>
Number parse_number(std::string_view flag, std::string_view text) {
    Number value{};
    const auto* end = text.data() + text.size();
    const auto [parsed_to, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || parsed_to != end) {
        throw std::invalid_argument(std::string(flag) + " needs a number, not '" + std::string(text) + "'");
    }
    return value;
}

Options parse_options(int argc, char** argv) {
    Options options;
    const char* home = std::getenv("HOME");
    options.recordings = std::filesystem::path(home ? home : ".") / "recordings";
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        const auto value = [&]() -> std::string_view { return i + 1 < argc ? argv[++i] : ""; };
        if (flag == "--video-port") {
            options.video_port = parse_number<std::uint16_t>(flag, value());
        } else if (flag == "--motor-feed") {
            const auto text = value();
            const auto colon = text.rfind(':');
            if (colon == std::string_view::npos) throw std::invalid_argument("--motor-feed needs HOST:PORT");
            options.motor_host = std::string(text.substr(0, colon));
            options.motor_port = parse_number<std::uint16_t>(flag, text.substr(colon + 1));
        } else if (flag == "--recordings") {
            options.recordings = std::string(value());
        } else if (flag == "--lens-position") {
            options.lens_position = parse_number<double>(flag, value());
        } else if (flag == "--help") {
            options.help = true;
        } else {
            throw std::invalid_argument("Unknown option '" + std::string(flag) + "'");
        }
    }
    return options;
}

volatile std::sig_atomic_t stop_requested = 0;

void request_stop(int) {
    stop_requested = 1;
}

void run(const Options& options) {
    using namespace rover;
    std::filesystem::create_directories(options.recordings);

    camera::LibcameraSource source(options.lens_position);
    std::cout << "Camera: " << source.describe();
    VideoServer server(options.video_port);
    MotorFeedClient motors(options.motor_host, options.motor_port);
    video::Recorder recorder(options.recordings);
    video::JpegEncoder encoder;
    std::cout << "Waiting for viewers on port " << server.port() << ", recordings in "
              << options.recordings.string() << std::endl;

    int frames_since_auto = 0;
    bool locked = false;
    video::Exposure latest;
    std::uint64_t frames_since_recording = 0;
    bool was_recording = false;
    std::string last_motor_line;  // the speed in effect, for the start of a recording
    auto next_status = std::chrono::steady_clock::now();
    video::StallWatch stall_watch(std::chrono::steady_clock::now());

    while (!stop_requested) {
        if (const auto frame = source.next(std::chrono::milliseconds(50))) {
            stall_watch.frame(std::chrono::steady_clock::now());
            const auto small = encoder.encode(frame->small, kSmallQuality);
            server.send_frame(video::encode_frame(frame->seq, frame->sensor_ns, small));
            if (recorder.recording()) {
                if (video::keep_large_frame(frames_since_recording)) {
                    recorder.add_large(frame->seq, frame->sensor_ns, encoder.encode(frame->large, kLargeQuality));
                }
                recorder.add_small(frame->seq, frame->sensor_ns, small);
                ++frames_since_recording;
            }
            latest = frame->metadata;
            source.release();

            if (!locked && ++frames_since_auto >= kSettleFrames) {
                const auto lock = video::lock_exposure(latest);
                source.set_exposure(lock);
                locked = true;
                std::cout << "Locked exposure: " << lock.exposure_us << " us, gain " << lock.gain
                          << " (measured " << latest.exposure_us << " us, gain " << latest.gain << ")"
                          << std::endl;
            }
        }

        for (const auto command : server.poll()) {
            switch (command) {
                case video::ViewerCommand::StartRecording:
                    if (!recorder.recording()) {
                        frames_since_recording = 0;
                        const auto folder =
                            recorder.start(video::folder_name_for(std::chrono::system_clock::now()),
                                           source.describe(), last_motor_line);
                        if (folder.empty()) {
                            std::cerr << "Can't start recording: " << recorder.status(false).error << std::endl;
                        }
                    }
                    break;
                case video::ViewerCommand::StopRecording:
                    recorder.stop();
                    break;
                case video::ViewerCommand::Relock:
                    source.set_auto_exposure();
                    locked = false;
                    frames_since_auto = 0;
                    std::cout << "Measuring the light again" << std::endl;
                    break;
            }
        }

        // Read the feed even when not recording, so the rover never sees us fall behind.
        for (const auto& line : motors.read_lines()) {
            recorder.add_motor_line(line);
            last_motor_line = line;
        }
        if (!motors.connected()) last_motor_line.clear();  // the rover stopped: speed unknown

        const bool recording = recorder.recording();
        if (recording != was_recording) {
            const auto status = recorder.status(motors.connected());
            if (recording) {
                std::cout << "Recording to " << (options.recordings / status.folder).string()
                          << (status.motors ? "" : " (no motor feed)") << std::endl;
            } else {
                std::cout << "Recording stopped: " << status.large_frames << " large frames, " << status.dropped
                          << " dropped" << (status.error.empty() ? "" : ", error: " + status.error) << std::endl;
            }
            was_recording = recording;
        }

        const auto now = std::chrono::steady_clock::now();
        if (stall_watch.stalled(now)) {
            recorder.stop();  // keep what was recorded
            throw std::runtime_error("The camera stopped delivering frames (check the cable)");
        }
        if (now >= next_status) {
            server.send_status(video::encode_status(recorder.status(motors.connected())));
            next_status = now + kStatusInterval;
        }
    }
    recorder.stop();
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, request_stop);
    std::signal(SIGTERM, request_stop);
    std::signal(SIGHUP, request_stop);
    std::signal(SIGPIPE, SIG_IGN);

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
