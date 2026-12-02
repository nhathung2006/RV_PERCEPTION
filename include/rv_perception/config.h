#pragma once
#include <string>
#include "tracker.h"
namespace rvp {
struct Config {
    std::string camera_device="/dev/video14",detector_model,tracker_backend="none",tracker_model;
    int width=576,height=324,fps_limit=9,camera_timeout_ms=5000,padding=127;
    float confidence=.5f,nms=.45f;
    ByteTrackConfig bytetrack;
    ReidConfig reid;
    std::string reid_model;
};
Config load_config(const std::string& path);
void validate_config(const Config&);
}
