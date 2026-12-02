#include "rv_perception/config.h"
#include <iostream>
#include <stdexcept>
static void check(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char** argv){try{
    if(argc!=2)throw std::runtime_error("test requires project root");
    auto c=rvp::load_config(std::string(argv[1])+"/configs/rv1106.json");
    check(c.width==576 && c.height==324 && c.tracker_backend=="none","camera and disabled LightFC config");
    check(c.detector_model.find("configs/../models/detector/")!=std::string::npos,"model path relative to config file");
    bool failed=false;c.tracker_backend="unknown";
    try{rvp::validate_config(c);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"unknown tracker is an error");
    c.tracker_backend="none";c.width=575;failed=false;
    try{rvp::validate_config(c);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"NV12 camera width must be even");
    c.width=576;c.confidence=2;failed=false;
    try{rvp::validate_config(c);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"confidence bounds");
    c.confidence=.1f;c.tracker_backend="bytetrack";
    rvp::validate_config(c); // A real CPU tracker must be selectable without an RKNN tracker model.
    c.confidence=.5f;failed=false;
    try{rvp::validate_config(c);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"tracking cannot discard detections needed for low-score association");
    auto reid=rvp::load_config(std::string(argv[1])+"/configs/rv1106_bytetrack_reid.json");
    check(reid.tracker_backend=="bytetrack_reid" && !reid.reid_model.empty(),"ReID backend and model must load");
    check(reid.bytetrack.lost_timeout_ms==1500 && reid.bytetrack.nominal_fps==reid.fps_limit,
          "tracker timing uses capture-time settings");
    reid.reid_model.clear();failed=false;
    try{rvp::validate_config(reid);}catch(const std::invalid_argument&){failed=true;}
    check(failed,"ReID backend requires a real model path");
    auto bounded=rvp::load_config(std::string(argv[1])+"/configs/rv1106_bytetrack.json");
    bounded.fps_limit=50;bounded.bytetrack.nominal_fps=50;bounded.bytetrack.lost_timeout_ms=5120;
    rvp::validate_config(bounded);
    failed=false;
    try{rvp::load_config(std::string(argv[1])+"/tests/fixtures/excessive_prediction_config.json");}
    catch(const std::invalid_argument&){failed=true;}
    check(failed,"JSON timeout and FPS must not allow unbounded Kalman prediction work");
    std::cout<<"config: 12 checks passed\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
