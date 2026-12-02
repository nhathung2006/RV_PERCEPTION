#include "rv_perception/network_io.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace rvp::net {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr NetworkLimits limits;

IoError system_error(const char* operation, int error) {
    return IoError(IoErrorKind::socket_error, std::string(operation) + ": " + std::strerror(error));
}

void check_stop(const StopRequested& stop) {
    if (stop && stop()) throw IoError(IoErrorKind::cancelled, "I/O cancelled");
}

void check_deadline(Clock::time_point now, Clock::time_point deadline) {
    if (now >= deadline) throw IoError(IoErrorKind::timeout, "I/O deadline expired");
}

void wait_socket(int fd, short events, const StopRequested& stop, Clock::time_point deadline) {
    for (;;) {
        check_stop(stop);
        const auto now = Clock::now();
        check_deadline(now, deadline);
        const auto remaining = std::min(deadline - now, std::chrono::duration_cast<Clock::duration>(100ms));
        pollfd entry{fd, events, 0};
        const int result = ::poll(&entry, 1, static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(remaining).count()));
        if (result > 0) return;
        if (result < 0 && errno != EINTR) throw system_error("poll", errno);
    }
}

void read_exact(const Socket& socket, void* dest, std::size_t bytes, Clock::time_point deadline,
                const StopRequested& stop, bool already_started = false) {
    const int fd = socket.native_handle();
    auto* out = static_cast<std::uint8_t*>(dest);
    std::size_t received = 0;
    while (received < bytes) {
        check_stop(stop);
        check_deadline(Clock::now(), deadline);
        const auto count = ::recv(fd, out + received, bytes - received, 0);
        if (count > 0) {
            received += static_cast<std::size_t>(count);
        } else if (count == 0) {
            if (already_started || received != 0) throw IoError(IoErrorKind::truncated, "peer closed during a message");
            throw IoError(IoErrorKind::closed, "peer closed the connection");
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            wait_socket(fd, POLLIN, stop, deadline);
        } else if (errno != EINTR) {
            throw system_error("recv", errno);
        }
    }
}

void write_exact(const Socket& socket, const void* source, std::size_t bytes, Clock::time_point deadline,
                 const StopRequested& stop) {
    const int fd = socket.native_handle();
    const auto* data = static_cast<const std::uint8_t*>(source);
    std::size_t sent = 0;
    while (sent < bytes) {
        check_stop(stop);
        check_deadline(Clock::now(), deadline);
        const auto count = ::send(fd, data + sent, bytes - sent, MSG_NOSIGNAL);
        if (count > 0) {
            sent += static_cast<std::size_t>(count);
        } else if (count == 0 || errno == EPIPE || errno == ECONNRESET) {
            throw IoError(IoErrorKind::closed, "peer closed while sending a message");
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            wait_socket(fd, POLLOUT, stop, deadline);
        } else if (errno != EINTR) {
            throw system_error("send", errno);
        }
    }
}

void validate_json_size(std::size_t bytes) {
    if (bytes == 0 || bytes > limits.max_json_bytes)
        throw ProtocolError("invalid_frame", "JSON message length is outside the protocol bounds");
}
}

Socket::~Socket() {
    if (fd_ >= 0) ::close(fd_);
}

Socket::Socket(Socket&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) ::close(fd_);
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

Socket listen_tcp_ipv4(const std::string& address, std::uint16_t port) {
    sockaddr_in endpoint{};
    endpoint.sin_family = AF_INET;
    endpoint.sin_port = htons(port);
    if (::inet_pton(AF_INET, address.c_str(), &endpoint.sin_addr) != 1)
        throw std::invalid_argument("bind requires a numeric IPv4 address");
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) throw system_error("socket", errno);
    Socket listener(fd);
    const int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) < 0)
        throw system_error("setsockopt SO_REUSEADDR", errno);
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) < 0)
        throw system_error("bind", errno);
    if (::listen(fd, 1) < 0) throw system_error("listen", errno);
    return listener;
}

Socket accept_client(const Socket& listener, const StopRequested& stop) {
    for (;;) {
        wait_socket(listener.native_handle(), POLLIN, stop, Clock::time_point::max());
        check_stop(stop);
        const int fd = ::accept4(listener.native_handle(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd >= 0) {
            Socket client(fd);
            const int enabled = 1;
            // No Nagle delay between the small JSON length prefix and body.
            ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof(enabled));
            return client;
        }
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK && errno != ECONNABORTED)
            throw system_error("accept", errno);
    }
}

std::string read_json(const Socket& socket, const StopRequested& stop) {
    const auto deadline = Clock::now() + 5s;
    std::uint32_t length;
    read_exact(socket, &length, sizeof(length), deadline, stop);
    const auto size = ntohl(length);
    validate_json_size(size);
    std::string message(size, '\0');
    read_exact(socket, message.data(), size, deadline, stop, true);
    return message;
}

void send_json(const Socket& socket, std::string_view message, const StopRequested& stop,
               std::chrono::milliseconds timeout) {
    validate_json_size(message.size());
    const auto deadline = Clock::now() + timeout;
    const auto length = htonl(static_cast<std::uint32_t>(message.size()));
    write_exact(socket, &length, sizeof(length), deadline, stop);
    write_exact(socket, message.data(), message.size(), deadline, stop);
}

void read_frame(const Socket& socket, FramePacket& packet, const StopRequested& stop,
                const HeaderValidator& validate, FrameTimeouts timeouts) {
    HeaderBytes bytes;
    read_exact(socket, bytes.data(), 1, Clock::now() + timeouts.first_byte, stop);
    const auto deadline = Clock::now() + timeouts.remainder;
    read_exact(socket, bytes.data() + 1, bytes.size() - 1, deadline, stop, true);
    const auto header = decode_header(bytes);
    if (validate) validate(header);
    packet.rgb.resize(header.payload_bytes);
    read_exact(socket, packet.rgb.data(), packet.rgb.size(), deadline, stop, true);
    packet.header = header;
}
}
