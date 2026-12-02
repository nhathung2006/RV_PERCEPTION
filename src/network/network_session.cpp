#include "rv_perception/network_session.h"
#include "rv_perception/output.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <nlohmann/json.hpp>

namespace rvp::net {
namespace {
using Json = nlohmann::json;
constexpr auto protocol = "rvp-live";
constexpr auto rgb_format = "RGB888";
constexpr auto source_clock = "pc_monotonic";
constexpr auto source_time_kind = "read_completed";
constexpr NetworkLimits limits;

std::uint64_t unsigned_field(const Json& value) {
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0))
        throw ProtocolError("invalid_frame", "start version and geometry must be unsigned integers");
    return value.get<std::uint64_t>();
}

bool source_id_character(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

Json parse_start(std::string_view message) {
    if (message.empty() || message.size() > limits.max_json_bytes)
        throw ProtocolError("invalid_frame", "invalid start message length");
    // A v1 start has only scalar fields. Stop parsing nested input before allocating a deep JSON tree.
    const auto flat_object = [](int depth, Json::parse_event_t event, const Json&) {
        if (event == Json::parse_event_t::array_start ||
            (depth > 0 && event == Json::parse_event_t::object_start))
            throw ProtocolError("invalid_frame", "start must be a flat JSON object");
        return true;
    };
    try {
        return Json::parse(message.begin(), message.end(), flat_object);
    } catch (const Json::exception&) {
        throw ProtocolError("invalid_frame", "invalid UTF-8 JSON start message");
    }
}

double elapsed_source_ms(std::uint64_t timestamp, std::uint64_t epoch) {
    return static_cast<double>(timestamp - epoch) / 1000.0;
}
}

double kit_monotonic_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string hello_json(int fps_limit) {
    return Json({{"protocol", protocol}, {"version", protocol_version}, {"type", "hello"},
                 {"format", rgb_format}, {"max_width", limits.max_width}, {"max_height", limits.max_height},
                 {"max_payload_bytes", limits.max_payload_bytes}, {"max_json_bytes", limits.max_json_bytes},
                 {"fps_limit", fps_limit}}).dump();
}

std::string error_json(std::string_view code, std::string_view message) {
    return Json({{"protocol", protocol}, {"version", protocol_version}, {"type", "error"},
                 {"code", code}, {"message", message}}).dump(-1, ' ', false, Json::error_handler_t::replace);
}

FrameCadence::FrameCadence(int configured_fps) : fps_limit_(std::min(configured_fps, limits.fps_limit)) {
    if (fps_limit_ < 1) throw std::invalid_argument("inference FPS must be positive");
    interval_ = std::chrono::ceil<Clock::duration>(std::chrono::duration<double>(1.0 / fps_limit_));
}

bool FrameCadence::wait(const std::function<bool()>& stop) {
    using namespace std::chrono_literals;
    while (!stop || !stop()) {
        const auto now = Clock::now();
        if (now >= next_) {
            next_ = now + interval_;
            return true;
        }
        std::this_thread::sleep_until(std::min(next_, now + 100ms));
    }
    return false;
}

LiveSession::LiveSession(Perception& perception, int fps_limit)
    : perception_(perception), fps_limit_(fps_limit) {}

std::string LiveSession::start(std::string_view message) {
    if (!session_id_.empty()) throw ProtocolError("invalid_frame", "session already started");
    const auto start = parse_start(message);
    try {
        if (start.at("protocol") != protocol || start.at("type") != "start")
            throw ProtocolError("invalid_frame", "expected an rvp-live start message");
        if (unsigned_field(start.at("version")) != protocol_version)
            throw ProtocolError("unsupported_version", "unsupported start version");
        if (start.at("format") != rgb_format || start.at("source_clock") != source_clock ||
            start.at("source_time_kind") != source_time_kind)
            throw ProtocolError("invalid_frame", "unsupported format or source clock contract");
        const auto width = unsigned_field(start.at("width"));
        const auto height = unsigned_field(start.at("height"));
        if (width > limits.max_width || height > limits.max_height)
            throw ProtocolError("invalid_frame", "start geometry exceeds the protocol bounds");
        rgb_payload_bytes(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
        const auto& id = start.at("source_stream_id").get_ref<const std::string&>();
        if (id.empty() || id.size() > 64 || !std::all_of(id.begin(), id.end(), source_id_character))
            throw ProtocolError("invalid_frame", "invalid source_stream_id");
        width_ = static_cast<std::uint32_t>(width);
        height_ = static_cast<std::uint32_t>(height);
        source_stream_id_ = id;
    } catch (const Json::exception&) {
        throw ProtocolError("invalid_frame", "missing or invalid start field");
    }
    session_id_ = perception_.reset_session();
    return Json({{"protocol", protocol}, {"version", protocol_version}, {"type", "ready"},
                 {"session_id", session_id_}, {"source_stream_id", source_stream_id_},
                 {"width", width_}, {"height", height_}, {"fps_limit", fps_limit_}}).dump();
}

void LiveSession::check_header(const FrameHeader& header) const {
    if (session_id_.empty()) throw ProtocolError("invalid_frame", "session has not started");
    if (header.width != width_ || header.height != height_ ||
        header.payload_bytes != rgb_payload_bytes(width_, height_))
        throw ProtocolError("invalid_frame", "frame geometry differs from the negotiated geometry");
    if (previous_) {
        if (header.frame_id <= previous_->frame_id || header.source_read_completed_us <= previous_->source_read_completed_us)
            throw ProtocolError("invalid_frame", "frame ID and source timestamp must strictly increase");
        if (elapsed_source_ms(header.source_read_completed_us, source_epoch_us_) <=
            elapsed_source_ms(previous_->source_read_completed_us, source_epoch_us_))
            throw ProtocolError("invalid_frame", "successive source times exceed tracker timestamp precision");
    }
}

std::string LiveSession::process(const FramePacket& packet, double receive_ms) {
    const auto& header = packet.header;
    check_header(header);
    if (packet.rgb.size() != header.payload_bytes)
        throw ProtocolError("invalid_frame", "frame payload is incomplete");
    if (!previous_) source_epoch_us_ = header.source_read_completed_us;
    const FrameView frame{packet.rgb.data(), packet.rgb.size(), static_cast<int>(width_),
                          static_cast<int>(height_), static_cast<int>(width_ * 3), PixelFormat::RGB888};
    const double source_ms = elapsed_source_ms(header.source_read_completed_us, source_epoch_us_);
    FrameResult result;
    const auto infer_start_ms = kit_monotonic_ms();
    try {
        result = perception_.process(frame, header.frame_id, source_ms);
    } catch (const std::exception& error) {
        throw ModelError(error.what());
    }
    const auto infer_end_ms = kit_monotonic_ms();
    previous_ = header;

    auto body = Json::parse(to_json_line(result));
    for (const auto* field : {"schema_version", "capture_monotonic_ms", "frame_id", "session_id"}) body.erase(field);
    return Json({{"protocol", protocol}, {"version", protocol_version}, {"type", "result"},
                 {"session_id", session_id_}, {"source_stream_id", source_stream_id_}, {"frame_id", header.frame_id},
                 {"source_time", {{"clock", source_clock}, {"kind", source_time_kind}, {"us", header.source_read_completed_us}}},
                 {"kit_time", {{"clock", "kit_monotonic"}, {"receive_ms", receive_ms},
                               {"infer_start_ms", infer_start_ms}, {"infer_end_ms", infer_end_ms}}},
                 {"processing_ms", infer_end_ms - infer_start_ms}, {"result", std::move(body)}}).dump();
}
}
