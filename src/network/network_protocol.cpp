#include "rv_perception/network_protocol.h"

#include <algorithm>
#include <limits>

namespace rvp::net {
namespace {
constexpr std::array<std::uint8_t, 4> magic{'R', 'V', 'P', 'F'};
constexpr std::uint16_t frame_type = 1;
constexpr std::uint16_t rgb888_format = 1;

void write_be(std::uint8_t* dest, std::size_t size, std::uint64_t value) {
    while (size != 0) {
        dest[--size] = static_cast<std::uint8_t>(value);
        value >>= 8;
    }
}

std::uint64_t read_be(const std::uint8_t* source, std::size_t size) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i) value = (value << 8) | source[i];
    return value;
}

void check_payload(const FrameHeader& header) {
    if (header.payload_bytes != rgb_payload_bytes(header.width, header.height))
        throw ProtocolError("invalid_frame", "payload length does not match packed RGB888 geometry");
}
}

std::uint32_t rgb_payload_bytes(std::uint32_t width, std::uint32_t height) {
    constexpr NetworkLimits limits;
    if (width < 2 || height < 2 || width > limits.max_width || height > limits.max_height)
        throw ProtocolError("invalid_frame", "image geometry exceeds the protocol bounds");
    const std::uint64_t bytes = std::uint64_t{width} * height * 3;
    if (bytes > limits.max_payload_bytes || bytes > std::numeric_limits<std::size_t>::max())
        throw ProtocolError("invalid_frame", "RGB payload exceeds the protocol bounds");
    return static_cast<std::uint32_t>(bytes);
}

HeaderBytes encode_header(const FrameHeader& header) {
    check_payload(header);
    HeaderBytes bytes{};
    std::copy(magic.begin(), magic.end(), bytes.begin());
    write_be(bytes.data() + 4, 2, protocol_version);
    write_be(bytes.data() + 6, 2, bytes.size());
    write_be(bytes.data() + 8, 2, frame_type);
    write_be(bytes.data() + 10, 2, rgb888_format);
    write_be(bytes.data() + 16, 8, header.frame_id);
    write_be(bytes.data() + 24, 8, header.source_read_completed_us);
    write_be(bytes.data() + 32, 4, header.width);
    write_be(bytes.data() + 36, 4, header.height);
    write_be(bytes.data() + 40, 4, header.payload_bytes);
    return bytes;
}

FrameHeader decode_header(const HeaderBytes& bytes) {
    const auto* data = bytes.data();
    if (!std::equal(magic.begin(), magic.end(), data))
        throw ProtocolError("invalid_frame", "incorrect frame magic");
    if (read_be(data + 4, 2) != protocol_version)
        throw ProtocolError("unsupported_version", "unsupported frame version");
    if (read_be(data + 6, 2) != bytes.size() || read_be(data + 8, 2) != frame_type ||
        read_be(data + 10, 2) != rgb888_format || read_be(data + 12, 4) != 0 || read_be(data + 44, 4) != 0)
        throw ProtocolError("invalid_frame", "invalid frame header size, type, format, flags or reserved field");
    const FrameHeader header{read_be(data + 16, 8), read_be(data + 24, 8),
                             static_cast<std::uint32_t>(read_be(data + 32, 4)),
                             static_cast<std::uint32_t>(read_be(data + 36, 4)),
                             static_cast<std::uint32_t>(read_be(data + 40, 4))};
    check_payload(header);
    return header;
}
}
