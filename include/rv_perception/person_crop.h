#pragma once
#include "reid.h"
namespace rvp {
// Packed RGB of the original frame; never the letterboxed detector input.
std::vector<std::uint8_t> prepare_reid_rgb(const FrameView&);
// Requires RGB888; returns nullopt for clipped, empty or undersized person ROIs.
std::optional<std::vector<std::uint8_t>> make_osnet_crop(
    const FrameView& rgb,const Box&,const ReidConfig& config={});
// Converts a real 512-D network output into a finite, unit-length feature.
Embedding decode_osnet_feature(const std::vector<float>&);
}
