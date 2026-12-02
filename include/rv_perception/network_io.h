#pragma once

#include "network_protocol.h"

#include <chrono>
#include <functional>

namespace rvp::net {
// Linux I/O. Socket adopts a nonblocking descriptor and closes it on destruction.
class Socket {
public:
    explicit Socket(int fd = -1) noexcept : fd_(fd) {}
    ~Socket();
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;
    int native_handle() const noexcept { return fd_; }
private:
    int fd_;
};

enum class IoErrorKind { closed, truncated, timeout, cancelled, socket_error };
class IoError : public std::runtime_error {
public:
    IoError(IoErrorKind kind, const std::string& message) : std::runtime_error(message), kind_(kind) {}
    IoErrorKind kind() const noexcept { return kind_; }
private:
    IoErrorKind kind_;
};

using StopRequested = std::function<bool()>;
using HeaderValidator = std::function<void(const FrameHeader&)>;

struct FrameTimeouts {
    std::chrono::milliseconds first_byte{5000};
    std::chrono::milliseconds remainder{1000};
};

Socket listen_tcp_ipv4(const std::string& address, std::uint16_t port);
Socket accept_client(const Socket& listener, const StopRequested& stop = {});
std::string read_json(const Socket& socket, const StopRequested& stop = {});
void send_json(const Socket& socket, std::string_view message, const StopRequested& stop = {},
               std::chrono::milliseconds timeout = std::chrono::milliseconds{1000});
void read_frame(const Socket& socket, FramePacket& packet, const StopRequested& stop = {},
                const HeaderValidator& validate = {}, FrameTimeouts timeouts = {});
}
