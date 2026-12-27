#include "net/control_server.hpp"

#include "net/socket_util.hpp"

#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <iostream>
#include <string_view>
#include <system_error>
#include <vector>

namespace rover {
namespace {

// The Android app reads lines and closes its side when it sees this one.
constexpr std::string_view kQuitMessage = "quit\n";

// The Android app is silent while the stick is held still, so the system has to
// probe the connection to notice a lost phone. This takes about 3 seconds.
void detect_dead_peer(int fd) {
    set_option(fd, SOL_SOCKET, SO_KEEPALIVE, 1);
#ifdef __APPLE__
    set_option(fd, IPPROTO_TCP, TCP_KEEPALIVE, 1);
#else
    set_option(fd, IPPROTO_TCP, TCP_KEEPIDLE, 1);
#endif
    set_option(fd, IPPROTO_TCP, TCP_KEEPINTVL, 1);
    set_option(fd, IPPROTO_TCP, TCP_KEEPCNT, 2);
}

}  // namespace

ControlServer::ControlServer(std::uint16_t port, DriveController& controller)
    : controller_(controller), listener_(listen_on(port)) {}

ControlServer::~ControlServer() {
    for (const auto& [id, connection] : connections_) {
        // Best effort: the client may already be gone.
        [[maybe_unused]] const auto sent =
            ::send(connection.socket.get(), kQuitMessage.data(), kQuitMessage.size(), 0);
    }
}

std::uint16_t ControlServer::port() const {
    return local_port(listener_.get());
}

void ControlServer::poll(std::chrono::milliseconds max_wait) {
    std::vector<pollfd> watched{{listener_.get(), POLLIN, 0}};
    std::vector<ClientId> ids;
    for (const auto& [id, connection] : connections_) {
        watched.push_back({connection.socket.get(), POLLIN, 0});
        ids.push_back(id);
    }

    const int ready =
        ::poll(watched.data(), static_cast<nfds_t>(watched.size()), static_cast<int>(max_wait.count()));
    if (ready < 0 && errno == EINTR) return;
    if (check(ready, "poll") == 0) return;

    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (watched[i + 1].revents == 0) continue;
        const auto it = connections_.find(ids[i]);
        if (read_from(it->first, it->second)) continue;
        std::cout << "Controller " << it->first << " disconnected" << std::endl;
        controller_.disconnect(it->first);
        connections_.erase(it);
    }
    if (watched[0].revents != 0) accept_client();
}

void ControlServer::accept_client() {
    UniqueFd socket(::accept(listener_.get(), nullptr, nullptr));
    if (socket.get() < 0) return;  // it left before we got to it

    try {
        prepare_socket(socket.get());
        detect_dead_peer(socket.get());
    } catch (const std::system_error& e) {
        std::cerr << "Refused a controller: " << e.what() << std::endl;
        return;
    }

    const ClientId id = next_id_++;
    connections_.emplace(id, Connection{std::move(socket), {}});
    controller_.connect(id, Clock::now());
    std::cout << "Controller " << id << " connected and is driving" << std::endl;
}

bool ControlServer::read_from(ClientId id, Connection& connection) {
    std::array<std::uint8_t, 512> buffer;
    const auto count = ::recv(connection.socket.get(), buffer.data(), buffer.size(), 0);
    if (count == 0) return false;
    if (count < 0) return is_temporary(errno);

    const auto now = Clock::now();
    for (const auto& command :
         connection.decoder.feed(std::span(buffer).first(static_cast<std::size_t>(count)))) {
        controller_.handle(id, command, now);
    }
    return true;
}

}  // namespace rover
