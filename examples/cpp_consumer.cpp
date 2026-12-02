#include "rv_perception/perception.h"
#include "rv_perception/output.h"
#include <iostream>
// Integration example: the caller owns its RGB camera frame and monotonic timestamp.
// argc==1 prints usage without opening hardware or loading a model.
int main(int argc,char** argv){
    if(argc!=2){std::cout<<"cpp_consumer PATH_TO_YOLO_RKNN\nReplace the marked camera input with your camera provider.\n";return 0;}
    try{
        rvp::Perception engine(rvp::make_rknn_detector(argv[1],.5f,.45f));
        // Replace this empty frame with actual camera RGB bytes; no synthetic image inference.
        std::cerr<<"Detector initialized. Call engine.process(frame_view, frame_id, capture_monotonic_ms) with your camera frame.\n";
        // auto result=engine.process(frame_view, frame_id, capture_monotonic_ms);
        // for(const auto& object:result.objects) if(object.center) {
        //     double cx=object.center->x, cy=object.center->y;  // both [0,1]
        //     // Pass cx/cy to the consuming project. There is no motion logic here.
        // }
        // std::cout << rvp::to_json_line(result);
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
