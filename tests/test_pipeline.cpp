#include "rv_perception/perception.h"
#include "rv_perception/output.h"
#include <nlohmann/json.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
using Json=nlohmann::json;
static void check(bool b,const char* m){if(!b)throw std::runtime_error(m);}
class RecordedDetector:public rvp::IDetector {
public:std::vector<rvp::Box> result;
    std::vector<rvp::Box> detect(const rvp::FrameView&)override{return result;}
};
class TimestampTracker:public rvp::ITracker {
public:
    bool ready()const noexcept override{return true;}
    const char* unavailable_reason()const noexcept override{return "";}
    void reset()override{}
    std::vector<rvp::Observation> update(const rvp::FrameView&,const std::vector<rvp::Box>& boxes,
                                       const rvp::TrackerFrameInfo& info)override{
        if(info.frame_id!=91 || info.capture_monotonic_ms!=3123.5)
            throw std::runtime_error("capture metadata must reach tracker without replacement");
        rvp::Observation o;o.box=boxes.at(0);o.track_id=42;o.detection_confidence=o.box.confidence;
        o.status="tracking";o.source="bytetrack";return {o};
    }
};
int main(){try{
    auto detector=std::make_unique<RecordedDetector>();auto* data=detector.get();
    rvp::Perception pipeline(std::move(detector),{},"test-session");
    std::vector<std::uint8_t> pixels(640*480*3);
    rvp::FrameView frame{pixels.data(),pixels.size(),640,480,640*3,rvp::PixelFormat::RGB888};
    data->result={{160,120,240,280,.9f}};
    auto r=pipeline.process(frame,7,1200.5);auto j=Json::parse(rvp::to_json_line(r));
    check(j["objects"].size()==1,"pipeline must return a detection");
    auto o=j["objects"][0];
    check(o["center"][0]==.3125,"normalized center in public output");
    check(o["track_id"].is_null() && o["tracking_score"].is_null() && o["status"]=="detected","no fabricated tracking");
    check(!o.contains("bbox") && !o.contains("bbox_xyxy") && !o.contains("width"),"public output exposes center only");
    check(j["frame_id"]==7 && j["capture_monotonic_ms"]==1200.5 && j["session_id"]=="test-session","frame identity and age preserved");
    data->result.clear();j=Json::parse(rvp::to_json_line(pipeline.process(frame,8,1300)));
    check(j["objects"].empty(),"no target means empty array");
    data->result={{1,1,1,10,.9f},{1,1,10,10,std::numeric_limits<float>::quiet_NaN()}};
    check(pipeline.process(frame,9,1400).objects.empty(),"invalid boxes/confidence excluded");
    auto placeholder=rvp::make_lightfc_tracker("arbitrary.rknn");
    check(!placeholder->ready(),"a file path cannot turn a placeholder into tracking");
    bool failed=false;try{placeholder->update(frame,{});}catch(const std::runtime_error&){failed=true;}
    check(failed,"unimplemented tracking must fail explicitly");
    failed=false;try{rvp::Perception p(std::make_unique<RecordedDetector>(),std::move(placeholder));}catch(const std::runtime_error&){failed=true;}
    check(failed,"reject unavailable tracker before image inference");
    failed=false;try{pipeline.process(frame,10,-1);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"reject invalid capture timestamp");
    auto truncated=frame;truncated.bytes=0;failed=false;
    try{pipeline.process(truncated,11,1500);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"reject truncated frame even with a custom detector");
    r.objects[0].tracking_score=std::numeric_limits<double>::quiet_NaN();failed=false;
    try{rvp::to_json_line(r);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"serializer rejects NaN score instead of silently converting it to null");
    auto tracked_detector=std::make_unique<RecordedDetector>();
    tracked_detector->result={{160,120,240,280,.9f}};
    rvp::Perception tracked(std::move(tracked_detector),std::make_unique<TimestampTracker>(),"tracking-test");
    auto tracked_json=Json::parse(rvp::to_json_line(tracked.process(frame,91,3123.5)));
    check(tracked_json["mode"]=="tracking" && tracked_json["objects"][0]["track_id"]==42,
          "pipeline must expose the real track ID and mode");
    check(tracked_json["objects"][0]["center"][0]==.3125 && tracked_json["objects"][0]["tracking_score"].is_null(),
          "tracking must preserve original-image center and unknown tracking confidence");
    std::cout<<"pipeline: 15 checks passed\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
