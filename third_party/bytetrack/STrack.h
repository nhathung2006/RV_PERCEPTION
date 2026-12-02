#pragma once

#include "kalmanFilter.h"
#include "rv_perception/reid.h"

namespace rvp::bytetrack {
enum class TrackState { Tracked, Lost, Removed };

struct Detection {
    Box box;
    std::optional<Embedding> feature;
};

class STrack {
public:
    void activate(const byte_kalman::KalmanFilter&, const Detection&, std::int64_t next_id,
                  std::uint64_t step, double captured_ms);
    void update(const byte_kalman::KalmanFilter&, const Detection&, std::uint64_t step, double captured_ms);
    void re_activate(const byte_kalman::KalmanFilter&, const Detection&, std::uint64_t step, double captured_ms);
    void update_feature(const std::optional<Embedding>&, float old_weight, float min_cosine);
    void mark_lost();
    void mark_removed();
    static void multi_predict(const std::vector<STrack*>&, const byte_kalman::KalmanFilter&, double nominal_dt);
    static DETECTBOX to_xyah(const Box&);
    KAL_HDATA project(const byte_kalman::KalmanFilter&) const;
    std::uint64_t age() const;

    bool is_activated = false;
    std::int64_t track_id = 0;
    TrackState state = TrackState::Tracked;
    Box box;
    double last_seen_ms = 0;
    std::optional<Embedding> feature;

private:
    void refresh_box();

    KAL_MEAN mean_;
    KAL_COVA covariance_;
    std::uint64_t last_step_ = 0;
    std::uint64_t start_step_ = 0;
};

std::optional<Embedding> normalize_embedding(Embedding);
float cosine_similarity(const Embedding&, const Embedding&);
}
