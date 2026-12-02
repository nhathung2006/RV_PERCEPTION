#include "BYTETracker.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace rvp::bytetrack {
namespace {
struct BestCosines {
    float best = -std::numeric_limits<float>::infinity();
    float second = best;

    void add(float cosine) {
        if (cosine > best) {
            second = best;
            best = cosine;
        } else if (cosine > second) {
            second = cosine;
        }
    }

    bool wins(float cosine, float margin) const {
        const float competitor = cosine == best ? second : best;
        return cosine - competitor >= margin;
    }
};

void erase_removed(std::vector<STrack>& tracks) {
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [](const auto& track) {
        return track.state == TrackState::Removed;
    }), tracks.end());
}
}

BYTETracker::BYTETracker(ByteTrackConfig config, bool use_reid)
    : config_(config), use_reid_(use_reid) {}

void BYTETracker::reset() {
    tracked_stracks_.clear();
    lost_stracks_.clear();
    frame_step_ = 0;
}

void BYTETracker::purge_expired(double captured_ms) {
    for (auto* tracks : {&tracked_stracks_, &lost_stracks_}) {
        for (auto& track : *tracks) {
            if (captured_ms - track.last_seen_ms > config_.lost_timeout_ms) track.mark_removed();
        }
        erase_removed(*tracks);
    }
}

Assignment BYTETracker::associate_high(const std::vector<STrack*>& pool, const std::vector<Detection>& high,
                                       float cost_limit, std::vector<bool>& birth_blocked) const {
    if (!use_reid_ || pool.empty() || high.empty()) {
        return linear_assignment(iou_distance(pool, high), high.size(), cost_limit);
    }

    Costs appearance_costs(pool.size(), std::vector<float>(high.size(), forbidden_cost));
    const float missing = std::numeric_limits<float>::quiet_NaN();
    Costs candidate_cosines(pool.size(), std::vector<float>(high.size(), missing));
    std::vector<BestCosines> row_cosines(pool.size()), column_cosines(high.size());
    for (std::size_t i = 0; i < pool.size(); ++i) {
        const auto& track = *pool[i];
        if (!track.feature) continue;
        const auto prediction = track.project(kalman_filter_);
        for (std::size_t j = 0; j < high.size(); ++j) {
            if (!high[j].feature) continue;
            const float cosine = cosine_similarity(*track.feature, *high[j].feature);
            const float iou_cost = 1 - iou(track.box, high[j].box);
            const float cost = (1 - config_.reid_weight) * iou_cost + config_.reid_weight * (1 - cosine) / 2;
            if (cosine < config_.min_cosine || cost > cost_limit) continue;

            const float squared_mahalanobis =
                kalman_filter_.gating_distance(prediction, STrack::to_xyah(high[j].box));
            if (!(squared_mahalanobis <= byte_kalman::KalmanFilter::chi2inv95[4])) continue;
            appearance_costs[i][j] = cost;
            candidate_cosines[i][j] = cosine;
            row_cosines[i].add(cosine);
            column_cosines[j].add(cosine);
        }
    }

    std::vector<bool> accepted_rows(pool.size()), accepted_columns(high.size());
    for (std::size_t i = 0; i < pool.size(); ++i) {
        for (std::size_t j = 0; j < high.size(); ++j) {
            const float cosine = candidate_cosines[i][j];
            if (!std::isfinite(cosine)) continue;
            if (row_cosines[i].wins(cosine, config_.cosine_margin) &&
                column_cosines[j].wins(cosine, config_.cosine_margin)) {
                accepted_rows[i] = true;
                accepted_columns[j] = true;
            } else {
                appearance_costs[i][j] = forbidden_cost;
                birth_blocked[j] = true;
            }
        }
    }
    auto appearance = linear_assignment(appearance_costs, high.size(), cost_limit);
    if (appearance.unmatched_tracks.empty() || appearance.unmatched_detections.empty()) return appearance;

    // Reserve confident appearance pairs before considering any missing-feature fallback.
    const auto& rows = appearance.unmatched_tracks;
    const auto& columns = appearance.unmatched_detections;
    Costs fallback_costs(rows.size(), std::vector<float>(columns.size(), forbidden_cost));
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const auto i = rows[r];
        if (!accepted_rows[i] && std::isfinite(row_cosines[i].best)) continue;
        const auto& track = *pool[i];
        for (std::size_t c = 0; c < columns.size(); ++c) {
            const auto j = columns[c];
            if (!accepted_columns[j] && std::isfinite(column_cosines[j].best)) continue;
            if (track.feature && high[j].feature) continue;
            const float iou_cost = 1 - iou(track.box, high[j].box);
            if (track.state != TrackState::Lost || iou_cost <= .5f) fallback_costs[r][c] = iou_cost;
        }
    }
    auto fallback = linear_assignment(fallback_costs, columns.size(), cost_limit);
    for (const auto& [r, c] : fallback.matches) appearance.matches.emplace_back(rows[r], columns[c]);
    for (auto& r : fallback.unmatched_tracks) r = rows[r];
    for (auto& c : fallback.unmatched_detections) c = columns[c];
    appearance.unmatched_tracks = std::move(fallback.unmatched_tracks);
    appearance.unmatched_detections = std::move(fallback.unmatched_detections);
    return appearance;
}

std::vector<Observation> BYTETracker::update(const std::vector<Detection>& high,
                                             const std::vector<Detection>& low,
                                             double captured_ms, double nominal_dt) {
    ++frame_step_;
    purge_expired(captured_ms);

    // Upstream stage 1 separates short-lived tentative tracks from the confirmed pool.
    std::vector<STrack*> unconfirmed, strack_pool;
    for (auto& track : tracked_stracks_) {
        (track.is_activated ? strack_pool : unconfirmed).push_back(&track);
    }
    for (auto& track : lost_stracks_) strack_pool.push_back(&track);

    // Upstream stage 2 predicts confirmed and lost tracks before high-score LAPJV.
    STrack::multi_predict(strack_pool, kalman_filter_, nominal_dt);
    std::vector<bool> birth_blocked(high.size());
    const auto first = associate_high(strack_pool, high, config_.match_cost_limit, birth_blocked);
    for (const auto& [i, j] : first.matches) {
        auto& track = *strack_pool[i];
        if (track.state == TrackState::Tracked) {
            track.update(kalman_filter_, high[j], frame_step_, captured_ms);
        } else {
            track.re_activate(kalman_filter_, high[j], frame_step_, captured_ms);
        }
        track.update_feature(high[j].feature, config_.ema_alpha, config_.min_cosine);
    }

    // Upstream stage 3 allows low-score IoU to rescue unmatched active tracks only.
    std::vector<STrack*> active_unmatched;
    for (const auto i : first.unmatched_tracks) {
        if (strack_pool[i]->state == TrackState::Tracked) active_unmatched.push_back(strack_pool[i]);
    }
    const auto second = linear_assignment(iou_distance(active_unmatched, low), low.size(),
                                          config_.second_match_cost_limit);
    for (const auto& [i, j] : second.matches) {
        active_unmatched[i]->update(kalman_filter_, low[j], frame_step_, captured_ms);
    }
    for (const auto i : second.unmatched_tracks) active_unmatched[i]->mark_lost();

    std::vector<Detection> remaining_high;
    for (const auto j : first.unmatched_detections) {
        if (!birth_blocked[j]) remaining_high.push_back(high[j]);
    }
    if (use_reid_ && !remaining_high.empty()) STrack::multi_predict(unconfirmed, kalman_filter_, nominal_dt);
    std::vector<bool> tentative_birth_blocked(remaining_high.size());
    const float tentative_limit = config_.unconfirmed_match_cost_limit;
    const auto tentative = associate_high(unconfirmed, remaining_high, tentative_limit, tentative_birth_blocked);
    for (const auto& [i, j] : tentative.matches) {
        auto& track = *unconfirmed[i];
        track.update(kalman_filter_, remaining_high[j], frame_step_, captured_ms);
        track.update_feature(remaining_high[j].feature, config_.ema_alpha, config_.min_cosine);
    }
    for (const auto i : tentative.unmatched_tracks) unconfirmed[i]->mark_removed();

    // Upstream stage 4 initializes eligible unmatched high-score detections.
    for (const auto j : tentative.unmatched_detections) {
        const auto& detection = remaining_high[j];
        if (tentative_birth_blocked[j] || detection.box.confidence < config_.new_track_threshold) continue;
        if (last_track_id_ == std::numeric_limits<std::int64_t>::max()) {
            throw std::overflow_error("ByteTrack session track IDs exhausted");
        }
        tracked_stracks_.emplace_back();
        tracked_stracks_.back().activate(kalman_filter_, detection, ++last_track_id_, frame_step_, captured_ms);
    }

    // Upstream stage 5 reconciles track lists and removes duplicate active/lost tracks.
    update_track_lists();
    remove_duplicate_stracks();

    const char* source = use_reid_ ? "bytetrack_reid" : "bytetrack";
    std::vector<Observation> observations;
    for (const auto& track : tracked_stracks_) {
        if (track.is_activated) {
            observations.push_back({track.box, track.track_id, track.box.confidence, std::nullopt,
                                    "tracking", source});
        }
    }
    for (const auto& track : lost_stracks_) {
        observations.push_back({track.box, track.track_id, std::nullopt, std::nullopt, "lost", source});
    }
    return observations;
}

void BYTETracker::update_track_lists() {
    for (auto& track : lost_stracks_) {
        if (track.state == TrackState::Tracked) tracked_stracks_.push_back(std::move(track));
    }
    lost_stracks_.erase(std::remove_if(lost_stracks_.begin(), lost_stracks_.end(), [](const auto& track) {
        return track.state != TrackState::Lost;
    }), lost_stracks_.end());

    for (auto& track : tracked_stracks_) {
        if (track.state == TrackState::Lost) lost_stracks_.push_back(std::move(track));
    }
    tracked_stracks_.erase(std::remove_if(tracked_stracks_.begin(), tracked_stracks_.end(), [](const auto& track) {
        return track.state != TrackState::Tracked;
    }), tracked_stracks_.end());
}

void BYTETracker::remove_duplicate_stracks() {
    for (auto& active : tracked_stracks_) {
        for (auto& lost : lost_stracks_) {
            // Confirmed ReID tracks retain their IDs during overlap, including when a crop lacks a feature.
            if (use_reid_ && active.is_activated && lost.is_activated) continue;
            if (1 - iou(active.box, lost.box) >= .15f) continue;
            if (active.feature && lost.feature &&
                cosine_similarity(*active.feature, *lost.feature) < config_.min_cosine) continue;
            if (active.age() > lost.age()) lost.mark_removed();
            else active.mark_removed();
        }
    }
    erase_removed(tracked_stracks_);
    erase_removed(lost_stracks_);
}
}
