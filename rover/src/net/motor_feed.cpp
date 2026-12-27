#include "net/motor_feed.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <span>
#include <system_error>

#include "net/socket_util.hpp"

namespace rover {
namespace {

constexpr auto kRetryInterval = std::chrono::seconds(1);

std::span<const std::uint8_t> as_bytes(const std::string& text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

}  // namespace

std::string format_motor_line(Clock::time_point t, WheelSpeeds speeds) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch());
    std::array<char, 96> text{};
    const int length = std::snprintf(text.data(), text.size(), "%lld,%.3f,%.3f\n",
                                     static_cast<long long>(ns.count()), speeds.left, speeds.right);
    return {text.data(), static_cast<std::size_t>(length)};
}

MotorFeed::MotorFeed(std::uint16_t port) : listener_(listen_on(port)) {}

std::uint16_t MotorFeed::port() const {
    return local_port(listener_.get());
}

void MotorFeed::poll() {
    while (true) {
        UniqueFd socket(::accept(listener_.get(), nullptr, nullptr));
        if (socket.get() < 0) return;
        try {
            prepare_socket(socket.get());
        } catch (const std::system_error&) {
            continue;  // couldn't set it up: leave it out
        }
        Subscriber subscriber{std::move(socket), last_line_};
        if (!subscriber.pending.empty()) {
            const long sent = send_some(subscriber.socket.get(), as_bytes(subscriber.pending));
            if (sent < 0) continue;  // gone already
            subscriber.pending.erase(0, static_cast<std::size_t>(sent));
        }
        subscribers_.push_back(std::move(subscriber));
    }
}

void MotorFeed::publish(Clock::time_point t, WheelSpeeds speeds) {
    const std::string line = format_motor_line(t, speeds);
    last_line_ = line;
    std::erase_if(subscribers_, [&](Subscriber& subscriber) {
        subscriber.pending += line;
        if (subscriber.pending.size() > kMaxBacklog) return true;  // too slow
        const long sent = send_some(subscriber.socket.get(), as_bytes(subscriber.pending));
        if (sent < 0) return true;  // gone
        subscriber.pending.erase(0, static_cast<std::size_t>(sent));
        return false;
    });
}

std::size_t MotorFeed::subscribers() const {
    return subscribers_.size();
}

void ReportingMotors::set(WheelSpeeds speeds) {
    inner_.set(speeds);
    feed_.publish(Clock::now(), speeds);
}

MotorFeedClient::MotorFeedClient(std::string host, std::uint16_t port)
    : host_(std::move(host)), port_(port) {}

bool MotorFeedClient::connected() const {
    return connected_;
}

std::vector<std::string> MotorFeedClient::read_lines() {
    if (!connected_ && !connecting_) try_connect();
    if (connecting_) finish_connecting();
    if (!connected_) return {};

    std::array<char, 4096> buffer;
    while (true) {
        const auto count = ::recv(socket_.get(), buffer.data(), buffer.size(), 0);
        if (count > 0) {
            partial_.append(buffer.data(), static_cast<std::size_t>(count));
            continue;
        }
        if (count == 0 || !is_temporary(errno)) disconnect();
        break;
    }

    std::vector<std::string> lines;
    std::size_t start = 0;
    for (auto end = partial_.find('\n'); end != std::string::npos;
         end = partial_.find('\n', start)) {
        lines.push_back(partial_.substr(start, end - start));
        start = end + 1;
    }
    partial_.erase(0, start);
    return lines;
}

void MotorFeedClient::try_connect() {
    const auto now = Clock::now();
    if (tried_ && now - last_attempt_ < kRetryInterval) return;
    tried_ = true;
    last_attempt_ = now;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port_);
    if (::inet_pton(AF_INET, host_.c_str(), &address.sin_addr) != 1) return;

    UniqueFd socket(::socket(AF_INET, SOCK_STREAM, 0));
    if (socket.get() < 0) return;
    try {
        prepare_socket(socket.get());
    } catch (const std::system_error&) {
        return;
    }
    if (::connect(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0) {
        connected_ = true;
    } else if (errno == EINPROGRESS) {
        connecting_ = true;
    } else {
        return;
    }
    socket_ = std::move(socket);
}

void MotorFeedClient::finish_connecting() {
    pollfd watched{socket_.get(), POLLOUT, 0};
    if (::poll(&watched, 1, 0) <= 0) return;  // still on its way
    int error = 0;
    socklen_t size = sizeof error;
    if (::getsockopt(socket_.get(), SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error != 0) {
        disconnect();
        return;
    }
    connecting_ = false;
    connected_ = true;
}

void MotorFeedClient::disconnect() {
    socket_ = UniqueFd();
    connecting_ = false;
    connected_ = false;
    partial_.clear();
}

}  // namespace rover
