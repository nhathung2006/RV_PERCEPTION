#include "rv_perception/network_io.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <sys/socket.h>

namespace {
using namespace rvp::net;
using namespace std::chrono_literals;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class Pair {
public:
    Pair() {
        int fds[2];
        check(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds) == 0,
              "socketpair failed");
        writer = Socket(fds[0]);
        reader = Socket(fds[1]);
    }
    Socket writer, reader;
};

template<class Operation>
void fails_io(Operation operation, IoErrorKind kind) {
    try {
        operation();
    } catch (const IoError& error) {
        check(error.kind() == kind, "wrong I/O error kind");
        return;
    }
    throw std::runtime_error("I/O unexpectedly succeeded");
}

std::vector<std::uint8_t> small_frame() {
    const auto header = encode_header({7, 300, 2, 2, 12});
    std::vector<std::uint8_t> bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), {0,1,2,3,4,5,6,7,8,9,10,11});
    return bytes;
}

void fragmented_read_and_json_roundtrip() {
    Pair pair;
    const auto bytes = small_frame();
    std::thread writer([&] {
        for (std::size_t i = 0; i < bytes.size(); i += 7) {
            const auto length = std::min<std::size_t>(7, bytes.size() - i);
            if (::send(pair.writer.native_handle(), bytes.data() + i, length, MSG_NOSIGNAL) !=
                static_cast<ssize_t>(length)) return;
            std::this_thread::sleep_for(2ms);
        }
    });
    FramePacket packet;
    try {
        read_frame(pair.reader, packet);
    } catch (...) {
        writer.join();
        throw;
    }
    writer.join();
    check(packet.header.frame_id == 7 && packet.rgb == std::vector<std::uint8_t>(bytes.begin() + 48, bytes.end()),
          "fragmented frame did not reconstruct exact payload");
    const std::string utf8 = "{\"message\":\"\xc3\xa9\"}";
    send_json(pair.reader, utf8);
    check(read_json(pair.writer) == utf8, "JSON framing did not preserve UTF-8 bytes");
    const std::uint8_t too_large[] = {0, 4, 0, 1};
    check(::send(pair.writer.native_handle(), too_large, sizeof(too_large), MSG_NOSIGNAL) == 4,
          "failed to send an oversized JSON prefix");
    try {
        read_json(pair.reader);
    } catch (const ProtocolError& error) {
        check(error.code() == "invalid_frame", "incorrect JSON framing error");
        return;
    }
    throw std::runtime_error("oversized JSON accepted");
}

void truncated_read_and_independent_first_byte_timeout() {
    Pair pair;
    FramePacket packet;
    fails_io([&] { read_frame(pair.reader, packet, {}, {}, {80ms, 20ms}); }, IoErrorKind::timeout);
    const auto bytes = small_frame();
    check(::send(pair.writer.native_handle(), bytes.data(), bytes.size() - 1, MSG_NOSIGNAL) ==
          static_cast<ssize_t>(bytes.size() - 1), "failed to send a truncated frame");
    check(::shutdown(pair.writer.native_handle(), SHUT_WR) == 0, "half-close failed");
    fails_io([&] { read_frame(pair.reader, packet); }, IoErrorKind::truncated);
}

void header_and_payload_share_one_deadline() {
    Pair pair;
    const auto bytes = small_frame();
    std::thread writer([&] {
        std::this_thread::sleep_for(20ms);
        if (::send(pair.writer.native_handle(), bytes.data(), 1, MSG_NOSIGNAL) != 1) return;
        std::this_thread::sleep_for(250ms);
        if (::send(pair.writer.native_handle(), bytes.data() + 1, 47, MSG_NOSIGNAL) != 47) return;
        std::this_thread::sleep_for(250ms);
        ::send(pair.writer.native_handle(), bytes.data() + 48, 12, MSG_NOSIGNAL);
    });
    FramePacket packet;
    try {
        fails_io([&] { read_frame(pair.reader, packet, {}, {}, {800ms, 400ms}); }, IoErrorKind::timeout);
    } catch (...) {
        writer.join();
        throw;
    }
    writer.join();
}

void close_backpressure_and_cancellation() {
    Pair closed;
    closed.reader = Socket();
    fails_io([&] { send_json(closed.writer, "{}"); }, IoErrorKind::closed);

    Pair blocked;
    int send_buffer = 1024;
    check(::setsockopt(blocked.writer.native_handle(), SOL_SOCKET, SO_SNDBUF, &send_buffer, sizeof(send_buffer)) == 0,
          "could not set a small send buffer");
    fails_io([&] { send_json(blocked.writer, std::string(262144, 'x'), {}, 100ms); }, IoErrorKind::timeout);

    Pair idle;
    FramePacket packet;
    const auto start = std::chrono::steady_clock::now();
    fails_io([&] { read_frame(idle.reader, packet, [&] { return std::chrono::steady_clock::now() - start > 25ms; }); },
             IoErrorKind::cancelled);
    check(std::chrono::steady_clock::now() - start < 1s, "idle cancellation waited the full read deadline");
}

}

int main() {
    try {
        fragmented_read_and_json_roundtrip();
        truncated_read_and_independent_first_byte_timeout();
        header_and_payload_share_one_deadline();
        close_backpressure_and_cancellation();
        std::cout << "network_io: 4 scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
