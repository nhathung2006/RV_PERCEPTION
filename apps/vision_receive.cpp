#include "rv_perception/network_io.h"
#include "rv_perception/network_session.h"
#include "rv_perception/runtime_factory.h"

#include <charconv>
#include <cmath>
#include <csignal>
#include <iostream>
#include <unistd.h>

namespace {
using namespace rvp::net;
using Clock = std::chrono::steady_clock;

volatile std::sig_atomic_t running = 1;
void stopped(int) { running = 0; }

struct Options {
    std::string config = "configs/rv1106_bytetrack_reid.json";
    std::string bind = "192.168.1.89";
    std::uint16_t port = 8900;
    double seconds = 0;
    bool help = false;
};

Options options(int argc, char** argv) {
    Options parsed;
    for (int i = 1; i < argc; ++i) {
        const std::string key = argv[i];
        if (key == "--help") {
            parsed.help = true;
            return parsed;
        }
        if (i + 1 == argc) throw std::invalid_argument("missing value for " + key);
        const std::string value = argv[++i];
        if (key == "--config") {
            parsed.config = value;
        } else if (key == "--bind") {
            parsed.bind = value;
        } else if (key == "--port") {
            unsigned port = 0;
            const char* end = value.data() + value.size();
            const auto parsed_port = std::from_chars(value.data(), end, port);
            if (parsed_port.ec != std::errc{} || parsed_port.ptr != end || port == 0 || port > 65535)
                throw std::invalid_argument("port must be an integer in 1..65535");
            parsed.port = static_cast<std::uint16_t>(port);
        } else if (key == "--seconds") {
            std::size_t used = 0;
            parsed.seconds = std::stod(value, &used);
            if (used != value.size() || !std::isfinite(parsed.seconds) || parsed.seconds < 0)
                throw std::invalid_argument("seconds must be finite and >= 0");
        } else {
            throw std::invalid_argument("unknown argument: " + key);
        }
    }
    return parsed;
}

bool send_reply(const Socket& client, const StopRequested& stop, std::string_view message) {
    try {
        send_json(client, message, stop);
        return true;
    } catch (const IoError& error) {
        if (error.kind() != IoErrorKind::closed && error.kind() != IoErrorKind::cancelled)
            std::cerr << "vision_receive: sending reply: " << error.what() << '\n';
        // The peer may already have part of this JSON message. Close the stream after a failed send.
        return false;
    }
}

void serve_client(const Socket& client, const StopRequested& stop, rvp::Perception& perception,
                  FramePacket& frame, FrameCadence& cadence) {
    try {
        const int fps_limit = cadence.fps_limit();
        if (!send_reply(client, stop, hello_json(fps_limit))) return;
        LiveSession session(perception, fps_limit);
        const auto start = read_json(client, stop);
        if (stop()) return;
        if (!send_reply(client, stop, session.start(start))) return;
        const HeaderValidator validate = [&session](const FrameHeader& header) { session.check_header(header); };
        while (!stop()) {
            read_frame(client, frame, stop, validate);
            const double receive_ms = kit_monotonic_ms();
            if (!cadence.wait(stop)) return;
            if (!send_reply(client, stop, session.process(frame, receive_ms))) return;
        }
    } catch (const ProtocolError& error) {
        std::cerr << "vision_receive: " << error.code() << ": " << error.what() << '\n';
        send_reply(client, stop, error_json(error.code(), error.what()));
    } catch (const IoError& error) {
        if (error.kind() == IoErrorKind::closed || error.kind() == IoErrorKind::cancelled) return;
        std::cerr << "vision_receive: " << error.what() << '\n';
        if (error.kind() == IoErrorKind::timeout) send_reply(client, stop, error_json("frame_timeout", error.what()));
        if (error.kind() == IoErrorKind::truncated) send_reply(client, stop, error_json("invalid_frame", error.what()));
    } catch (const ModelError& error) {
        send_reply(client, stop, error_json("model_failure", error.what()));
        throw;
    }
}
}

int main(int argc, char** argv) {
    try {
        const auto args = options(argc, argv);
        if (args.help) {
            std::cout << "vision_receive [--config FILE] [--bind IPv4] [--port PORT] [--seconds N]\n"
                         "Receive RGB888 frames over TCP and return normalized centers as JSON.\n"
                         "Default is 192.168.1.89:8900 with RV1106 ByteTrack/ReID. N=0 runs continuously.\n";
            return 0;
        }
        const auto config = rvp::load_config(args.config);
        if (::dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
            throw std::runtime_error("cannot redirect runtime logs");
        std::signal(SIGINT, stopped);
        std::signal(SIGTERM, stopped);
        auto perception = rvp::make_perception(config);
        if (!running) return 0;
        const auto listener = listen_tcp_ipv4(args.bind, args.port);
        const auto start = Clock::now();
        FrameCadence cadence(config.fps_limit);
        const StopRequested stop = [&] {
            return !running || (args.seconds > 0 && std::chrono::duration<double>(Clock::now() - start).count() >= args.seconds);
        };
        std::cerr << "vision_receive: listening on " << args.bind << ':' << args.port
                  << " format=RGB888 tracker=" << config.tracker_backend << " fps_limit=" << cadence.fps_limit() << '\n';
        FramePacket frame;
        while (!stop()) {
            try {
                const auto client = accept_client(listener, stop);
                serve_client(client, stop, perception, frame, cadence);
            } catch (const IoError& error) {
                if (error.kind() != IoErrorKind::cancelled) throw;
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "vision_receive: " << error.what() << '\n';
        return 1;
    }
}
