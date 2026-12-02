#pragma once
#include "types.h"
namespace rvp {
struct Letterbox {
    int source_width, source_height, target_width, target_height;
    int resized_width, resized_height, pad_left, pad_top;
};
std::optional<Box> clip_box(const Box&, int width, int height);
std::optional<Center> normalized_center(const Box&, int width, int height);
Letterbox make_letterbox(int width, int height, int target_width, int target_height);
Box restore_box(const Box&, const Letterbox&);
void preprocess_rgb(const FrameView&, std::uint8_t* output, std::size_t bytes,
                    int output_stride_pixels, const Letterbox&, std::uint8_t padding);
}
