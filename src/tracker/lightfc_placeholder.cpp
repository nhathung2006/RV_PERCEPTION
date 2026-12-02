#include "rv_perception/perception.h"
#include <stdexcept>
namespace rvp {
class LightFcPlaceholder final:public ITracker {
public:
    bool ready()const noexcept override{return false;}
    const char* unavailable_reason()const noexcept override{return "LightFC backend is not implemented; adding an RKNN file alone is insufficient";}
    void reset()override{}
    std::vector<Observation> update(const FrameView&,const std::vector<Box>&,const TrackerFrameInfo&)override{
        throw std::runtime_error(unavailable_reason());
    }
};
std::unique_ptr<ITracker> make_lightfc_tracker(const std::string&){return std::make_unique<LightFcPlaceholder>();}
}
