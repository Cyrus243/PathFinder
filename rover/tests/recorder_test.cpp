#include "video/recorder.hpp"

#include <doctest/doctest.h>
#include <sys/stat.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <random>
#include <sstream>
#include <thread>

using namespace rover::video;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

struct TempDir {
    fs::path path = fs::temp_directory_path() /
                    ("recorder-test-" + std::to_string(std::random_device{}()));
    TempDir() { fs::create_directories(path); }
    ~TempDir() {
        std::error_code ignored;
        fs::permissions(path, fs::perms::owner_all, fs::perm_options::add, ignored);
        for (const auto& entry : fs::recursive_directory_iterator(path, ignored))
            fs::permissions(entry.path(), fs::perms::owner_all, fs::perm_options::add, ignored);
        fs::remove_all(path, ignored);
    }
};

std::string read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

const std::vector<std::uint8_t> kJpeg{0xFF, 0xD8};

}  // namespace

TEST_CASE("a recording has its frames, index and motors") {
    TempDir root;
    Recorder recorder(root.path);

    CHECK(recorder.start("r1", "{}") == "r1");
    recorder.add_small(0, 100, kJpeg);
    recorder.add_large(0, 100, kJpeg);
    recorder.add_motor_line("100,0.500,0.500");
    recorder.stop();

    const auto folder = root.path / "r1";
    CHECK(read_file(folder / "small" / "000000.jpg") == std::string("\xFF\xD8"));
    CHECK(read_file(folder / "large" / "000000.jpg") == std::string("\xFF\xD8"));
    CHECK(read_file(folder / "camera.json") == "{}");
    CHECK(read_file(folder / "frames.csv") ==
          "seq,sensor_ns,stream,file\n0,100,small,small/000000.jpg\n0,100,large,large/000000.jpg\n");
    CHECK(read_file(folder / "motors.csv") == "ns,left,right\n100,0.500,0.500\n");
    CHECK_FALSE(recorder.recording());
    CHECK(recorder.status(true).large_frames == 1);
}

TEST_CASE("start while recording keeps the same folder") {
    TempDir root;
    Recorder recorder(root.path);
    CHECK(recorder.start("a", "{}") == "a");
    CHECK(recorder.start("b", "{}") == "a");
    recorder.stop();
    CHECK_FALSE(fs::exists(root.path / "b"));
}

TEST_CASE("stop while not recording does nothing") {
    TempDir root;
    Recorder recorder(root.path);
    CHECK_NOTHROW(recorder.stop());
    CHECK(fs::is_empty(root.path));
}

TEST_CASE("frames added while not recording are ignored") {
    TempDir root;
    Recorder recorder(root.path);
    recorder.add_small(0, 100, kJpeg);
    recorder.start("r", "{}");
    recorder.stop();
    CHECK(fs::is_empty(root.path / "r" / "small"));
}

TEST_CASE("a full queue drops frames and counts them") {
    TempDir root;
    std::promise<void> entered, release;
    auto released = release.get_future().share();
    bool first = true;
    Recorder recorder(root.path, [&] {
        if (!first) return;
        first = false;
        entered.set_value();
        released.wait();
    });
    recorder.start("r", "{}");
    recorder.add_small(0, 0, kJpeg);
    REQUIRE(entered.get_future().wait_for(1s) == std::future_status::ready);

    for (std::uint32_t i = 1; i <= Recorder::kQueueLimit + 5; ++i) recorder.add_small(i, i, kJpeg);

    CHECK(recorder.status(false).dropped == 5);
    release.set_value();
    recorder.stop();
}

TEST_CASE("a write failure stops the recording and reports it") {
    TempDir root;
    Recorder recorder(root.path);
    recorder.start("r", "{}");
    fs::permissions(root.path / "r" / "small", fs::perms::owner_read | fs::perms::owner_exec);

    recorder.add_small(0, 100, kJpeg);

    for (int i = 0; i < 100 && recorder.recording(); ++i) std::this_thread::sleep_for(10ms);
    CHECK_FALSE(recorder.recording());
    CHECK_FALSE(recorder.status(false).error.empty());
}

TEST_CASE("status reports the folder and motors") {
    TempDir root;
    Recorder recorder(root.path);
    recorder.start("r", "{}");
    const auto status = recorder.status(true);
    CHECK(status.recording);
    CHECK(status.folder == "r");
    CHECK(status.motors);
    CHECK(status.error.empty());
    recorder.stop();
}

TEST_CASE("folder names are the local date and time") {
    std::tm when{};
    when.tm_year = 2026 - 1900;
    when.tm_mon = 11;
    when.tm_mday = 27;
    when.tm_hour = 9;
    when.tm_min = 5;
    when.tm_sec = 3;
    when.tm_isdst = -1;
    const auto t = std::chrono::system_clock::from_time_t(std::mktime(&when));
    CHECK(folder_name_for(t) == "2026-12-27_09-05-03");
}

TEST_CASE("a second recording in the same second gets its own folder") {
    TempDir root;
    Recorder recorder(root.path);
    CHECK(recorder.start("r", "{}") == "r");
    recorder.stop();
    CHECK(recorder.start("r", "{}") == "r_2");
    recorder.stop();
    CHECK(fs::exists(root.path / "r_2" / "frames.csv"));
}

TEST_CASE("a recording starts with the motor speeds already known") {
    TempDir root;
    Recorder recorder(root.path);
    recorder.start("r", "{}", "5,0.250,0.250");
    recorder.stop();
    CHECK(read_file(root.path / "r" / "motors.csv") == "ns,left,right\n5,0.250,0.250\n");
}
