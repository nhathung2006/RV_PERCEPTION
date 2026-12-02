#pragma once

#include "types.h"
#include <array>
#include <memory>

namespace rvp {
using Embedding = std::array<float, 512>;

struct ReidConfig {
    int min_crop_width = 16;
    int min_crop_height = 32;
};

class IReId {
public:
    virtual ~IReId() = default;
    virtual std::vector<std::optional<Embedding>> extract(const FrameView&, const std::vector<Box>&) = 0;
};

std::unique_ptr<IReId> make_osnet_reid(const std::string&, const ReidConfig& config = {});
}
