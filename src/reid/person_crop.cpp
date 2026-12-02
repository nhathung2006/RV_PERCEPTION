#include "rv_perception/person_crop.h"
#include "rv_perception/geometry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace rvp {
std::vector<std::uint8_t> prepare_reid_rgb(const FrameView& f){
    // Reuse the detector's tested range/matrix/stride-aware color conversion
    // with an identity transform (no detector resize or letterbox).
    auto transform=make_letterbox(f.width,f.height,f.width,f.height);
    const bool nv12=f.format==PixelFormat::NV12;
    const auto required=std::uint64_t(f.stride>0?f.stride:0)*f.height*(nv12?3:2)/2;
    if(!f.data || f.stride<=0 ||
       (!nv12 && (f.format!=PixelFormat::RGB888 || std::size_t(f.stride)<std::size_t(f.width)*3)) ||
       (nv12 && (f.width%2 || f.height%2 || f.stride%2 || f.stride<f.width)) ||
       required>std::numeric_limits<std::size_t>::max() || f.bytes<required)
        throw std::invalid_argument("invalid ReID source frame storage");
    std::vector<std::uint8_t> rgb(std::size_t(f.width)*f.height*3);
    preprocess_rgb(f,rgb.data(),rgb.size(),f.width,transform,0);
    return rgb;
}

std::optional<std::vector<std::uint8_t>> make_osnet_crop(
    const FrameView& f,const Box& box,const ReidConfig& config){
    if(config.min_crop_width<1 || config.min_crop_height<1)
        throw std::invalid_argument("ReID minimum ROI dimensions must be positive");
    if(f.format!=PixelFormat::RGB888 || !f.data || f.width<=0 || f.height<=0 ||
       f.width>16384 || f.height>16384 || f.stride<=0 ||
       std::size_t(f.stride)<std::size_t(f.width)*3 ||
       std::uint64_t(f.stride)*f.height>std::numeric_limits<std::size_t>::max() ||
       f.bytes<std::uint64_t(f.stride)*f.height)
        throw std::invalid_argument("invalid packed RGB frame for OSNet crop");
    auto valid=clip_box(box,f.width,f.height);if(!valid)return std::nullopt;
    const int left=int(std::floor(valid->x1)),top=int(std::floor(valid->y1));
    const int right=int(std::ceil(valid->x2)),bottom=int(std::ceil(valid->y2));
    const int width=right-left,height=bottom-top;
    if(width<config.min_crop_width || height<config.min_crop_height)return std::nullopt;
    struct Sample {int a,b;float weight;};
    std::array<Sample,128> xs{};std::array<Sample,256> ys{};
    auto sample=[](int index,int source,int target){
        float position=std::clamp((float(index)+.5f)*source/target-.5f,0.f,float(source-1));
        const int first=int(std::floor(position));
        return Sample{first,std::min(first+1,source-1),position-first};
    };
    for(int x=0;x<128;++x)xs[x]=sample(x,width,128);
    for(int y=0;y<256;++y)ys[y]=sample(y,height,256);
    std::vector<std::uint8_t> output(128*256*3);
    for(int y=0;y<256;++y){
        const auto& sy=ys[y];
        const auto* row_a=f.data+std::size_t(top+sy.a)*f.stride+left*3;
        const auto* row_b=f.data+std::size_t(top+sy.b)*f.stride+left*3;
        for(int x=0;x<128;++x){const auto& sx=xs[x];
            for(int c=0;c<3;++c){
                float a=row_a[sx.a*3+c]+sx.weight*(float(row_a[sx.b*3+c])-row_a[sx.a*3+c]);
                float b=row_b[sx.a*3+c]+sx.weight*(float(row_b[sx.b*3+c])-row_b[sx.a*3+c]);
                output[(y*128+x)*3+c]=std::uint8_t(std::clamp(int(std::lround(a+sy.weight*(b-a))),0,255));
            }
        }
    }
    return output;
}

Embedding decode_osnet_feature(const std::vector<float>& values){
    if(values.size()!=512)throw std::runtime_error("OSNet requires exactly 512 output features");
    double square=0;for(float value:values){
        if(!std::isfinite(value))throw std::runtime_error("nonfinite OSNet embedding");
        square+=double(value)*value;
    }
    if(!std::isfinite(square) || square<1e-18)throw std::runtime_error("empty OSNet embedding");
    const double inverse=1/std::sqrt(square);Embedding result{};
    for(std::size_t i=0;i<result.size();++i)result[i]=float(values[i]*inverse);
    return result;
}
}
