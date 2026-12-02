#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace rvp::net {
struct NetworkLimits {
    std::uint32_t max_width = 1280;
    std::uint32_t max_height = 720;
    std::uint32_t max_payload_bytes = 2764800;
    std::uint32_t max_json_bytes = 262144;
    int fps_limit = 9;
};

inline constexpr std::uint16_t protocol_version = 1;
using HeaderBytes = std::array<std::uint8_t, 48>;

struct FrameHeader {
    std::uint64_t frame_id, source_read_completed_us;
    std::uint32_t width, height, payload_bytes;
};

struct FramePacket {
    FrameHeader header{};
    std::vector<std::uint8_t> rgb;
};

class ProtocolError : public std::runtime_error {
public:
    ProtocolError(std::string_view code, const char* message)
        : std::runtime_error(message), code_(code) {}
    const std::string& code() const noexcept { return code_; }
private:
    std::string code_;
};

std::uint32_t rgb_payload_bytes(std::uint32_t width, std::uint32_t height);
HeaderBytes encode_header(const FrameHeader& header);
FrameHeader decode_header(const HeaderBytes& bytes);
}
