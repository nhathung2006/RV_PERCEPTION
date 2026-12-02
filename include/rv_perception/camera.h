#pragma once
#include "types.h"
#include <memory>
namespace rvp {
struct CapturedFrame {
    std::vector<std::uint8_t> pixels;
    int width=0,height=0,stride=0;
    bool full_range=false,bt709=false;
    std::uint64_t sequence=0;
    double capture_monotonic_ms=0;
    FrameView view()const{return {pixels.data(),pixels.size(),width,height,stride,PixelFormat::NV12,full_range,bt709};}
};
// A background capture thread retains one replaceable frame, never an image queue.
class LatestCamera {
public:
    LatestCamera(const std::string& device,int width,int height,int timeout_ms);
    ~LatestCamera();
    LatestCamera(const LatestCamera&)=delete;
    LatestCamera& operator=(const LatestCamera&)=delete;
    CapturedFrame next(std::uint64_t after_sequence);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
