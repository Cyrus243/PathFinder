#include "net/video_server.hpp"

#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <span>
#include <system_error>

#include "net/socket_util.hpp"

namespace rover {

VideoServer::VideoServer(std::uint16_t port) : listener_(listen_on(port)) {}

std::uint16_t VideoServer::port() const {
    return local_port(listener_.get());
}

std::vector<video::ViewerCommand> VideoServer::poll() {
    accept_viewers();
    std::vector<video::ViewerCommand> commands;
    std::array<std::uint8_t, 256> buffer;
    for (auto& viewer : viewers_) {
        while (!viewer.gone) {
            const auto count = ::recv(viewer.socket.get(), buffer.data(), buffer.size(), 0);
            if (count > 0) {
                for (const auto command :
                     video::decode_commands(std::span(buffer).first(static_cast<std::size_t>(count)))) {
                    commands.push_back(command);
                }
                continue;
            }
            if (count == 0 || !is_temporary(errno)) viewer.gone = true;
            break;
        }
        if (!viewer.gone) flush(viewer);
    }
    drop_gone();
    return commands;
}

void VideoServer::send_frame(const std::vector<std::uint8_t>& message) {
    for (auto& viewer : viewers_) {
        if (!viewer.pending.empty()) continue;  // still busy: skip this frame
        viewer.pending = message;
        flush(viewer);
    }
    drop_gone();
}

void VideoServer::send_status(const std::vector<std::uint8_t>& message) {
    for (auto& viewer : viewers_) {
        viewer.pending.insert(viewer.pending.end(), message.begin(), message.end());
        if (viewer.pending.size() > kMaxBacklog) viewer.gone = true;
        else flush(viewer);
    }
    drop_gone();
}

std::size_t VideoServer::viewers() const {
    return viewers_.size();
}

void VideoServer::accept_viewers() {
    while (true) {
        UniqueFd socket(::accept(listener_.get(), nullptr, nullptr));
        if (socket.get() < 0) return;
        try {
            prepare_socket(socket.get());
        } catch (const std::system_error&) {
            continue;
        }
        // Full: the oldest goes. A viewer whose Wi-Fi dropped holds its slot until
        // TCP gives up, which can take minutes; the newest is the one watching.
        if (viewers_.size() >= kMaxViewers) viewers_.erase(viewers_.begin());
        viewers_.push_back({std::move(socket), {}, false});
    }
}

void VideoServer::flush(Viewer& viewer) {
    if (viewer.pending.empty()) return;
    const long sent = send_some(viewer.socket.get(), viewer.pending);
    if (sent < 0) {
        viewer.gone = true;
        return;
    }
    viewer.pending.erase(viewer.pending.begin(), viewer.pending.begin() + sent);
}

void VideoServer::drop_gone() {
    std::erase_if(viewers_, [](const Viewer& viewer) { return viewer.gone; });
}

}  // namespace rover
