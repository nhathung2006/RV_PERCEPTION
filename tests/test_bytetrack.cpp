#include "rv_perception/tracker.h"
#include "fixtures/bytetrack_upstream_reference.h"
#include "kalmanFilter.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace rvp;

const FrameView frame{nullptr, 0, 640, 480};

Box person(float x, float confidence = .9f) {
    return {x, 100, x + 50, 200, confidence};
}

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

const Observation& find(const std::vector<Observation>& observations, std::int64_t id) {
    for (const auto& observation : observations) {
        if (observation.track_id == id) return observation;
    }
    throw std::runtime_error("expected track ID missing");
}

template<class Operation>
void rejects(Operation operation, const char* message) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void reordered_detections_and_two_stage_matching() {
    auto tracker = make_bytetrack_tracker();
    auto first = tracker->update(frame, {person(100), person(300)}, {10, 1000});
    check(first.size() == 2 && first[0].track_id && first[1].track_id, "first-frame tracks confirmed");
    const auto left = *first[0].track_id;
    const auto right = *first[1].track_id;
    check(find(first, left).source == "bytetrack" && !find(first, left).tracking_score,
          "plain ByteTrack reports its source and no synthetic tracking score");
    auto second = tracker->update(frame, {person(301, .8f), person(102, .1f), person(500, .49f)}, {15, 1111.11});
    check(second.size() == 2, "low-confidence box cannot create a track");
    const auto& rescued = find(second, left);
    check(rescued.status == "tracking" && rescued.detection_confidence &&
          std::abs(*rescued.detection_confidence - .1) < 1e-6, "stage two rescues active track at the low threshold");
    check(find(second, right).box.x1 > 290, "reordered high detection preserves right-hand ID");
}

void tentative_tracks_and_elapsed_expiry() {
    ByteTrackConfig config;
    config.lost_timeout_ms = 500;
    auto tracker = make_bytetrack_tracker(config);
    check(tracker->update(frame, {person(100, .5f), person(300, .49f)}, {1, 10}).empty(),
          "detections below the birth threshold cannot create tracks");
    check(tracker->update(frame, {person(100, .6f)}, {4, 90}).empty(),
          "later high births remain tentative");
    auto confirmed = tracker->update(frame, {person(100)}, {8, 160});
    check(confirmed.size() == 1 && confirmed[0].track_id, "second high observation confirms tentative track");
    const auto id = *confirmed[0].track_id;
    auto lost = tracker->update(frame, {}, {200, 330});
    check(lost.size() == 1 && find(lost, id).status == "lost" &&
          !find(lost, id).detection_confidence, "confirmed loss is visible without detector confidence");
    auto low = tracker->update(frame, {person(100, .4f)}, {201, 470});
    check(find(low, id).status == "lost", "low detections cannot reactivate a lost track");
    auto revived = tracker->update(frame, {person(100)}, {202, 660});
    check(revived.size() == 1 && find(revived, id).status == "tracking", "ID survives the elapsed-time limit inclusively");
    check(tracker->update(frame, {}, {203, 720}).size() == 1, "second loss stays visible within its buffer");
    check(tracker->update(frame, {person(100)}, {205, 1160.1}).empty(),
          "expired ID is purged before association and replacement remains tentative");
    auto replacement = tracker->update(frame, {person(100)}, {206, 1250});
    check(replacement.size() == 1 && replacement[0].track_id && *replacement[0].track_id > id,
          "reappearance after timeout creates a new ID");
}

void metadata_validation_and_reset() {
    auto tracker = make_bytetrack_tracker();
    const auto original = tracker->update(frame, {person(100)}, {100, 1000});
    const auto id = *original.at(0).track_id;
    rejects([&] { tracker->update(frame, {}, {101, 1000}); }, "repeat timestamp accepted");
    rejects([&] { tracker->update(frame, {}, {99, 1001}); }, "decreasing frame ID accepted");
    auto resized = frame;
    resized.width = 800;
    rejects([&] { tracker->update(resized, {}, {120, 1010}); }, "resize without reset accepted");
    tracker->reset();
    const auto replacement = tracker->update(resized, {person(130)}, {1, 0});
    check(replacement.size() == 1 && replacement[0].track_id && *replacement[0].track_id > id,
          "reset allows fresh timing and resolution without reusing IDs");
}

void empty_rectangular_and_forbidden_assignments() {
    auto tracker = make_bytetrack_tracker();
    auto first = tracker->update(frame, {person(80), person(220), person(360)}, {1, 0});
    check(first.size() == 3, "empty track side can create eligible tracks");
    auto second = tracker->update(frame, {person(221)}, {2, 111.111});
    check(second.size() == 3 && find(second, *first[1].track_id).status == "tracking",
          "rectangular assignment matches one of three tracks");
    auto third = tracker->update(frame, {person(540, .55f)}, {3, 222.222});
    check(third.size() == 3, "all-forbidden assignment preserves every unmatched track");
    for (const auto& observation : third) check(observation.status == "lost", "forbidden pair was assigned");
    check(tracker->update(frame, {}, {4, 1000000}).empty(), "expired tracks cannot survive an unattended gap");
}

void upstream_nominal_prediction_and_irregular_motion() {
    auto tracker = make_bytetrack_tracker();
    const auto first = tracker->update(frame, {person(100)}, {1, 0});
    const auto id = *first.at(0).track_id;
    const auto second = tracker->update(frame, {person(110)}, {2, 1000.0 / 9});
    // Upstream predicts x=125 with Pxx=164.0625, then applies gain 164.0625/(164.0625+25).
    check(std::abs(find(second, id).box.x1 - 108.677686f) < 1e-3f,
          "nominal step differs from the upstream Kalman position update");
    const auto third = tracker->update(frame, {}, {7, 594});
    const auto& predicted = find(third, id);
    check(predicted.status == "lost" && std::isfinite(predicted.box.x1) &&
          predicted.box.x1 > find(second, id).box.x1 && predicted.box.x2 > predicted.box.x1,
          "irregular substeps propagate finite motion");
    check(find(tracker->update(frame, {person(120)}, {11, 680}), id).status == "tracking",
          "irregular timing still permits plausible reactivation");
}

void four_dimensional_mahalanobis_gate_uses_covariance_correlation() {
    byte_kalman::KalmanFilter kalman;
    KAL_HDATA projection;
    projection.first.setZero();
    projection.second << 4, 2, 0, 0,
                         2, 5, 0, 0,
                         0, 0, 9, 0,
                         0, 0, 0, 16;
    const DETECTBOX near_residual(2, 1, 3, 4);
    const DETECTBOX far_residual(4, 2, 6, 8);
    // L^-1 maps the near residual to (1, 0, 1, 1); doubling it quadruples the squared norm.
    const float near_distance = kalman.gating_distance(projection, near_residual);
    const float far_distance = kalman.gating_distance(projection, far_residual);
    const double threshold = byte_kalman::KalmanFilter::chi2inv95[4];
    check(std::abs(near_distance - 3) < 1e-6f && near_distance <= threshold,
          "correlated 4D projection must accept the near observation");
    check(std::abs(far_distance - 12) < 1e-6f && far_distance > threshold,
          "correlated 4D projection must reject the distant observation");
}

void nominal_cadence_matches_upstream_observed_tracks() {
    using namespace bytetrack_upstream_fixture;
    auto tracker = make_bytetrack_tracker();
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        std::vector<Box> detections;
        for (const auto& input : inputs[i]) detections.push_back(person(input.x1, input.confidence));
        auto actual = tracker->update(frame, detections, {i + 1, double(i) * 1000 / 9});
        actual.erase(std::remove_if(actual.begin(), actual.end(), [](const auto& observation) {
            return observation.status == "lost";
        }), actual.end());
        check(actual.size() == observed[i].size(), "nominal confirmed track count differs from upstream");
        for (const auto& track : observed[i]) {
            const auto& observation = find(actual, track.id);
            check(std::abs(observation.box.x1 - track.x1) < 1e-3f &&
                  std::abs(observation.box.x2 - track.x2) < 1e-3f &&
                  std::abs(observation.box.y1 - 100) < 1e-3f &&
                  std::abs(observation.box.y2 - 200) < 1e-3f,
                  "nominal Kalman estimate differs from upstream");
            check(observation.detection_confidence &&
                  std::abs(*observation.detection_confidence - track.confidence) < 1e-6,
                  "nominal association confidence differs from upstream");
        }
    }
}

void prediction_configuration_bounds_nominal_substeps() {
    ByteTrackConfig fast;
    fast.nominal_fps = 1000000000;
    rejects([&] { make_bytetrack_tracker(fast); }, "factory accepted a billion nominal FPS");
    ByteTrackConfig boundary;
    boundary.nominal_fps = 64;
    boundary.lost_timeout_ms = 4000;
    check(make_bytetrack_tracker(boundary)->ready(), "factory rejected the 256-step prediction bound");
    boundary.lost_timeout_ms = 4000.001;
    rejects([&] { make_bytetrack_tracker(boundary); }, "factory accepted a timeout above the prediction bound");
}
}

int main() {
    try {
        reordered_detections_and_two_stage_matching();
        tentative_tracks_and_elapsed_expiry();
        metadata_validation_and_reset();
        empty_rectangular_and_forbidden_assignments();
        upstream_nominal_prediction_and_irregular_motion();
        four_dimensional_mahalanobis_gate_uses_covariance_correlation();
        nominal_cadence_matches_upstream_observed_tracks();
        prediction_configuration_bounds_nominal_substeps();
        std::cout << "bytetrack: 8 scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
