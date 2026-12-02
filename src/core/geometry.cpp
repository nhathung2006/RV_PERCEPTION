#include "rv_perception/geometry.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace rvp {
std::optional<Box> clip_box(const Box& b,int w,int h) {
    if(w<=0 || h<=0 || !std::isfinite(b.x1) || !std::isfinite(b.y1) ||
       !std::isfinite(b.x2) || !std::isfinite(b.y2)) return std::nullopt;
    Box c{std::clamp(b.x1,0.f,float(w)),std::clamp(b.y1,0.f,float(h)),
          std::clamp(b.x2,0.f,float(w)),std::clamp(b.y2,0.f,float(h)),b.confidence};
    if(c.x2<=c.x1 || c.y2<=c.y1) return std::nullopt;
    return c;
}
std::optional<Center> normalized_center(const Box& b,int w,int h) {
    auto c=clip_box(b,w,h);
    if(!c) return std::nullopt;
    return Center{(double(c->x1)+c->x2)/(2.*w),(double(c->y1)+c->y2)/(2.*h)};
}
Letterbox make_letterbox(int w,int h,int tw,int th) {
    if(w<=0 || h<=0 || tw<=0 || th<=0 || w>16384 || h>16384 || tw>16384 || th>16384)
        throw std::invalid_argument("invalid letterbox dimensions");
    double scale=std::min(double(tw)/w,double(th)/h);
    int rw=std::clamp(int(std::lround(w*scale)),1,tw);
    int rh=std::clamp(int(std::lround(h*scale)),1,th);
    return {w,h,tw,th,rw,rh,(tw-rw)/2,(th-rh)/2};
}
Box restore_box(const Box& b,const Letterbox& lb) {
    if(lb.resized_width<=0 || lb.resized_height<=0 || lb.source_width<=0 || lb.source_height<=0)
        throw std::invalid_argument("invalid letterbox transform");
    const double sx=double(lb.source_width)/lb.resized_width,sy=double(lb.source_height)/lb.resized_height;
    return {float((b.x1-lb.pad_left)*sx),float((b.y1-lb.pad_top)*sy),
            float((b.x2-lb.pad_left)*sx),float((b.y2-lb.pad_top)*sy),b.confidence};
}
static std::uint8_t channel(int v) { return std::uint8_t(std::clamp(v,0,255)); }
void preprocess_rgb(const FrameView& f,std::uint8_t* out,std::size_t bytes,int stride,
                    const Letterbox& lb,std::uint8_t padding) {
    if(lb.target_width<=0 || lb.target_height<=0 || lb.target_width>16384 || lb.target_height>16384 ||
       lb.source_width<=0 || lb.source_height<=0 || lb.source_width>16384 || lb.source_height>16384 ||
       lb.resized_width<=0 || lb.resized_height<=0 || lb.resized_width>lb.target_width || lb.resized_height>lb.target_height ||
       lb.pad_left<0 || lb.pad_top<0 || lb.pad_left>lb.target_width-lb.resized_width || lb.pad_top>lb.target_height-lb.resized_height)
        throw std::invalid_argument("invalid letterbox output bounds");
    if(!f.data || !out || f.width!=lb.source_width || f.height!=lb.source_height ||
       f.width<=0 || f.height<=0 || f.stride<=0 || stride<lb.target_width ||
       bytes<std::size_t(stride)*lb.target_height*3)
        throw std::invalid_argument("invalid preprocess buffer or dimensions");
    const bool nv12=f.format==PixelFormat::NV12;
    if(nv12 && (f.width%2 || f.height%2 || f.stride%2 || f.stride<f.width))
        throw std::invalid_argument("NV12 requires even dimensions/stride");
    if(!nv12 && (f.format!=PixelFormat::RGB888 || std::size_t(f.stride)<std::size_t(f.width)*3))
        throw std::invalid_argument("RGB888 stride too small or unsupported format");
    const std::size_t required=std::size_t(f.stride)*f.height*(nv12?3:2)/2;
    if(f.bytes<required) throw std::invalid_argument("input frame is truncated");
    std::fill(out,out+bytes,padding);
    const auto* uv=f.data+std::size_t(f.stride)*f.height;
    for(int y=0;y<lb.resized_height;++y) {
        const int sy=int(std::int64_t(y)*f.height/lb.resized_height);
        auto* row=out+(std::size_t(y+lb.pad_top)*stride+lb.pad_left)*3;
        for(int x=0;x<lb.resized_width;++x) {
            const int sx=int(std::int64_t(x)*f.width/lb.resized_width);
            if(!nv12) {
                const auto* p=f.data+std::size_t(sy)*f.stride+sx*3;
                std::copy(p,p+3,row+x*3);
            } else {
                // Same BT.601/709 and range-aware coefficients as the legacy CPU path.
                int k=(sy/2)*f.stride+(sx&~1),u=int(uv[k])-128,v=int(uv[k+1])-128;
                int yy=f.data[std::size_t(sy)*f.stride+sx];
                int c=f.full_range?256*yy:298*(yy-16);
                int rv=f.full_range?(f.bt709?403:359):(f.bt709?459:409);
                int gu=f.full_range?(f.bt709?48:88):(f.bt709?55:100);
                int gv=f.full_range?(f.bt709?120:183):(f.bt709?136:208);
                int bu=f.full_range?(f.bt709?475:454):(f.bt709?541:516);
                row[x*3]=channel((c+rv*v+128)>>8);
                row[x*3+1]=channel((c-gu*u-gv*v+128)>>8);
                row[x*3+2]=channel((c+bu*u+128)>>8);
            }
        }
    }
}
}
