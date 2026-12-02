#include "rv_perception/person_crop.h"
#include "rv_perception/perception.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(){try{
    // Catches RGB/BGR swaps, wrong source stride and accidental letterboxing.
    std::vector<std::uint8_t> storage(3*8,233);
    for(int y=0;y<3;++y)for(int x=0;x<2;++x){storage[y*8+x*3]=10;storage[y*8+x*3+1]=70;storage[y*8+x*3+2]=190;}
    rvp::FrameView frame{storage.data(),storage.size(),2,3,8,rvp::PixelFormat::RGB888};
    auto rgb=rvp::prepare_reid_rgb(frame);
    check(rgb.size()==18,"RGB conversion must remove row padding");
    rvp::FrameView packed{rgb.data(),rgb.size(),2,3,6,rvp::PixelFormat::RGB888};
    rvp::ReidConfig config;config.min_crop_width=1;config.min_crop_height=1;
    auto crop=rvp::make_osnet_crop(packed,{0,0,2,3,.9f},config);
    check(crop && crop->size()==128*256*3,"OSNet crop must be 128x256 RGB");
    for(std::size_t i=0;i<crop->size();i+=3)check((*crop)[i]==10 && (*crop)[i+1]==70 && (*crop)[i+2]==190,"RGB crop must preserve channel values");
    auto clipped=rvp::make_osnet_crop(packed,{-20,-10,2,3,.9f},config);
    check(clipped && *clipped==*crop,"crop must clip to original image edges");
    check(!rvp::make_osnet_crop(packed,{1,1,1,2,.9f},config),"degenerate ROI must have no embedding");
    check(!rvp::make_osnet_crop(packed,{0,0,2,3,.9f},{}),"tiny person must skip ReID");
    // Catches nearest-neighbor resize accidentally substituted for bilinear.
    std::vector<std::uint8_t> gradient={0,0,0,200,200,200,0,0,0,200,200,200};
    rvp::FrameView ramp{gradient.data(),gradient.size(),2,2,6,rvp::PixelFormat::RGB888};
    auto interpolated=rvp::make_osnet_crop(ramp,{0,0,2,2,.9f},config);
    check((*interpolated)[64*3]>=100 && (*interpolated)[64*3]<=103,"bilinear center sample must interpolate input columns");
    // NV12 range and chroma: neutral black/white and a saturated red BT.601 pixel.
    std::vector<std::uint8_t> nv={16,235,16,235,128,128};
    rvp::FrameView limited{nv.data(),nv.size(),2,2,2,rvp::PixelFormat::NV12,false,false};
    auto colors=rvp::prepare_reid_rgb(limited);
    check(colors[0]==0 && colors[1]==0 && colors[2]==0 && colors[3]==255 && colors[4]==255 && colors[5]==255,"limited-range black/white conversion");
    limited.full_range=true;colors=rvp::prepare_reid_rgb(limited);
    check(colors[0]==16 && colors[3]==235,"full-range pixels must not get limited-range scaling");
    nv={76,76,76,76,85,255};limited.data=nv.data();colors=rvp::prepare_reid_rgb(limited);
    check(colors[0]>=253 && colors[1]<=2 && colors[2]<=2,"NV12 must convert chroma to RGB, not BGR");
    bool rejected=false;auto truncated=limited;truncated.bytes=1;
    try{rvp::prepare_reid_rgb(truncated);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"truncated NV12 must be rejected before reading");
    auto features=rvp::decode_osnet_feature(std::vector<float>(512,2));
    double norm=0;for(float x:features)norm+=x*x;
    check(std::abs(norm-1)<1e-5,"OSNet output must be L2 normalized");
    rejected=false;try{rvp::decode_osnet_feature(std::vector<float>(512,0));}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"zero embedding must not become a fake identity feature");
    rejected=false;try{rvp::decode_osnet_feature(std::vector<float>(511,1));}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"truncated feature vector must be rejected");
    rejected=false;auto invalid=std::vector<float>(512,1);invalid[73]=std::numeric_limits<float>::quiet_NaN();
    try{rvp::decode_osnet_feature(invalid);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"NaN embedding must not enter association");
    rejected=false;try{rvp::make_osnet_reid("missing.rknn");}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"host must reject real RKNN request without a backend");
    std::cout<<"reid: 16 behavior groups passed\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
