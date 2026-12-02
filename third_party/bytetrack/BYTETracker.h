#pragma once

#include "STrack.h"
#include "rv_perception/tracker.h"

namespace rvp::bytetrack {
using Costs = std::vector<std::vector<float>>;
inline constexpr float forbidden_cost = 10.f;

struct Assignment {
    std::vector<std::pair<std::size_t, std::size_t>> matches;
    std::vector<std::size_t> unmatched_tracks;
    std::vector<std::size_t> unmatched_detections;
};

float iou(const Box&, const Box&);
Costs iou_distance(const std::vector<STrack*>&, const std::vector<Detection>&);
Assignment linear_assignment(const Costs&, std::size_t detection_count, float cost_limit);

class BYTETracker {
public:
    BYTETracker(ByteTrackConfig config, bool use_reid);
    std::vector<Observation> update(const std::vector<Detection>& high, const std::vector<Detection>& low,
                                    double capture_ms, double nominal_dt);
    void reset();

private:
    Assignment associate_high(const std::vector<STrack*>& pool, const std::vector<Detection>& high,
                              float cost_limit, std::vector<bool>& birth_blocked) const;
    void purge_expired(double captured_ms);
    void update_track_lists();
    void remove_duplicate_stracks();

    ByteTrackConfig config_;
    bool use_reid_;
    std::uint64_t frame_step_ = 0;
    std::int64_t last_track_id_ = 0;
    std::vector<STrack> tracked_stracks_;
    std::vector<STrack> lost_stracks_;
    byte_kalman::KalmanFilter kalman_filter_;
};
}
