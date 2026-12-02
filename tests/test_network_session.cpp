#include "rv_perception/network_session.h"
#include "rv_perception/tracker.h"

#include <nlohmann/json.hpp>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace rvp;
using namespace rvp::net;
using Json = nlohmann::json;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class Operation>
void rejects(Operation operation, const char* code) {
    try {
        operation();
    } catch (const ProtocolError& error) {
        check(error.code() == code, "incorrect session protocol error code");
        return;
    }
    throw std::runtime_error("accepted invalid session input");
}

class RecordedDetector : public IDetector {
public:
    std::vector<Box> detect(const FrameView& frame) override {
        if (frame.data[0] == 2) throw std::runtime_error("recorded RKNN failure");
        if (frame.data[0] == 0) return {};
        ++person_reads_;
        const float left = person_reads_ == 1 ? 100 : 110;
        return {{left, 100, left + 40, 200, .9f}};
    }
private:
    unsigned person_reads_ = 0;
};

Json start_message() {
    return {{"protocol", "rvp-live"}, {"version", 1}, {"type", "start"},
            {"source_stream_id", "Logi_42-pc"}, {"width", 640}, {"height", 480},
            {"format", "RGB888"}, {"source_clock", "pc_monotonic"},
            {"source_time_kind", "read_completed"}};
}

void clock_domains_tracking_and_reconnect() {
    const auto hello = Json::parse(hello_json());
    check(hello == Json({{"protocol", "rvp-live"}, {"version", 1}, {"type", "hello"},
                        {"format", "RGB888"}, {"max_width", 1280}, {"max_height", 720},
                        {"max_payload_bytes", 2764800}, {"max_json_bytes", 262144}, {"fps_limit", 9}}),
          "unexpected hello wire contract");
    Perception perception(std::make_unique<RecordedDetector>(), make_bytetrack_tracker());
    LiveSession session(perception);
    const auto ready = Json::parse(session.start(start_message().dump()));
    check(ready.at("type") == "ready" && ready.at("source_stream_id") == "Logi_42-pc" &&
          ready.at("width") == 640 && ready.at("height") == 480 && ready.at("fps_limit") == 9 &&
          !ready.at("session_id").get<std::string>().empty(), "ready did not echo negotiated session");

    const std::uint64_t epoch = UINT64_MAX - 5000000;
    FramePacket frame{{7, epoch, 640, 480, 921600}, std::vector<std::uint8_t>(921600)};
    frame.rgb[0] = 1;
    const auto first = Json::parse(session.process(frame, 1));
    const auto& body = first.at("result");
    const auto& person = body.at("objects").at(0);
    check(first.at("source_time") == Json({{"clock", "pc_monotonic"}, {"kind", "read_completed"}, {"us", epoch}}),
          "raw source clock is no longer present in result");
    check(first.at("frame_id") == 7 && first.at("session_id") == ready.at("session_id") &&
          first.at("source_stream_id") == ready.at("source_stream_id"), "result does not echo the input frame identity");
    const auto& kit = first.at("kit_time");
    check(kit.at("clock") == "kit_monotonic" && kit.at("receive_ms") == 1 &&
          kit.at("infer_end_ms") >= kit.at("infer_start_ms") && first.at("processing_ms") >= 0,
          "reply does not preserve the separate kit clock");
    check(body.size() == 7 && body.at("coordinate_space") == "image_normalized" &&
          body.at("coordinate_format") == "center_xy" && body.at("mode") == "tracking" &&
          !body.contains("schema_version") && !body.contains("capture_monotonic_ms") &&
          person.size() == 7 && person.at("center") == Json::array({0.1875, 0.3125}),
          "body does not preserve the public center-only contract");

    frame.header.frame_id = 23;
    frame.header.source_read_completed_us += 100000;
    frame.rgb[0] = 0;
    const auto second = Json::parse(session.process(frame, kit_monotonic_ms()));
    const auto& lost = second.at("result").at("objects").at(0);
    check(second.at("frame_id") == 23 && lost.at("track_id") == person.at("track_id") &&
          lost.at("status") == "lost" && lost.at("center").is_null(),
          "skipped IDs or large kit-time gaps broke source-time tracking");
    rejects([&] { session.process(frame, 0); }, "invalid_frame");
    frame.header.frame_id = 24;
    rejects([&] { session.process(frame, 0); }, "invalid_frame");
    frame.header.source_read_completed_us += 1;
    frame.header.width = 320;
    frame.header.payload_bytes = 460800;
    rejects([&] { session.process(frame, 0); }, "invalid_frame");

    LiveSession reconnected(perception);
    auto resized = start_message();
    resized["width"] = 320;
    const auto new_ready = Json::parse(reconnected.start(resized.dump()));
    frame.header.frame_id = 1;
    frame.header.source_read_completed_us = 5;
    frame.rgb.resize(460800);
    frame.rgb[0] = 1;
    const auto restarted = Json::parse(reconnected.process(frame, kit_monotonic_ms()));
    const auto& new_person = restarted.at("result").at("objects").at(0);
    check(new_ready.at("session_id") != ready.at("session_id") &&
          restarted.at("session_id") == new_ready.at("session_id") &&
          new_person.at("track_id") != person.at("track_id") &&
          new_person.at("center").at(0) == 0.40625,
          "reconnect did not reset tracker/time while preserving the detector instance");
}

void malformed_start_and_inference_failure() {
    Perception perception(std::make_unique<RecordedDetector>());
    LiveSession session(perception, 8);
    auto start = start_message();
    start["version"] = true;
    rejects([&] { session.start(start.dump()); }, "invalid_frame");
    start["version"] = 2;
    rejects([&] { session.start(start.dump()); }, "unsupported_version");
    start["version"] = 1;
    start["width"] = UINT64_MAX;
    rejects([&] { session.start(start.dump()); }, "invalid_frame");
    start["width"] = 640;
    start["source_stream_id"] = "a b";
    rejects([&] { session.start(start.dump()); }, "invalid_frame");
    start["source_stream_id"] = std::string(65, 'a');
    rejects([&] { session.start(start.dump()); }, "invalid_frame");
    rejects([&] { session.start("{bad"); }, "invalid_frame");
    check(Json::parse(session.start(start_message().dump())).at("fps_limit") == 8,
          "ready did not advertise configured cadence");
    FramePacket frame{{1, 0, 640, 480, 921600}, {2}};
    rejects([&] { session.process(frame, 0); }, "invalid_frame");
    frame.rgb.resize(921600);
    try {
        session.process(frame, kit_monotonic_ms());
    } catch (const ModelError& error) {
        check(std::string(error.what()) == "recorded RKNN failure", "model failure lost its cause");
        return;
    }
    throw std::runtime_error("model failure did not escape as fatal");
}

void inference_cadence_enforces_nine_fps_and_cancels() {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    FrameCadence cadence(60);
    check(cadence.fps_limit() == 9, "receiver advertised more than nine FPS");
    check(cadence.wait({}), "first frame did not start immediately");
    const auto first = Clock::now();
    check(cadence.wait({}), "next frame did not start");
    check(Clock::now() - first >= 105ms, "receiver exceeded configured inference cadence");

    FrameCadence slow(1);
    check(slow.fps_limit() == 1 && slow.wait({}), "receiver ignored a configured lower limit");
    const auto start = Clock::now();
    check(!slow.wait([&] { return Clock::now() - start > 25ms; }), "cadence wait ignored cancellation");
    check(Clock::now() - start < 500ms, "cadence wait only checked for cancellation after its full interval");
}
}

int main() {
    try {
        clock_domains_tracking_and_reconnect();
        malformed_start_and_inference_failure();
        inference_cadence_enforces_nine_fps_and_cancels();
        std::cout << "network_session: 3 scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
