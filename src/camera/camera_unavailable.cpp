#include "rv_perception/camera.h"
#include <stdexcept>
namespace rvp {
struct LatestCamera::Impl{};
LatestCamera::LatestCamera(const std::string&,int,int,int){throw std::runtime_error("V4L2 camera is available only in the RV1106 Linux build");}
LatestCamera::~LatestCamera()=default;
CapturedFrame LatestCamera::next(std::uint64_t){throw std::runtime_error("camera unavailable");}
}
