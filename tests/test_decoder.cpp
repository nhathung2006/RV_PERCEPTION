#include "rv_perception/decoder.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
static void check(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(){try {
    std::array<std::vector<std::int8_t>,6> data;
    std::array<rvp::QuantTensor,6> tensors;
    for(int i=0;i<6;++i){int stride=8<<(i/2);data[i].assign((320/stride)*(320/stride)*(i%2?64:1),-100);
        tensors[i]={data[i].data(),data[i].size(),.1f,0,rvp::QuantType::INT8};}
    const int cell=3*40+2;data[0][cell]=100;
    for(int side=0;side<4;++side)data[1][cell*64+side*16+1]=100;
    auto boxes=rvp::decode_yolo_raw6(tensors,320,320,.5f,.5f);
    check(boxes.size()==1,"one synthetic raw6 detection must decode");
    check(std::abs(boxes[0].x1-12)<1e-4 && std::abs(boxes[0].y1-20)<1e-4 &&
          std::abs(boxes[0].x2-28)<1e-4 && std::abs(boxes[0].y2-36)<1e-4,"DFL grid/stride decode");
    check(boxes[0].confidence>.99,"sigmoid score");
    auto flat=tensors[1];flat.storage_elements=data[1].size();
    rvp::TensorShape flat_shape{{1,1600,64,0},3,rvp::TensorLayout::CHANNEL_MAJOR,0,0};
    rvp::set_yolo_tensor_layout(flat,1,flat_shape);
    auto flat_set=tensors;flat_set[1]=flat;
    auto flat_boxes=rvp::decode_yolo_raw6(flat_set,320,320,.5f,.5f);
    check(flat_boxes.size()==1 && std::abs(flat_boxes[0].x1-12)<1e-4,"shipped flattened heads remain cell-major even with NCHW metadata");
    std::vector<std::int8_t> feature_padded(1600*80,-100);
    for(int side=0;side<4;++side)feature_padded[cell*80+side*16+1]=100;
    flat.data=feature_padded.data();flat.storage_elements=feature_padded.size();flat_shape.width_stride=80;
    rvp::set_yolo_tensor_layout(flat,1,flat_shape);flat_set[1]=flat;
    flat_boxes=rvp::decode_yolo_raw6(flat_set,320,320,.5f,.5f);
    check(flat_boxes.size()==1 && std::abs(flat_boxes[0].x1-12)<1e-4,"flattened feature stride is separate from spatial row stride");
    std::vector<std::int8_t> planar(data[1].size(),-100);
    for(int side=0;side<4;++side)planar[(side*16+1)*1600+cell]=100;
    auto saved=tensors[1];tensors[1].data=planar.data();tensors[1].layout=rvp::TensorLayout::CHANNEL_MAJOR;
    auto nchw=rvp::decode_yolo_raw6(tensors,320,320,.5f,.5f);
    check(nchw.size()==1 && std::abs(nchw[0].x1-12)<1e-4,"NCHW output requires channel-major decode");
    tensors[1]=saved;
    std::vector<std::int8_t> padded(48*40*64,-100);
    for(int side=0;side<4;++side)padded[(3*48+2)*64+side*16+1]=100;
    tensors[1].data=padded.data();tensors[1].row_stride=48;tensors[1].storage_elements=padded.size();
    auto padded_boxes=rvp::decode_yolo_raw6(tensors,320,320,.5f,.5f);
    check(padded_boxes.size()==1 && std::abs(padded_boxes[0].x1-12)<1e-4,"honor physical row stride");
    tensors[1]=saved;
    auto kept=rvp::non_max_suppression({{0,0,10,10,.9f},{1,1,11,11,.8f},{20,20,30,30,.7f}},.5f,256);
    check(kept.size()==2 && kept[0].confidence==.9f,"NMS preserves higher score");
    tensors[1].elements--;bool bad=false;
    try{rvp::decode_yolo_raw6(tensors,320,320,.5f,.5f);}catch(const std::invalid_argument&){bad=true;}
    check(bad,"reject incompatible tensor layout");
    tensors[1].elements++;tensors[0].scale=0;bad=false;
    try{rvp::decode_yolo_raw6(tensors,320,320,.5f,.5f);}catch(const std::invalid_argument&){bad=true;}
    check(bad,"reject invalid quantization");
    std::cout<<"decoder: 10 checks passed\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
