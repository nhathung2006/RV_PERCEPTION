#pragma once
#include "types.h"
#include <array>
namespace rvp {
enum class QuantType { INT8, UINT8 };
enum class TensorLayout { CELL_MAJOR, CHANNEL_MAJOR };
struct QuantTensor {
    const void* data=nullptr;
    std::size_t elements=0;
    float scale=1;
    int zero_point=0;
    QuantType type=QuantType::INT8;
    TensorLayout layout=TensorLayout::CELL_MAJOR;
    int row_stride=0;
    std::size_t storage_elements=0;
    int cell_stride=0;
};
struct TensorShape {
    std::array<std::uint32_t,4> dimensions{};
    std::size_t rank=0;
    TensorLayout layout=TensorLayout::CELL_MAJOR;
    int width_stride=0,height_stride=0;
};
// Validate physical layout, including the shipped [1,cells,channels] flattened heads.
void set_yolo_tensor_layout(QuantTensor&,int head_index,const TensorShape&);
std::vector<Box> non_max_suppression(std::vector<Box> boxes,float iou_threshold,std::size_t max_boxes);
std::vector<Box> decode_yolo_raw6(const std::array<QuantTensor,6>& tensors,
                                  int width,int height,float score_threshold,float nms_threshold,
                                  std::size_t max_boxes=256);
}
