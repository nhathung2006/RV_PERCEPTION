#include "rv_perception/perception.h"
#include "rv_perception/geometry.h"
#include "rv_perception/decoder.h"
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

#ifdef RVP_WITH_RKNN
#include "rknn_api.h"
namespace rvp {
class RknnDetector final:public IDetector {
    rknn_context context_=0;
    rknn_tensor_attr input_attr_{};
    std::array<rknn_tensor_attr,6> output_attrs_{};
    rknn_tensor_mem* input_=nullptr;
    std::array<rknn_tensor_mem*,6> outputs_{};
    std::array<QuantTensor,6> tensor_layouts_{};
    std::vector<std::uint8_t> model_;
    float confidence_,nms_;
    int padding_;
    void cleanup()noexcept{
        if(context_){
            for(auto*& out:outputs_)if(out){rknn_destroy_mem(context_,out);out=nullptr;}
            if(input_){rknn_destroy_mem(context_,input_);input_=nullptr;}
            rknn_destroy(context_);context_=0;
        }
    }
    void run(){
        if(rknn_mem_sync(context_,input_,RKNN_MEMORY_SYNC_TO_DEVICE)<0 || rknn_run(context_,nullptr)<0)
            throw std::runtime_error("RKNN inference/input sync failed");
        for(auto* out:outputs_)if(rknn_mem_sync(context_,out,RKNN_MEMORY_SYNC_FROM_DEVICE)<0)
            throw std::runtime_error("RKNN output sync failed");
    }
public:
    RknnDetector(const std::string& path,float conf,float nms,int padding):confidence_(conf),nms_(nms),padding_(padding){
        if(!std::isfinite(conf) || conf<0 || conf>1 || !std::isfinite(nms) || nms<0 || nms>1 || padding<0 || padding>255)
            throw std::invalid_argument("invalid detector parameters");
        std::ifstream input(path,std::ios::binary|std::ios::ate);
        if(!input)throw std::runtime_error("cannot read detector model: "+path);
        auto length=input.tellg();
        if(length<=0 || length>std::streamoff(256*1024*1024))throw std::runtime_error("invalid detector model size");
        model_.resize(std::size_t(length));input.seekg(0);
        if(!input.read(reinterpret_cast<char*>(model_.data()),length))throw std::runtime_error("truncated detector model");
        try{
            if(rknn_init(&context_,model_.data(),std::uint32_t(model_.size()),0,nullptr)<0)throw std::runtime_error("rknn_init failed");
            rknn_input_output_num io{};
            if(rknn_query(context_,RKNN_QUERY_IN_OUT_NUM,&io,sizeof(io))<0 || io.n_input!=1 || io.n_output!=6)
                throw std::runtime_error("YOLO model must have one input and six raw heads");
            if(rknn_query(context_,RKNN_QUERY_INPUT_ATTR,&input_attr_,sizeof(input_attr_))<0 ||
               input_attr_.fmt!=RKNN_TENSOR_NHWC || input_attr_.n_dims!=4 || input_attr_.dims[0]!=1 ||
               input_attr_.dims[1]!=320 || input_attr_.dims[2]!=320 || input_attr_.dims[3]!=3)
                throw std::runtime_error("detector requires native NHWC [1,320,320,3]");
            const auto stride=input_attr_.w_stride?input_attr_.w_stride:320;
            if(stride<320 || input_attr_.size_with_stride<std::uint64_t(stride)*320*3)
                throw std::runtime_error("invalid RKNN input memory layout");
            input_=rknn_create_mem(context_,input_attr_.size_with_stride);
            input_attr_.type=RKNN_TENSOR_UINT8;
            if(!input_ || !input_->virt_addr || input_->size<input_attr_.size_with_stride ||
               rknn_set_io_mem(context_,input_,&input_attr_)<0)throw std::runtime_error("RKNN input allocation/bind failed");
            for(int i=0;i<6;++i){
                auto& attr=output_attrs_[i];attr.index=i;
                const std::uint32_t side=320/(8<<(i/2)),cells=side*side,channels=i%2?64:1;
                const std::uint32_t expected=cells*channels;
                if(rknn_query(context_,RKNN_QUERY_OUTPUT_ATTR,&attr,sizeof(attr))<0 || attr.n_elems!=expected ||
                   (attr.type!=RKNN_TENSOR_INT8 && attr.type!=RKNN_TENSOR_UINT8) ||
                   attr.qnt_type!=RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC || !std::isfinite(attr.scale) || attr.scale<=0 ||
                   attr.size_with_stride<expected)
                    throw std::runtime_error("unsupported raw6 tensor layout/quantization");
                // The deployed RV1106 raw heads are cell-major [1,cells,channels].
                const bool flat_native=attr.fmt==RKNN_TENSOR_UNDEFINED && attr.n_dims==3 &&
                    attr.dims[0]==1 && attr.dims[1]==cells && attr.dims[2]==channels;
                if((attr.fmt!=RKNN_TENSOR_NHWC && attr.fmt!=RKNN_TENSOR_NCHW && !flat_native) || attr.n_dims>4 ||
                   attr.w_stride>65536 || attr.h_stride>65536)
                    throw std::runtime_error("blocked native raw6 formats are unsupported");
                auto& logical=tensor_layouts_[i];logical.elements=attr.n_elems;logical.scale=attr.scale;logical.zero_point=attr.zp;
                logical.type=attr.type==RKNN_TENSOR_INT8?QuantType::INT8:QuantType::UINT8;
                logical.storage_elements=attr.size_with_stride;
                TensorShape shape;shape.rank=attr.n_dims;shape.width_stride=int(attr.w_stride);shape.height_stride=int(attr.h_stride);
                shape.layout=attr.fmt==RKNN_TENSOR_NCHW?TensorLayout::CHANNEL_MAJOR:TensorLayout::CELL_MAJOR;
                for(unsigned axis=0;axis<attr.n_dims;++axis)shape.dimensions[axis]=attr.dims[axis];
                set_yolo_tensor_layout(logical,i,shape);
                outputs_[i]=rknn_create_mem(context_,attr.size_with_stride);
                if(!outputs_[i] || !outputs_[i]->virt_addr || outputs_[i]->size<attr.size_with_stride ||
                   rknn_set_io_mem(context_,outputs_[i],&attr)<0)throw std::runtime_error("RKNN output allocation/bind failed");
            }
            std::memset(input_->virt_addr,padding_,input_attr_.size_with_stride);
            for(int warmup=0;warmup<3;++warmup)run();
        }catch(...){cleanup();throw;}
    }
    ~RknnDetector()override{cleanup();}
    std::vector<Box> detect(const FrameView& f)override{
        auto transform=make_letterbox(f.width,f.height,320,320);
        int stride=input_attr_.w_stride?int(input_attr_.w_stride):320;
        preprocess_rgb(f,static_cast<std::uint8_t*>(input_->virt_addr),input_attr_.size_with_stride,stride,transform,std::uint8_t(padding_));
        run();
        auto tensors=tensor_layouts_;
        for(int i=0;i<6;++i)tensors[i].data=outputs_[i]->virt_addr;
        auto boxes=decode_yolo_raw6(tensors,320,320,confidence_,nms_);
        std::vector<Box> result;
        for(const auto& b:boxes){auto mapped=clip_box(restore_box(b,transform),f.width,f.height);if(mapped)result.push_back(*mapped);}
        return result;
    }
};
std::unique_ptr<IDetector> make_rknn_detector(const std::string& p,float c,float n,int pad){return std::make_unique<RknnDetector>(p,c,n,pad);}
}
#else
namespace rvp {
std::unique_ptr<IDetector> make_rknn_detector(const std::string&,float,float,int){
    throw std::runtime_error("this build has no RV1106 RKNN backend; build with RVP_BUILD_RV1106=ON and target SDK");
}
}
#endif
