#include "rv_perception/tracker.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace rvp;

const FrameView frame{nullptr, 0, 640, 480};

Box person(float x, float confidence = .9f) {
    return {x, 100, x + 65, 200, confidence};
}

Embedding axis(std::size_t dimension, float magnitude = 1) {
    Embedding value{};
    value.at(dimension) = magnitude;
    return value;
}

using Features = std::vector<std::optional<Embedding>>;

class ScriptedReid final : public IReId {
public:
    explicit ScriptedReid(std::vector<Features> outputs) : outputs_(std::move(outputs)) {}

    Features extract(const FrameView&, const std::vector<Box>& high) override {
        for (const auto& detection : high) {
            if (detection.confidence < .5f) throw std::runtime_error("low detection sent to ReID");
        }
        return outputs_.at(next_++);
    }

private:
    std::vector<Features> outputs_;
    std::size_t next_ = 0;
};

std::unique_ptr<ITracker> tracker_with(std::vector<Features> outputs, ByteTrackConfig config = {}) {
    return make_bytetrack_tracker(config, std::make_unique<ScriptedReid>(std::move(outputs)));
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

void appearance_keeps_ids_when_iou_prefers_swaps() {
    auto tracker = tracker_with({{axis(0, 2), axis(1)}, {axis(1, 3), axis(0, 4)}});
    auto first = tracker->update(frame, {person(100), person(120)}, {1, 0});
    check(first.size() == 2, "two crossing IDs initialized");
    auto crossed = tracker->update(frame, {person(100, .81f), person(120, .91f)}, {2, 111.111});
    const auto& left_id = find(crossed, *first.at(0).track_id);
    const auto& right_id = find(crossed, *first.at(1).track_id);
    check(left_id.source == "bytetrack_reid" && left_id.status == "tracking" &&
          left_id.detection_confidence && std::abs(*left_id.detection_confidence - .91) < 1e-6 &&
          right_id.detection_confidence && std::abs(*right_id.detection_confidence - .81) < 1e-6,
          "valid normalized appearance keeps IDs through overlapping motion");
}

void missing_feature_keeps_detection_index() {
    auto tracker = tracker_with({{axis(0), axis(1)}, {std::nullopt, axis(0)}});
    auto first = tracker->update(frame, {person(100), person(300)}, {1, 0});
    auto second = tracker->update(frame, {person(301, .81f), person(101, .91f)}, {2, 111.111});
    for (const auto& initial : first) {
        check(find(second, *initial.track_id).status == "tracking", "missing feature shifted a valid detection index");
    }
}

void low_confidence_cannot_poison_appearance() {
    ByteTrackConfig config;
    config.ema_alpha = 0;
    auto tracker = tracker_with({{axis(0), axis(1)}, {axis(1)}, {axis(0), axis(1)}}, config);
    auto first = tracker->update(frame, {person(100), person(300)}, {1, 0});
    auto second = tracker->update(frame, {person(101, .45f), person(301)}, {2, 111.111});
    const auto left = *first.at(0).track_id;
    check(find(second, left).status == "tracking", "active appearance track accepts a low IoU rescue");
    auto third = tracker->update(frame, {person(102), person(302)}, {3, 222.222});
    check(find(third, left).status == "tracking", "low-confidence observation changed the feature template");
}

void ambiguous_appearance_does_not_match_or_create_duplicates() {
    auto tracker = tracker_with({{axis(0), axis(0)}, {axis(0), axis(0)}, {axis(0), axis(0)}});
    auto first = tracker->update(frame, {person(100), person(130)}, {1, 0});
    auto second = tracker->update(frame, {person(112), person(118)}, {2, 111.111});
    check(second.size() == 2, "ambiguous appearance removed a confirmed track");
    auto third = tracker->update(frame, {person(112), person(118)}, {3, 222.222});
    check(third.size() == 2, "ambiguous detections produced duplicate births");
    for (const auto& initial : first) {
        check(find(second, *initial.track_id).status == "lost" &&
              find(third, *initial.track_id).status == "lost", "ambiguous appearance forced an ID assignment");
    }
}

void invalid_embedding_uses_iou_and_bad_result_size_is_rejected() {
    auto nan = axis(0);
    nan[8] = std::numeric_limits<float>::quiet_NaN();
    auto tracker = tracker_with({{axis(0)}, {}, {nan}});
    auto first = tracker->update(frame, {person(100)}, {1, 0});
    bool rejected = false;
    try {
        tracker->update(frame, {person(101)}, {2, 111.111});
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    check(rejected, "wrong ReID batch length silently accepted");
    auto retry = tracker->update(frame, {person(101)}, {2, 111.111});
    check(find(retry, *first.at(0).track_id).status == "tracking", "invalid feature did not fall back to active IoU");
}

void tentative_confirmation_requires_compatible_appearance() {
    auto tracker = tracker_with({{axis(0)}, {axis(1)}, {axis(1)}});
    tracker->update(frame, {}, {1, 0});
    check(tracker->update(frame, {person(100)}, {2, 111.111}).empty(), "later birth is tentative");
    check(tracker->update(frame, {person(100)}, {3, 222.222}).empty(),
          "orthogonal high detection inherited the tentative ID through IoU");
    const auto replacement = tracker->update(frame, {person(100)}, {4, 333.333});
    check(replacement.size() == 1 && replacement[0].track_id == 2,
          "two consistent high observations confirm a new ID");
}

void ambiguous_tentative_candidates_do_not_confirm_or_spawn() {
    auto tracker = tracker_with({{axis(0)}, {axis(0), axis(0)}, {axis(1)}, {axis(1)}});
    tracker->update(frame, {}, {1, 0});
    tracker->update(frame, {person(100)}, {2, 111.111});
    check(tracker->update(frame, {person(90), person(110)}, {3, 222.222}).empty(),
          "tied appearance candidates forced tentative confirmation");
    check(tracker->update(frame, {person(300)}, {4, 333.333}).empty(), "fresh detection waits for confirmation");
    const auto replacement = tracker->update(frame, {person(300)}, {5, 444.444});
    check(replacement.size() == 1 && replacement[0].track_id == 2,
          "ambiguous detections consumed IDs through duplicate tentative births");
}

void confident_appearance_match_precedes_missing_feature_fallback() {
    auto tracker = tracker_with({{axis(0), std::nullopt}, {std::nullopt, axis(0)}});
    const auto first = tracker->update(frame, {person(100), person(120)}, {1, 0});
    const auto second = tracker->update(frame, {person(100, .81f), person(120, .91f)}, {2, 111.111});
    const auto& known = find(second, *first.at(0).track_id);
    const auto& unknown = find(second, *first.at(1).track_id);
    check(known.detection_confidence && std::abs(*known.detection_confidence - .91) < 1e-6 &&
          unknown.detection_confidence && std::abs(*unknown.detection_confidence - .81) < 1e-6,
          "missing-feature fallback displaced the confident appearance match");
}

void preserve_overlapping_ids(const std::optional<Embedding>& neighbor_feature, float neighbor_x,
                              const char* loss_message) {
    auto tracker = tracker_with({{axis(0), neighbor_feature}, {axis(0)}, {axis(0), neighbor_feature}});
    const auto first = tracker->update(frame, {person(100), person(neighbor_x)}, {1, 0});
    const auto observed_id = *first.at(0).track_id;
    const auto lost_id = *first.at(1).track_id;
    const auto second = tracker->update(frame, {person(100)}, {2, 111.111});
    check(second.size() == 2 && find(second, observed_id).status == "tracking" &&
          find(second, lost_id).status == "lost", loss_message);
    const auto third = tracker->update(frame, {person(100), person(neighbor_x)}, {3, 222.222});
    check(third.size() == 2 && find(third, observed_id).status == "tracking" &&
          find(third, lost_id).status == "tracking", "lost identity could not reactivate after overlap");
}

void overlapping_observed_and_lost_ids_are_preserved() {
    auto similar = axis(0, .8f);
    similar[1] = .6f;
    preserve_overlapping_ids(similar, 104, "overlap deduplication erased a distinct lost identity");
    preserve_overlapping_ids(std::nullopt, 102, "overlap deduplication erased a confirmed ID with missing appearance");
}
}

int main() {
    try {
        appearance_keeps_ids_when_iou_prefers_swaps();
        missing_feature_keeps_detection_index();
        low_confidence_cannot_poison_appearance();
        ambiguous_appearance_does_not_match_or_create_duplicates();
        invalid_embedding_uses_iou_and_bad_result_size_is_rejected();
        tentative_confirmation_requires_compatible_appearance();
        ambiguous_tentative_candidates_do_not_confirm_or_spawn();
        confident_appearance_match_precedes_missing_feature_fallback();
        overlapping_observed_and_lost_ids_are_preserved();
        std::cout << "reid association: 9 scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
