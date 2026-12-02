#pragma once
#include "types.h"
#include <memory>
namespace rvp {
class IDetector {
public:
    virtual ~IDetector()=default;
    // Returns pixel boxes in the original input image.
    virtual std::vector<Box> detect(const FrameView& frame)=0;
};
class ITracker {
public:
    virtual ~ITracker()=default;
    virtual bool ready() const noexcept=0;
    virtual const char* unavailable_reason() const noexcept=0;
    virtual void reset()=0;
    virtual std::vector<Observation> update(const FrameView&,const std::vector<Box>& detections,
                                            const TrackerFrameInfo& info={})=0;
};
class Perception {
public:
    explicit Perception(std::unique_ptr<IDetector>,std::unique_ptr<ITracker> tracker={},std::string session_id={});
    const std::string& reset_session();
    FrameResult process(const FrameView&,std::uint64_t frame_id,double capture_monotonic_ms);
private:
    std::unique_ptr<IDetector> detector_;
    std::unique_ptr<ITracker> tracker_;
    std::string session_;
};
// SDK factory: throws if built without RKNN. No CPU/fake inference fallback.
std::unique_ptr<IDetector> make_rknn_detector(const std::string& path,float confidence,float nms,int padding=127);
std::unique_ptr<ITracker> make_lightfc_tracker(const std::string& model_path);
}
