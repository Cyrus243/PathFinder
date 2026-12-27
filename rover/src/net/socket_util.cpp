#include "net/socket_util.hpp"

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <system_error>

namespace rover {

int check(int result, const char* what) {
    if (result < 0) throw std::system_error(errno, std::generic_category(), what);
    return result;
}

void set_option(int fd, int level, int option, int value) {
    check(::setsockopt(fd, level, option, &value, sizeof value), "setsockopt");
}

void prepare_socket(int fd) {
    check(::fcntl(fd, F_SETFL, check(::fcntl(fd, F_GETFL), "fcntl") | O_NONBLOCK), "fcntl");
#ifdef SO_NOSIGPIPE
    set_option(fd, SOL_SOCKET, SO_NOSIGPIPE, 1);
#endif
}

bool is_temporary(int error) {
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}

UniqueFd listen_on(std::uint16_t port) {
    UniqueFd fd(check(::socket(AF_INET, SOCK_STREAM, 0), "socket"));
    set_option(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
    prepare_socket(fd.get());

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    check(::bind(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address), "bind");
    check(::listen(fd.get(), 4), "listen");
    return fd;
}

std::uint16_t local_port(int fd) {
    sockaddr_in address{};
    socklen_t size = sizeof address;
    check(::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size), "getsockname");
    return ntohs(address.sin_port);
}

long send_some(int fd, std::span<const std::uint8_t> bytes) {
#ifdef MSG_NOSIGNAL
    constexpr int kFlags = MSG_NOSIGNAL;
#else
    constexpr int kFlags = 0;  // SO_NOSIGPIPE, set in prepare_socket, does the same
#endif
    const auto sent = ::send(fd, bytes.data(), bytes.size(), kFlags);
    if (sent >= 0) return static_cast<long>(sent);
    return is_temporary(errno) ? 0 : -1;
}

}  // namespace rover
