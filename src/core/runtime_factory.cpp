#include "rv_perception/runtime_factory.h"

#include <stdexcept>

namespace rvp {
Perception make_perception(const Config& config) {
    std::unique_ptr<ITracker> tracker;
    if (config.tracker_backend == "lightfc") {
        tracker = make_lightfc_tracker(config.tracker_model);
        if (!tracker->ready()) throw std::runtime_error(tracker->unavailable_reason());
    } else if (config.tracker_backend == "bytetrack") {
        tracker = make_bytetrack_tracker(config.bytetrack);
    } else if (config.tracker_backend == "bytetrack_reid") {
        tracker = make_bytetrack_tracker(config.bytetrack, make_osnet_reid(config.reid_model, config.reid));
    }
    return Perception(make_rknn_detector(config.detector_model, config.confidence, config.nms, config.padding),
                      std::move(tracker));
}
}
