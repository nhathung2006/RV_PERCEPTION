#include "rv_perception/tracker.h"
#include "rv_perception/output.h"
#include "rv_perception/geometry.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using Json=nlohmann::json;
class RecordedDetector final:public rvp::IDetector {
public:
    std::vector<rvp::Box> boxes;
    std::vector<rvp::Box> detect(const rvp::FrameView&)override{return boxes;}
};
class RecordedReId final:public rvp::IReId {
public:
    std::vector<std::optional<rvp::Embedding>> features;
    std::vector<std::optional<rvp::Embedding>> extract(const rvp::FrameView&,
                                                      const std::vector<rvp::Box>& boxes)override{
        if(boxes.size()!=features.size())throw std::runtime_error("recorded high-score features do not match detections");
        return features;
    }
};
int main(int argc,char** argv){try{
    if(argc<2 || argc>3 || (argc==3 && std::string(argv[2])!="--reid"))
        throw std::invalid_argument("usage: tracker_replay detections.jsonl [--reid] (recorded features only, no RKNN inference)");
    const bool use_reid=argc==3;
    std::ifstream file(argv[1]);if(!file)throw std::runtime_error("cannot read tracking replay file");
    auto detector=std::make_unique<RecordedDetector>();auto* recorded=detector.get();
    auto reid=std::make_unique<RecordedReId>();auto* features=reid.get();
    rvp::ByteTrackConfig config;
    auto tracker=rvp::make_bytetrack_tracker(config,use_reid?std::move(reid):nullptr);
    rvp::Perception perception(std::move(detector),std::move(tracker),"recorded-tracking");
    std::string line;
    while(std::getline(file,line)){
        if(line.empty())continue;
        const auto input=Json::parse(line);
        const int width=input.at("image_width").get<int>(),height=input.at("image_height").get<int>();
        if(width<=0 || height<=0 || width>4096 || height>4096)throw std::invalid_argument("invalid replay image dimensions");
        recorded->boxes.clear();if(use_reid)features->features.clear();
        for(const auto& detection:input.at("detections")){
            const auto& xyxy=detection.at("bbox_xyxy");
            if(!xyxy.is_array() || xyxy.size()!=4)throw std::invalid_argument("recorded bbox needs four coordinates");
            rvp::Box box{xyxy[0].get<float>(),xyxy[1].get<float>(),xyxy[2].get<float>(),xyxy[3].get<float>(),
                         detection.at("confidence").get<float>()};
            if(!std::isfinite(box.confidence) || box.confidence<0 || box.confidence>1)
                throw std::invalid_argument("invalid recorded confidence");
            auto clipped=rvp::clip_box(box,width,height);if(!clipped)continue;
            recorded->boxes.push_back(*clipped);
            if(use_reid && box.confidence>=config.high_threshold){
                std::optional<rvp::Embedding> feature;
                if(detection.contains("embedding") && !detection.at("embedding").is_null()){
                    const auto values=detection.at("embedding").get<std::vector<float>>();
                    if(values.size()!=512)throw std::invalid_argument("recorded OSNet feature needs 512 values");
                    rvp::Embedding value{};std::copy(values.begin(),values.end(),value.begin());feature=value;
                }
                features->features.push_back(feature);
            }
        }
        // Buffer satisfies FrameView; all appearance evidence comes from recorded
        // embeddings. This app never runs OSNet on the blank frame.
        std::vector<std::uint8_t> unused(std::size_t(width)*height*3);
        rvp::FrameView frame{unused.data(),unused.size(),width,height,width*3,rvp::PixelFormat::RGB888};
        auto result=perception.process(frame,input.at("frame_id").get<std::uint64_t>(),
                                       input.at("capture_monotonic_ms").get<double>());
        result.mode="replay";
        for(auto& object:result.objects)object.source=use_reid?"recorded_bytetrack_reid":"recorded_bytetrack";
        std::cout<<rvp::to_json_line(result);
    }
    if(!file.eof())throw std::runtime_error("tracking replay read error");
}catch(const std::exception& error){std::cerr<<"tracker_replay: "<<error.what()<<'\n';return 1;}}
