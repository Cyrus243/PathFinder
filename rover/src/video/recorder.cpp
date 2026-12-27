#include "video/recorder.hpp"

#include <array>
#include <cstdio>
#include <ctime>
#include <stdexcept>

namespace rover::video {
namespace fs = std::filesystem;
namespace {

std::string frame_file(const char* stream, std::uint32_t seq) {
    std::array<char, 32> name{};
    std::snprintf(name.data(), name.size(), "%s/%06u.jpg", stream, seq);
    return name.data();
}

void check_stream(const std::ostream& stream, const std::string& what) {
    if (!stream) throw std::runtime_error("Can't write " + what);
}

}  // namespace

std::string folder_name_for(std::chrono::system_clock::time_point t) {
    const std::time_t time = std::chrono::system_clock::to_time_t(t);
    std::tm local{};
    localtime_r(&time, &local);
    std::array<char, 32> name{};
    std::strftime(name.data(), name.size(), "%Y-%m-%d_%H-%M-%S", &local);
    return name.data();
}

Recorder::Recorder(fs::path root, std::function<void()> before_each_write)
    : root_(std::move(root)), before_each_write_(std::move(before_each_write)),
      writer_([this] { run(); }) {}

Recorder::~Recorder() {
    stop();
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    changed_.notify_all();
    writer_.join();
}

std::string Recorder::start(std::string folder_name, const std::string& camera_json,
                            const std::string& first_motor_line) {
    std::lock_guard lock(mutex_);
    if (recording_) return folder_;

    const std::string base = folder_name;
    for (int n = 2; fs::exists(root_ / folder_name); ++n) {
        folder_name = base;
        folder_name += '_';
        folder_name += std::to_string(n);
    }
    const fs::path folder = root_ / folder_name;
    try {
        fs::create_directories(folder / "small");
        fs::create_directories(folder / "large");
        std::ofstream camera(folder / "camera.json", std::ios::binary);
        camera << camera_json;
        check_stream(camera, "camera.json");
        frames_csv_ = std::ofstream(folder / "frames.csv", std::ios::binary);
        frames_csv_ << "seq,sensor_ns,stream,file\n";
        check_stream(frames_csv_, "frames.csv");
        motors_csv_ = std::ofstream(folder / "motors.csv", std::ios::binary);
        motors_csv_ << "ns,left,right\n";
        if (!first_motor_line.empty()) motors_csv_ << first_motor_line << '\n';
        check_stream(motors_csv_, "motors.csv");
    } catch (const std::exception& e) {
        error_ = e.what();
        return "";
    }

    folder_ = std::move(folder_name);
    error_.clear();
    large_frames_ = 0;
    dropped_ = 0;
    started_ = std::chrono::steady_clock::now();
    recording_ = true;
    return folder_;
}

void Recorder::stop() {
    std::unique_lock lock(mutex_);
    recording_ = false;
    changed_.wait(lock, [&] { return queue_.empty() && !busy_; });
    frames_csv_.close();
    motors_csv_.close();
}

bool Recorder::recording() const {
    std::lock_guard lock(mutex_);
    return recording_;
}

void Recorder::add_small(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg) {
    add_frame(Item::Kind::Small, seq, sensor_ns, std::move(jpeg));
}

void Recorder::add_large(std::uint32_t seq, std::uint64_t sensor_ns, std::vector<std::uint8_t> jpeg) {
    add_frame(Item::Kind::Large, seq, sensor_ns, std::move(jpeg));
}

void Recorder::add_frame(Item::Kind kind, std::uint32_t seq, std::uint64_t sensor_ns,
                         std::vector<std::uint8_t> jpeg) {
    {
        std::lock_guard lock(mutex_);
        if (!recording_) return;
        if (queued_frames_ >= kQueueLimit) {
            ++dropped_;
            return;
        }
        if (kind == Item::Kind::Large) ++large_frames_;
        ++queued_frames_;
        queue_.push_back({kind, seq, sensor_ns, std::move(jpeg)});
    }
    changed_.notify_all();
}

void Recorder::add_motor_line(const std::string& line) {
    {
        std::lock_guard lock(mutex_);
        if (!recording_) return;
        queue_.push_back({Item::Kind::Motors, 0, 0, {line.begin(), line.end()}});
    }
    changed_.notify_all();
}

Status Recorder::status(bool motors_connected) const {
    std::lock_guard lock(mutex_);
    Status status;
    status.recording = recording_;
    status.folder = folder_;
    if (recording_) {
        status.seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    }
    status.large_frames = large_frames_;
    status.dropped = dropped_;
    status.motors = motors_connected;
    status.error = error_;
    return status;
}

void Recorder::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [&] { return quit_ || !queue_.empty(); });
        if (queue_.empty()) return;  // quit_, and nothing left to write

        Item item = std::move(queue_.front());
        queue_.pop_front();
        if (item.kind != Item::Kind::Motors) --queued_frames_;
        busy_ = true;
        lock.unlock();

        std::string failure;
        try {
            if (before_each_write_) before_each_write_();
            write(item);
        } catch (const std::exception& e) {
            failure = e.what();
        }

        lock.lock();
        busy_ = false;
        if (!failure.empty()) {
            error_ = failure;
            recording_ = false;
            queue_.clear();
            queued_frames_ = 0;
        }
        changed_.notify_all();
    }
}

void Recorder::write(const Item& item) {
    if (item.kind == Item::Kind::Motors) {
        motors_csv_.write(reinterpret_cast<const char*>(item.bytes.data()),
                          static_cast<std::streamsize>(item.bytes.size()));
        motors_csv_ << '\n';
        check_stream(motors_csv_, "motors.csv");
        return;
    }

    const char* stream = item.kind == Item::Kind::Small ? "small" : "large";
    const std::string file = frame_file(stream, item.seq);
    const fs::path folder = root_ / folder_;  // folder_ only changes while the writer is idle
    std::ofstream jpeg(folder / file, std::ios::binary);
    jpeg.write(reinterpret_cast<const char*>(item.bytes.data()),
               static_cast<std::streamsize>(item.bytes.size()));
    check_stream(jpeg, file);
    frames_csv_ << item.seq << ',' << item.sensor_ns << ',' << stream << ',' << file << '\n';
    check_stream(frames_csv_, "frames.csv");
}

}  // namespace rover::video
