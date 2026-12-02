#include "rv_perception/output.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <stdexcept>
namespace rvp {
std::string to_json_line(const FrameResult& r){
    using Json=nlohmann::json;
    if(r.image_width<=0 || r.image_height<=0 || !std::isfinite(r.capture_monotonic_ms) || r.capture_monotonic_ms<0)
        throw std::invalid_argument("cannot serialize invalid frame metadata");
    Json objects=Json::array();
    for(const auto& o:r.objects){
        auto valid_score=[](const std::optional<double>& score){return !score || (std::isfinite(*score) && *score>=0 && *score<=1);};
        if(!valid_score(o.detection_confidence) || !valid_score(o.tracking_score) || (o.track_id && *o.track_id<0))
            throw std::invalid_argument("cannot serialize invalid score or track ID");
        Json center=nullptr;
        if(o.center){
            if(!std::isfinite(o.center->x) || !std::isfinite(o.center->y) || o.center->x<0 || o.center->x>1 || o.center->y<0 || o.center->y>1)
                throw std::invalid_argument("center must be in [0,1]");
            center=Json::array({o.center->x,o.center->y});
        }
        if(o.status=="lost" && o.center)throw std::invalid_argument("lost track cannot expose a usable center");
        objects.push_back({{"track_id",o.track_id?Json(*o.track_id):Json(nullptr)},
                           {"class_name","person"},{"center",center},
                           {"detection_confidence",o.detection_confidence?Json(*o.detection_confidence):Json(nullptr)},
                           {"tracking_score",o.tracking_score?Json(*o.tracking_score):Json(nullptr)},
                           {"status",o.status},{"source",o.source}});
    }
    return Json({{"schema_version",1},{"session_id",r.session_id},{"frame_id",r.frame_id},
                 {"capture_monotonic_ms",r.capture_monotonic_ms},{"image_width",r.image_width},
                 {"image_height",r.image_height},{"coordinate_space","image_normalized"},
                 {"coordinate_format","center_xy"},{"mode",r.mode},
                 {"tracker_status",r.tracker_status},{"objects",objects}}).dump()+"\n";
}
}
