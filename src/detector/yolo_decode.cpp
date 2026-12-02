#include "rv_perception/decoder.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace rvp {
void set_yolo_tensor_layout(QuantTensor& t,int head,const TensorShape& s){
    if(head<0 || head>=6 || s.width_stride<0 || s.height_stride<0 ||
       (s.layout!=TensorLayout::CELL_MAJOR && s.layout!=TensorLayout::CHANNEL_MAJOR))
        throw std::invalid_argument("invalid tensor layout metadata");
    const std::uint32_t grid=320/(8<<(head/2)),channels=head%2?64:1,cells=grid*grid;
    const auto storage=t.storage_elements?t.storage_elements:t.elements;
    if(t.elements!=std::size_t(cells)*channels)throw std::invalid_argument("invalid raw6 logical element count");
    t.row_stride=0;t.cell_stride=0;
    if(s.rank==3 && s.dimensions[0]==1 && s.dimensions[1]==cells && s.dimensions[2]==channels){
        // The actual exporter creates [1,cells,channels], even when its RKNN label is NCHW.
        const int cell_stride=s.width_stride?s.width_stride:int(channels);
        if(cell_stride<int(channels) || cell_stride>65536 || (s.height_stride && s.height_stride!=int(cells)) ||
           storage<std::size_t(cells)*cell_stride)throw std::invalid_argument("invalid flattened feature-axis stride");
        t.layout=TensorLayout::CELL_MAJOR;t.cell_stride=cell_stride;return;
    }
    bool nhwc=s.layout==TensorLayout::CELL_MAJOR && s.rank==4 && s.dimensions==std::array<std::uint32_t,4>{1,grid,grid,channels};
    bool nchw=s.layout==TensorLayout::CHANNEL_MAJOR && s.rank==4 && s.dimensions==std::array<std::uint32_t,4>{1,channels,grid,grid};
    int row=s.width_stride?s.width_stride:int(grid);
    if((!nhwc && !nchw) || row<int(grid) || row>65536 || (s.height_stride && s.height_stride!=int(grid)) ||
       storage<std::size_t(row)*grid*channels)throw std::invalid_argument("unsupported raw6 shape/spatial stride");
    t.layout=s.layout;t.row_stride=row;
}
static float iou(const Box& a,const Box& b) {
    float area=std::max(0.f,std::min(a.x2,b.x2)-std::max(a.x1,b.x1))*
               std::max(0.f,std::min(a.y2,b.y2)-std::max(a.y1,b.y1));
    float total=(a.x2-a.x1)*(a.y2-a.y1)+(b.x2-b.x1)*(b.y2-b.y1)-area;
    return total>0?area/total:0;
}
std::vector<Box> non_max_suppression(std::vector<Box> boxes,float threshold,std::size_t capacity){
    if(!std::isfinite(threshold) || threshold<0 || threshold>1 || capacity==0)
        throw std::invalid_argument("invalid NMS parameters");
    boxes.erase(std::remove_if(boxes.begin(),boxes.end(),[](const Box& b){
        return !std::isfinite(b.x1) || !std::isfinite(b.y1) || !std::isfinite(b.x2) ||
               !std::isfinite(b.y2) || !std::isfinite(b.confidence) || b.x2<=b.x1 || b.y2<=b.y1;
    }),boxes.end());
    std::stable_sort(boxes.begin(),boxes.end(),[](const Box& a,const Box& b){return a.confidence>b.confidence;});
    std::vector<Box> kept;
    for(const auto& b:boxes){
        bool suppressed=false;
        for(const auto& k:kept) if(iou(b,k)>threshold){suppressed=true;break;}
        if(!suppressed){kept.push_back(b);if(kept.size()==capacity)break;}
    }
    return kept;
}
static float value(const QuantTensor& t,std::size_t i){
    int q=t.type==QuantType::INT8?int(static_cast<const std::int8_t*>(t.data)[i]):int(static_cast<const std::uint8_t*>(t.data)[i]);
    return (q-t.zero_point)*t.scale;
}
static float sample(const QuantTensor& t,int index,int channel,int width,int height,int channels){
    if(t.cell_stride)return value(t,std::size_t(index)*t.cell_stride+channel);
    const auto row=std::size_t(t.row_stride?t.row_stride:width);
    const auto cell=std::size_t(index/width)*row+index%width;
    const auto offset=t.layout==TensorLayout::CELL_MAJOR?cell*channels+channel:std::size_t(channel)*row*height+cell;
    return value(t,offset);
}
std::vector<Box> decode_yolo_raw6(const std::array<QuantTensor,6>& ts,int w,int h,
                                  float score,float nms,std::size_t max_boxes){
    if(w!=320 || h!=320 || !std::isfinite(score) || score<0 || score>1)
        throw std::invalid_argument("decoder requires person raw6 320x320 and valid threshold");
    for(int i=0;i<6;++i){
        int stride=8<<(i/2);
        auto expected=std::size_t(w/stride)*(h/stride)*(i%2?64:1);
        const auto row=ts[i].row_stride?ts[i].row_stride:w/stride;
        const auto storage=ts[i].storage_elements?ts[i].storage_elements:ts[i].elements;
        const int channels=i%2?64:1;
        const bool flattened=ts[i].cell_stride!=0;
        const auto required=flattened?std::size_t((w/stride)*(h/stride))*std::size_t(std::max(0,ts[i].cell_stride)):
                            std::size_t(std::max(0,row))*(h/stride)*channels;
        if(!ts[i].data || ts[i].elements!=expected || row<w/stride || row>65536 ||
           ts[i].cell_stride<0 || ts[i].cell_stride>65536 ||
           (flattened && (ts[i].cell_stride<channels || ts[i].layout!=TensorLayout::CELL_MAJOR || ts[i].row_stride!=0)) ||
           storage<required || (ts[i].type!=QuantType::INT8 && ts[i].type!=QuantType::UINT8) ||
           (ts[i].layout!=TensorLayout::CELL_MAJOR && ts[i].layout!=TensorLayout::CHANNEL_MAJOR) ||
           !std::isfinite(ts[i].scale) || ts[i].scale<=0 ||
           (ts[i].type==QuantType::INT8 && (ts[i].zero_point < -128 || ts[i].zero_point>127)) ||
           (ts[i].type==QuantType::UINT8 && (ts[i].zero_point < 0 || ts[i].zero_point>255)))
            throw std::invalid_argument("incompatible raw6 tensor or quantization parameters");
    }
    std::vector<Box> candidates;
    for(int branch=0;branch<3;++branch){
        const int stride=8<<branch,gw=w/stride,gh=h/stride;
        const auto& cls=ts[branch*2];const auto& box=ts[branch*2+1];
        for(int index=0;index<gw*gh;++index){
            float probability=1.f/(1.f+std::exp(-sample(cls,index,0,gw,gh,1)));
            if(probability<score)continue;
            float distance[4]{};
            for(int side=0;side<4;++side){
                float logits[16],maximum=-INFINITY,total=0;
                for(int k=0;k<16;++k){logits[k]=sample(box,index,side*16+k,gw,gh,64);maximum=std::max(maximum,logits[k]);}
                for(float& v:logits){v=std::exp(v-maximum);total+=v;}
                for(int k=0;k<16;++k)distance[side]+=k*logits[k]/total;
            }
            float cx=(index%gw+.5f)*stride,cy=(index/gw+.5f)*stride;
            candidates.push_back({cx-distance[0]*stride,cy-distance[1]*stride,
                                  cx+distance[2]*stride,cy+distance[3]*stride,probability});
        }
    }
    return non_max_suppression(std::move(candidates),nms,max_boxes);
}
}
