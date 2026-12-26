#include "net/control_server.hpp"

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

int check(int result, const char* what) {
    if (result < 0) throw std::system_error(errno, std::generic_category(), what);
    return result;
}

void set_option(int fd, int level, int option, int value) {
    check(::setsockopt(fd, level, option, &value, sizeof value), "setsockopt");
}

void set_nonblocking(int fd) {
    check(::fcntl(fd, F_SETFL, check(::fcntl(fd, F_GETFL), "fcntl") | O_NONBLOCK), "fcntl");
}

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

UniqueFd listen_on(std::uint16_t port) {
    UniqueFd fd(check(::socket(AF_INET, SOCK_STREAM, 0), "socket"));
    set_option(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
    set_nonblocking(fd.get());

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    check(::bind(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address), "bind");
    check(::listen(fd.get(), 4), "listen");
    return fd;
}

bool is_temporary(int error) {
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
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
    sockaddr_in address{};
    socklen_t size = sizeof address;
    check(::getsockname(listener_.get(), reinterpret_cast<sockaddr*>(&address), &size),
          "getsockname");
    return ntohs(address.sin_port);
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
        set_nonblocking(socket.get());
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
