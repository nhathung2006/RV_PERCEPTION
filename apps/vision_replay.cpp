#include "rv_perception/perception.h"
#include "rv_perception/output.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
// This utility replays recorded pixel detections. It never runs a neural network.
class RecordedDetector final:public rvp::IDetector {
public:
    std::vector<rvp::Box> boxes;
    std::vector<rvp::Box> detect(const rvp::FrameView&)override{return boxes;}
};
int main(int argc,char** argv){try{
    if(argc!=2)throw std::invalid_argument("usage: vision_replay recorded_detections.jsonl (no inference)");
    std::ifstream input(argv[1]);if(!input)throw std::runtime_error("cannot read detections file");
    auto detector=std::make_unique<RecordedDetector>();auto* recorded=detector.get();
    rvp::Perception pipeline(std::move(detector),{},"replay-only");
    std::string line;
    while(std::getline(input,line)){
        if(line.empty())continue;
        auto j=nlohmann::json::parse(line);
        int w=j.at("image_width").get<int>(),h=j.at("image_height").get<int>();
        if(w<=0 || h<=0 || w>4096 || h>4096)throw std::invalid_argument("invalid recorded image dimensions");
        recorded->boxes.clear();
        for(const auto& item:j.at("detections")){
            const auto& b=item.at("bbox_xyxy");if(!b.is_array() || b.size()!=4)throw std::invalid_argument("bbox requires four pixel edges");
            recorded->boxes.push_back({b[0].get<float>(),b[1].get<float>(),b[2].get<float>(),b[3].get<float>(),item.at("confidence").get<float>()});
        }
        std::vector<std::uint8_t> unused(std::size_t(w)*h*3);
        rvp::FrameView frame{unused.data(),unused.size(),w,h,w*3,rvp::PixelFormat::RGB888};
        auto result=pipeline.process(frame,j.at("frame_id").get<std::uint64_t>(),j.at("capture_monotonic_ms").get<double>());
        result.mode="replay";for(auto& object:result.objects)object.source="recorded_detections";
        std::cout<<rvp::to_json_line(result);
    }
    if(!input.eof())throw std::runtime_error("error reading replay input");
}catch(const std::exception& e){std::cerr<<"vision_replay: "<<e.what()<<'\n';return 1;}}
