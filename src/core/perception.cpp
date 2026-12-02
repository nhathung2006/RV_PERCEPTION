#include "rv_perception/perception.h"
#include "rv_perception/geometry.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace rvp {
static bool probability(double v){return std::isfinite(v) && v>=0 && v<=1;}
static std::string new_session_id(){
    static std::atomic<unsigned long> sequence{0};
    auto now=std::chrono::steady_clock::now().time_since_epoch().count();
    return std::to_string(now)+"-"+std::to_string(++sequence);
}
Perception::Perception(std::unique_ptr<IDetector> d,std::unique_ptr<ITracker> t,std::string s):detector_(std::move(d)),tracker_(std::move(t)),session_(std::move(s)){
    if(!detector_)throw std::invalid_argument("detector is required");
    if(tracker_ && !tracker_->ready())throw std::runtime_error(tracker_->unavailable_reason());
    if(session_.empty())session_=new_session_id();
}
const std::string& Perception::reset_session(){
    auto next=new_session_id();
    if(tracker_)tracker_->reset();
    session_=std::move(next);
    return session_;
}
FrameResult Perception::process(const FrameView& f,std::uint64_t id,double captured){
    if(f.width<=0 || f.height<=0 || f.width>16384 || f.height>16384 || !f.data ||
       !std::isfinite(captured) || captured<0)throw std::invalid_argument("invalid input frame or capture timestamp");
    const bool rgb=f.format==PixelFormat::RGB888,nv12=f.format==PixelFormat::NV12;
    const auto required=std::uint64_t(f.stride>0?f.stride:0)*f.height*(nv12?3:2)/2;
    if((!rgb && !nv12) || f.stride<=0 || (rgb && std::size_t(f.stride)<std::size_t(f.width)*3) ||
       (nv12 && (f.width%2 || f.height%2 || f.stride%2 || f.stride<f.width)) ||
       required>std::numeric_limits<std::size_t>::max() || f.bytes<required)
        throw std::invalid_argument("invalid or truncated frame storage");
    std::vector<Box> detections;
    for(const auto& b:detector_->detect(f)){
        auto valid=clip_box(b,f.width,f.height);
        if(valid && probability(b.confidence))detections.push_back(*valid);
    }
    std::vector<Observation> observations;
    if(tracker_)observations=tracker_->update(f,detections,TrackerFrameInfo{id,captured});
    else for(const auto& b:detections){Observation o;o.box=b;o.detection_confidence=b.confidence;observations.push_back(o);}
    FrameResult result;result.session_id=session_;result.frame_id=id;result.capture_monotonic_ms=captured;
    result.image_width=f.width;result.image_height=f.height;
    if(tracker_){result.mode="tracking";result.tracker_status="ready";}
    for(const auto& item:observations){
        if(item.detection_confidence && !probability(*item.detection_confidence))throw std::runtime_error("invalid detector confidence from tracker");
        if(item.tracking_score && !probability(*item.tracking_score))throw std::runtime_error("invalid tracking score");
        if(tracker_ && (!item.track_id || *item.track_id<0 || (item.status!="tracking" && item.status!="lost")))
            throw std::runtime_error("tracker must return a valid ID and tracking/lost status");
        Object object;object.track_id=item.track_id;object.tracking_score=item.tracking_score;
        object.detection_confidence=item.detection_confidence;object.status=item.status;object.source=item.source;
        if(item.status!="lost"){
            object.center=normalized_center(item.box,f.width,f.height);
            if(!object.center)continue;
        }
        result.objects.push_back(object);
    }
    return result;
}
}
