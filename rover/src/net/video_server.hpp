#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "net/unique_fd.hpp"
#include "video/video_protocol.hpp"

namespace rover {

// Sends live video to viewers over TCP (protocol.md, "Video") and collects their
// commands. Never waits: a viewer that is still receiving a frame misses the next
// ones until it catches up, so a slow viewer can't hold up the camera. When
// kMaxViewers are connected, a new viewer replaces the oldest.
class VideoServer {
public:
    static constexpr std::size_t kMaxViewers = 2;
    // A viewer this far behind (status messages only pile up this much if it
    // stopped reading altogether) is disconnected.
    static constexpr std::size_t kMaxBacklog = 4 * 1024 * 1024;

    // Port 0 picks a free one; see port().
    explicit VideoServer(std::uint16_t port);

    VideoServer(const VideoServer&) = delete;
    VideoServer& operator=(const VideoServer&) = delete;

    std::uint16_t port() const;
    // Accepts viewers, sends what is waiting, and returns the commands received.
    std::vector<video::ViewerCommand> poll();
    // A message from video::encode_frame. Viewers still busy with an earlier one skip it.
    void send_frame(const std::vector<std::uint8_t>& message);
    // A message from video::encode_status. Every viewer gets it.
    void send_status(const std::vector<std::uint8_t>& message);
    std::size_t viewers() const;

private:
    struct Viewer {
        UniqueFd socket;
        std::vector<std::uint8_t> pending;
        bool gone = false;
    };

    void accept_viewers();
    static void flush(Viewer& viewer);
    void drop_gone();

    UniqueFd listener_;
    std::vector<Viewer> viewers_;
};

}  // namespace rover
