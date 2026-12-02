#include "rv_perception/network_protocol.h"

#include <iostream>
#include <stdexcept>

namespace {
using namespace rvp::net;

constexpr HeaderBytes fixture{
    0x52, 0x56, 0x50, 0x46, 0x00, 0x01, 0x00, 0x30,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xe2, 0x40,
    0x00, 0x00, 0x02, 0x80, 0x00, 0x00, 0x01, 0xe0,
    0x00, 0x0e, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
};

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class Operation>
void rejects(Operation operation, const char* code) {
    try {
        operation();
    } catch (const ProtocolError& error) {
        check(error.code() == code, "incorrect frame protocol error code");
        return;
    }
    throw std::runtime_error("accepted an invalid frame header");
}

void python_layout_and_full_width_integers() {
    auto hdr = decode_header(fixture);
    check(hdr.frame_id == 7 && hdr.source_read_completed_us == 123456 &&
          hdr.width == 640 && hdr.height == 480 && hdr.payload_bytes == 921600,
          "decode differs from the Python !4sHHHHIQQIIII fixture");
    check(encode_header({7, 123456, 640, 480, 921600}) == fixture,
          "encode differs from the Python !4sHHHHIQQIIII fixture");
    auto full = decode_header(encode_header({UINT64_MAX, 0xfedcba9876543210ULL, 1280, 720, 2764800}));
    check(full.frame_id == UINT64_MAX && full.source_read_completed_us == 0xfedcba9876543210ULL &&
          full.payload_bytes == 2764800, "unsigned fields were truncated or maximum geometry rejected");
    check(decode_header(encode_header({0, 0, 2, 2, 12})).payload_bytes == 12,
          "minimum geometry or a zero initial counter was rejected");
}

void invalid_fields_are_rejected() {
    for (const std::size_t field : {0U, 7U, 9U, 11U, 15U, 43U, 47U}) {
        auto invalid = fixture;
        invalid[field] ^= 1;
        rejects([&] { decode_header(invalid); }, "invalid_frame");
    }
    auto invalid = fixture;
    invalid[5] = 2;
    rejects([&] { decode_header(invalid); }, "unsupported_version");
    invalid = fixture;
    for (std::size_t i = 32; i < 40; ++i) invalid[i] = 0xff;
    rejects([&] { decode_header(invalid); }, "invalid_frame");
    rejects([] { encode_header({7, 123456, UINT32_MAX, UINT32_MAX, 3}); }, "invalid_frame");
    rejects([] { encode_header({7, 123456, 1281, 720, 2766960}); }, "invalid_frame");
    rejects([] { encode_header({7, 123456, 1, 2, 6}); }, "invalid_frame");
}
}

int main() {
    try {
        python_layout_and_full_width_integers();
        invalid_fields_are_rejected();
        std::cout << "network_protocol: 2 scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
