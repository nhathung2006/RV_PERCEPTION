#include "rv_perception/geometry.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

static void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
static bool near(double a, double b) { return std::abs(a-b) < 1e-6; }
int main() {
    try {
        auto c = rvp::normalized_center({160,120,240,280,.9f},640,480);
        check(c.has_value(), "missing normalized center");
        check(near(c->x,.3125) && near(c->y,5./12), "center must use original image dimensions");
        c = rvp::normalized_center({-100,-100,900,900,.9f},640,480);
        check(c && near(c->x,.5) && near(c->y,.5), "clip box before calculating center");
        check(!rvp::normalized_center({1,1,1,2,.9f},640,480), "zero-area box must be rejected");
        check(!rvp::normalized_center({2,1,1,2,.9f},640,480), "reversed box must be rejected");
        check(!rvp::normalized_center({0,0,1,1,.9f},0,480), "invalid image size must be rejected");
        check(!rvp::normalized_center({0,0,std::numeric_limits<float>::infinity(),1,.9f},640,480), "non-finite box must be rejected");
        const auto lb=rvp::make_letterbox(576,324,320,320);
        check(lb.resized_width==320 && lb.resized_height==180 && lb.pad_top==70, "letterbox geometry");
        auto b=rvp::restore_box({0,70,320,250,.9f},lb);
        check(near(b.x1,0) && near(b.y1,0) && near(b.x2,576) && near(b.y2,324), "remove letterbox before normalization");
        const auto odd=rvp::make_letterbox(642,358,320,320);
        b=rvp::restore_box({float(odd.pad_left),float(odd.pad_top),float(odd.pad_left+odd.resized_width),float(odd.pad_top+odd.resized_height),1},odd);
        check(near(b.x2,642) && near(b.y2,358), "use actual rounded resize ratios");
        const auto webcam=rvp::make_letterbox(640,480,320,320);
        check(webcam.resized_width==320 && webcam.resized_height==240 && webcam.pad_left==0 && webcam.pad_top==40,
              "640x480 camera must letterbox to 320x240 with forty rows above and below");
        b=rvp::restore_box({80,100,120,180,.9f},webcam);
        check(near(b.x1,160) && near(b.y1,120) && near(b.x2,240) && near(b.y2,280),
              "640x480 box must remove padding before scaling back");
        auto padding_box=rvp::clip_box(rvp::restore_box({10,0,50,30,.9f},webcam),640,480);
        check(!padding_box,"detection wholly inside letterbox padding must not produce an image box");
        std::uint8_t pixels[]={255,0,0, 0,255,0};
        rvp::FrameView f{pixels,sizeof(pixels),2,1,6,rvp::PixelFormat::RGB888};
        std::uint8_t output[4*4*3]{};
        const auto tiny=rvp::make_letterbox(2,1,4,4);
        rvp::preprocess_rgb(f,output,sizeof(output),4,tiny,127);
        check(output[0]==127 && output[4*3]==255 && output[4*3+1]==0 && output[6*3+1]==255,"padding and RGB nearest resize");
        auto malformed=tiny;malformed.pad_top=4;bool rejected=false;
        std::uint8_t guarded[96]{};
        try{rvp::preprocess_rgb(f,guarded,48,4,malformed,127);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"reject letterbox writing beyond declared output");
        std::uint8_t nv12[]={16,16,16,16,128,128},rgb[12]{};
        rvp::FrameView gray{nv12,sizeof(nv12),2,2,2,rvp::PixelFormat::NV12,false,false};
        rvp::preprocess_rgb(gray,rgb,sizeof(rgb),2,rvp::make_letterbox(2,2,2,2),127);
        check(rgb[0]==0 && rgb[1]==0 && rgb[2]==0,"NV12 limited-range black");
        std::cout << "geometry: 16 checks passed\n";
    } catch(const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
