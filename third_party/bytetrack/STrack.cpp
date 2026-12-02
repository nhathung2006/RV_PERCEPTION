#include "STrack.h"

#include <algorithm>
#include <cmath>

namespace rvp::bytetrack {
DETECTBOX STrack::to_xyah(const Box& box) {
    const float width = box.x2 - box.x1;
    const float height = box.y2 - box.y1;
    return DETECTBOX(box.x1 + width / 2, box.y1 + height / 2, width / height, height);
}

void STrack::activate(const byte_kalman::KalmanFilter& kalman, const Detection& detection,
                     std::int64_t next_id, std::uint64_t step, double captured_ms) {
    track_id = next_id;
    const auto initial = kalman.initiate(to_xyah(detection.box));
    mean_ = initial.first;
    covariance_ = initial.second;
    box = detection.box;
    feature = detection.feature;
    state = TrackState::Tracked;
    is_activated = step == 1;
    last_seen_ms = captured_ms;
    last_step_ = start_step_ = step;
}

void STrack::update(const byte_kalman::KalmanFilter& kalman, const Detection& detection,
                   std::uint64_t step, double captured_ms) {
    const auto estimate = kalman.update(mean_, covariance_, to_xyah(detection.box));
    mean_ = estimate.first;
    covariance_ = estimate.second;
    box = detection.box;
    refresh_box();
    state = TrackState::Tracked;
    is_activated = true;
    last_step_ = step;
    last_seen_ms = captured_ms;
}

void STrack::re_activate(const byte_kalman::KalmanFilter& kalman, const Detection& detection,
                        std::uint64_t step, double captured_ms) {
    update(kalman, detection, step, captured_ms);
}

void STrack::refresh_box() {
    const float height = mean_[3];
    const float width = mean_[2] * height;
    const float x1 = mean_[0] - width / 2;
    const float y1 = mean_[1] - height / 2;
    const float x2 = x1 + width;
    const float y2 = y1 + height;
    if (std::isfinite(x1) && std::isfinite(y1) && std::isfinite(x2) && std::isfinite(y2) &&
        x2 > x1 && y2 > y1) {
        box = {x1, y1, x2, y2, box.confidence};
    }
}

void STrack::multi_predict(const std::vector<STrack*>& tracks, const byte_kalman::KalmanFilter& kalman,
                           double nominal_dt) {
    for (auto* track : tracks) {
        if (track->state != TrackState::Tracked) track->mean_[7] = 0;
        for (double remaining = nominal_dt; remaining > 0;) {
            const double step = std::min(1.0, remaining);
            kalman.predict(track->mean_, track->covariance_, static_cast<float>(step));
            remaining -= step;
        }
        track->refresh_box();
    }
}

KAL_HDATA STrack::project(const byte_kalman::KalmanFilter& kalman) const {
    return kalman.project(mean_, covariance_);
}

void STrack::mark_lost() { state = TrackState::Lost; }
void STrack::mark_removed() { state = TrackState::Removed; }
std::uint64_t STrack::age() const { return last_step_ - start_step_; }

std::optional<Embedding> normalize_embedding(Embedding embedding) {
    double squared_norm = 0;
    for (const float value : embedding) {
        if (!std::isfinite(value)) return std::nullopt;
        squared_norm += double(value) * value;
    }
    if (squared_norm <= 0) return std::nullopt;
    const double norm = std::sqrt(squared_norm);
    for (float& value : embedding) value = static_cast<float>(value / norm);
    return embedding;
}

float cosine_similarity(const Embedding& left, const Embedding& right) {
    double dot = 0;
    for (std::size_t i = 0; i < left.size(); ++i) dot += double(left[i]) * right[i];
    return static_cast<float>(std::clamp(dot, -1.0, 1.0));
}

void STrack::update_feature(const std::optional<Embedding>& sample, float old_weight, float min_cosine) {
    if (!sample) return;
    if (!feature) {
        feature = sample;
        return;
    }
    if (cosine_similarity(*feature, *sample) < min_cosine) return;
    Embedding blended;
    for (std::size_t i = 0; i < blended.size(); ++i) {
        blended[i] = old_weight * (*feature)[i] + (1 - old_weight) * (*sample)[i];
    }
    if (auto normalized = normalize_embedding(blended)) feature = normalized;
}
}
