#pragma once

#include "network_protocol.h"
#include "perception.h"

#include <chrono>
#include <functional>

namespace rvp::net {
class ModelError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

double kit_monotonic_ms();
std::string hello_json(int fps_limit = NetworkLimits{}.fps_limit);
std::string error_json(std::string_view code, std::string_view message);

// Shared across connections so a fresh handshake cannot bypass the inference rate limit.
class FrameCadence {
public:
    explicit FrameCadence(int configured_fps);
    int fps_limit() const noexcept { return fps_limit_; }
    bool wait(const std::function<bool()>& stop);
private:
    using Clock = std::chrono::steady_clock;
    int fps_limit_;
    Clock::duration interval_;
    Clock::time_point next_ = Clock::time_point::min();
};

// One instance per TCP connection. The model-owning Perception outlives all sessions.
class LiveSession {
public:
    explicit LiveSession(Perception& perception, int fps_limit = NetworkLimits{}.fps_limit);
    std::string start(std::string_view message);
    void check_header(const FrameHeader& header) const;
    std::string process(const FramePacket& packet, double receive_ms);

private:
    Perception& perception_;
    int fps_limit_;
    std::string session_id_, source_stream_id_;
    std::uint32_t width_ = 0, height_ = 0;
    std::optional<FrameHeader> previous_;
    std::uint64_t source_epoch_us_ = 0;
};
}
