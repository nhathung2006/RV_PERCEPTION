#pragma once

#include "perception.h"
#include "reid.h"

namespace rvp {
struct ByteTrackConfig {
    float low_threshold = .1f;
    float high_threshold = .5f;
    float new_track_threshold = .6f;
    float match_cost_limit = .8f;
    float second_match_cost_limit = .5f;
    float unconfirmed_match_cost_limit = .7f;
    // The timeout may span at most 256 frames at the configured nominal FPS.
    double lost_timeout_ms = 1500;
    int nominal_fps = 9;
    float reid_weight = .3f;
    float min_cosine = .6f;
    float cosine_margin = .05f;
    float ema_alpha = .9f;
};

void validate_bytetrack_config(const ByteTrackConfig&);
std::unique_ptr<ITracker> make_bytetrack_tracker(const ByteTrackConfig& config = {},
                                                std::unique_ptr<IReId> reid = {});
}
