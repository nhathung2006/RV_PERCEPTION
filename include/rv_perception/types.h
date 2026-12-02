#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rvp {
enum class PixelFormat { RGB888, NV12 };
struct FrameView {
    const std::uint8_t* data = nullptr;
    std::size_t bytes = 0;
    int width = 0, height = 0, stride = 0;
    PixelFormat format = PixelFormat::RGB888;
    bool full_range = true, bt709 = false;
};
struct TrackerFrameInfo {
    std::uint64_t frame_id = 0;
    double capture_monotonic_ms = 0;
};
// Internal continuous pixel-edge coordinates. Never serialized to the public API.
struct Box { float x1 = 0, y1 = 0, x2 = 0, y2 = 0, confidence = 0; };
struct Center { double x = 0, y = 0; };
struct Observation {
    Box box;
    std::optional<std::int64_t> track_id;
    std::optional<double> detection_confidence;
    std::optional<double> tracking_score;
    std::string status = "detected";
    std::string source = "yolo";
};
struct Object {
    std::optional<Center> center;
    std::optional<std::int64_t> track_id;
    std::optional<double> detection_confidence;
    std::optional<double> tracking_score;
    std::string status, source;
};
struct FrameResult {
    std::string session_id, mode = "detect", tracker_status = "not_implemented";
    std::uint64_t frame_id = 0;
    double capture_monotonic_ms = 0;
    int image_width = 0, image_height = 0;
    std::vector<Object> objects;
};
}
