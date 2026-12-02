#include "rv_perception/config.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <fstream>
#include <stdexcept>
namespace rvp {
using Json=nlohmann::json;
static std::string relative(const std::string& config,const std::string& value){
    if(value.empty() || value[0]=='/' || value[0]=='\\' || (value.size()>1 && value[1]==':'))return value;
    auto slash=config.find_last_of("/\\");return slash==std::string::npos?value:config.substr(0,slash+1)+value;
}
static int integer(const Json& object,const char* key,int fallback){
    if(!object.contains(key))return fallback;
    if(!object.at(key).is_number_integer())throw std::invalid_argument(std::string(key)+" must be an integer");
    return object.at(key).get<int>();
}
static void keys(const Json& object,std::initializer_list<const char*> allowed){
    if(!object.is_object())throw std::invalid_argument("configuration section must be an object");
    for(auto it=object.begin();it!=object.end();++it){
        bool known=false;for(auto key:allowed)if(it.key()==key)known=true;
        if(!known)throw std::invalid_argument("unknown configuration field: "+it.key());
    }
}
Config load_config(const std::string& path){
    std::ifstream input(path);if(!input)throw std::runtime_error("cannot read config: "+path);
    Json j;input>>j;keys(j,{"camera","detector","tracker","reid"});
    const auto& camera=j.at("camera");const auto& detector=j.at("detector");const auto& tracker=j.at("tracker");
    keys(camera,{"device","width","height","fps_limit","timeout_ms"});
    keys(detector,{"model","confidence_threshold","nms_threshold","padding"});
    keys(tracker,{"backend","model","low_threshold","high_threshold","new_track_threshold",
                  "match_cost_limit","second_match_cost_limit","unconfirmed_match_cost_limit",
                  "lost_timeout_ms","nominal_fps","reid_weight","min_cosine","cosine_margin"});
    Config c;c.camera_device=camera.value("device",c.camera_device);
    c.width=integer(camera,"width",c.width);c.height=integer(camera,"height",c.height);
    c.fps_limit=integer(camera,"fps_limit",c.fps_limit);c.camera_timeout_ms=integer(camera,"timeout_ms",c.camera_timeout_ms);
    c.detector_model=relative(path,detector.at("model").get<std::string>());
    c.confidence=detector.value("confidence_threshold",c.confidence);c.nms=detector.value("nms_threshold",c.nms);
    c.padding=integer(detector,"padding",c.padding);
    c.tracker_backend=tracker.value("backend",c.tracker_backend);
    c.tracker_model=relative(path,tracker.value("model",std::string()));
    auto& b=c.bytetrack;
    b.low_threshold=tracker.value("low_threshold",b.low_threshold);
    b.high_threshold=tracker.value("high_threshold",b.high_threshold);
    b.new_track_threshold=tracker.value("new_track_threshold",b.new_track_threshold);
    b.match_cost_limit=tracker.value("match_cost_limit",b.match_cost_limit);
    b.second_match_cost_limit=tracker.value("second_match_cost_limit",b.second_match_cost_limit);
    b.unconfirmed_match_cost_limit=tracker.value("unconfirmed_match_cost_limit",b.unconfirmed_match_cost_limit);
    b.lost_timeout_ms=tracker.value("lost_timeout_ms",b.lost_timeout_ms);
    b.nominal_fps=integer(tracker,"nominal_fps",c.fps_limit);
    b.reid_weight=tracker.value("reid_weight",b.reid_weight);
    b.min_cosine=tracker.value("min_cosine",b.min_cosine);
    b.cosine_margin=tracker.value("cosine_margin",b.cosine_margin);
    if(j.contains("reid")){
        const auto& reid=j.at("reid");keys(reid,{"model","ema_alpha","min_crop_width","min_crop_height"});
        c.reid_model=relative(path,reid.value("model",std::string()));
        b.ema_alpha=reid.value("ema_alpha",b.ema_alpha);
        c.reid.min_crop_width=integer(reid,"min_crop_width",c.reid.min_crop_width);
        c.reid.min_crop_height=integer(reid,"min_crop_height",c.reid.min_crop_height);
    }
    validate_config(c);return c;
}
void validate_config(const Config& c){
    if(c.camera_device.empty() || c.detector_model.empty() || c.width<2 || c.height<2 ||
       c.width>4096 || c.height>4096 || c.width%2 || c.height%2 || c.fps_limit<1 || c.fps_limit>60 ||
       c.camera_timeout_ms<100 || c.camera_timeout_ms>60000 || c.padding<0 || c.padding>255 ||
       !std::isfinite(c.confidence) || c.confidence<0 || c.confidence>1 || !std::isfinite(c.nms) || c.nms<0 || c.nms>1)
        throw std::invalid_argument("invalid camera/detector configuration");
    if(c.tracker_backend!="none" && c.tracker_backend!="lightfc" &&
       c.tracker_backend!="bytetrack" && c.tracker_backend!="bytetrack_reid")
        throw std::invalid_argument("tracker.backend must be none, lightfc, bytetrack or bytetrack_reid");
    validate_bytetrack_config(c.bytetrack);
    if(c.tracker_backend=="bytetrack" || c.tracker_backend=="bytetrack_reid"){
        if(c.confidence>c.bytetrack.low_threshold)
            throw std::invalid_argument("detector confidence must not discard ByteTrack low-score detections");
        if(c.bytetrack.nominal_fps!=c.fps_limit)
            throw std::invalid_argument("tracker.nominal_fps must match camera.fps_limit");
    }
    if(c.reid.min_crop_width<1 || c.reid.min_crop_width>4096 ||
       c.reid.min_crop_height<1 || c.reid.min_crop_height>4096)
        throw std::invalid_argument("invalid ReID minimum crop dimensions");
    if(c.tracker_backend=="bytetrack_reid" && c.reid_model.empty())
        throw std::invalid_argument("bytetrack_reid requires reid.model");
}
}
