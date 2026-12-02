#include "rv_perception/tracker.h"

#include "BYTETracker.h"
#include "rv_perception/geometry.h"

#include <cmath>
#include <stdexcept>

namespace rvp {
namespace {
bool is_probability(float value) {
    return std::isfinite(value) && value >= 0 && value <= 1;
}

class ByteTrackAdapter final : public ITracker {
public:
    ByteTrackAdapter(const ByteTrackConfig& config, std::unique_ptr<IReId> reid)
        : config_(config), reid_(std::move(reid)), tracker_(config, bool(reid_)) {}

    bool ready() const noexcept override { return true; }
    const char* unavailable_reason() const noexcept override { return ""; }

    void reset() override {
        tracker_.reset();
        last_frame_.reset();
    }

    std::vector<Observation> update(const FrameView& frame, const std::vector<Box>& boxes,
                                    const TrackerFrameInfo& info) override {
        validate_frame(frame, info);
        std::vector<bytetrack::Detection> high, low;
        std::vector<Box> high_boxes;
        for (const auto& box : boxes) {
            if (!is_probability(box.confidence) || box.confidence < config_.low_threshold) continue;
            const auto clipped = clip_box(box, frame.width, frame.height);
            if (!clipped || !bytetrack::STrack::to_xyah(*clipped).allFinite()) continue;
            if (box.confidence >= config_.high_threshold) {
                high.push_back({*clipped, std::nullopt});
                if (reid_) high_boxes.push_back(*clipped);
            } else {
                low.push_back({*clipped, std::nullopt});
            }
        }
        if (reid_ && !high_boxes.empty()) {
            auto features = reid_->extract(frame, high_boxes);
            if (features.size() != high.size()) throw std::runtime_error("ReID feature count differs from high detections");
            for (std::size_t i = 0; i < high.size(); ++i) {
                if (features[i]) high[i].feature = bytetrack::normalize_embedding(*features[i]);
            }
        }
        const double dt = last_frame_
            ? (info.capture_monotonic_ms - last_frame_->capture_monotonic_ms) / (1000.0 / config_.nominal_fps)
            : 0;
        auto observations = tracker_.update(high, low, info.capture_monotonic_ms, dt);
        last_frame_ = info;
        width_ = frame.width;
        height_ = frame.height;
        return observations;
    }

private:
    void validate_frame(const FrameView& frame, const TrackerFrameInfo& info) const {
        if (frame.width <= 0 || frame.height <= 0) throw std::invalid_argument("invalid ByteTrack frame dimensions");
        if (!std::isfinite(info.capture_monotonic_ms) || info.capture_monotonic_ms < 0) {
            throw std::invalid_argument("invalid ByteTrack capture timestamp");
        }
        if (!last_frame_) return;
        if (info.frame_id <= last_frame_->frame_id ||
            info.capture_monotonic_ms <= last_frame_->capture_monotonic_ms) {
            throw std::invalid_argument("ByteTrack requires increasing frame IDs and capture timestamps");
        }
        if (frame.width != width_ || frame.height != height_) {
            throw std::invalid_argument("ByteTrack requires reset before frame dimensions change");
        }
    }

    ByteTrackConfig config_;
    std::unique_ptr<IReId> reid_;
    bytetrack::BYTETracker tracker_;
    std::optional<TrackerFrameInfo> last_frame_;
    int width_ = 0;
    int height_ = 0;
};
}

void validate_bytetrack_config(const ByteTrackConfig& config) {
    if (!is_probability(config.low_threshold) || !is_probability(config.high_threshold) ||
        !is_probability(config.new_track_threshold) || config.low_threshold >= config.high_threshold ||
        config.high_threshold > config.new_track_threshold) {
        throw std::invalid_argument("ByteTrack thresholds must satisfy 0 <= low < high <= new <= 1");
    }
    if (!is_probability(config.match_cost_limit) || !is_probability(config.second_match_cost_limit) ||
        !is_probability(config.unconfirmed_match_cost_limit)) {
        throw std::invalid_argument("ByteTrack assignment cost limits must be in [0, 1]");
    }
    if (!std::isfinite(config.lost_timeout_ms) || config.lost_timeout_ms <= 0 || config.nominal_fps <= 0) {
        throw std::invalid_argument("ByteTrack requires a positive finite lost timeout and positive nominal FPS");
    }
    constexpr double maximum_prediction_steps = 256;
    const double buffer_in_nominal_steps = config.lost_timeout_ms / (1000.0 / config.nominal_fps);
    if (buffer_in_nominal_steps > maximum_prediction_steps) {
        throw std::invalid_argument("ByteTrack lost timeout exceeds 256 nominal prediction steps");
    }
    if (!is_probability(config.reid_weight) || !is_probability(config.ema_alpha) ||
        !std::isfinite(config.min_cosine) || config.min_cosine < -1 || config.min_cosine > 1 ||
        !std::isfinite(config.cosine_margin) || config.cosine_margin < 0 || config.cosine_margin > 2) {
        throw std::invalid_argument("invalid ByteTrack ReID configuration");
    }
}

std::unique_ptr<ITracker> make_bytetrack_tracker(const ByteTrackConfig& config, std::unique_ptr<IReId> reid) {
    validate_bytetrack_config(config);
    return std::make_unique<ByteTrackAdapter>(config, std::move(reid));
}
}
