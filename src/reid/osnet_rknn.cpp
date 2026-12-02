#include "rv_perception/person_crop.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

#ifdef RVP_WITH_RKNN
#include "rknn_api.h"
namespace rvp {
namespace {
class OsnetReId final:public IReId {
    rknn_context context_=0;
    rknn_tensor_attr input_attr_{},output_attr_{};
    rknn_tensor_mem* input_=nullptr;
    rknn_tensor_mem* output_=nullptr;
    std::vector<std::uint8_t> model_;
    ReidConfig config_;
    std::size_t output_step_=1,element_bytes_=1;
    void cleanup()noexcept{
        if(context_){
            if(output_){rknn_destroy_mem(context_,output_);output_=nullptr;}
            if(input_){rknn_destroy_mem(context_,input_);input_=nullptr;}
            rknn_destroy(context_);context_=0;
        }
    }
    void run(){
        if(rknn_mem_sync(context_,input_,RKNN_MEMORY_SYNC_TO_DEVICE)<0 || rknn_run(context_,nullptr)<0 ||
           rknn_mem_sync(context_,output_,RKNN_MEMORY_SYNC_FROM_DEVICE)<0)
            throw std::runtime_error("OSNet RKNN inference or memory sync failed");
    }
    void validate_output(){
        const auto& a=output_attr_;
        output_step_=1;
        if(a.n_elems!=512 || a.n_dims<1 || a.n_dims>4 ||
           (a.fmt!=RKNN_TENSOR_NHWC && a.fmt!=RKNN_TENSOR_NCHW &&
            !(a.fmt==RKNN_TENSOR_UNDEFINED && a.n_dims<=2)))
            throw std::runtime_error("unsupported OSNet output shape/native layout");
        std::uint64_t elements=1;for(std::uint32_t i=0;i<a.n_dims;++i)elements*=a.dims[i];
        if(elements!=512)throw std::runtime_error("OSNet output dimensions do not contain 512 elements");
        element_bytes_=a.type==RKNN_TENSOR_FLOAT32?sizeof(float):1;
        if(a.type!=RKNN_TENSOR_FLOAT32 &&
           ((a.type!=RKNN_TENSOR_INT8 && a.type!=RKNN_TENSOR_UINT8) ||
            a.qnt_type!=RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC || !std::isfinite(a.scale) || a.scale<=0))
            throw std::runtime_error("unsupported OSNet output quantization");
        if(a.n_dims==1 && a.dims[0]==512){
            // One vector: storage padding can only follow the 512 values.
        }else if(a.n_dims==2 && a.dims[0]==1 && a.dims[1]==512){
            if(a.w_stride && a.w_stride<512)
                throw std::runtime_error("unsupported OSNet vector stride");
        }else if(a.n_dims==4 && a.fmt==RKNN_TENSOR_NCHW &&
                 a.dims[0]==1 && a.dims[1]==512 && a.dims[2]==1 && a.dims[3]==1){
            const auto width=a.w_stride?a.w_stride:1;
            // h_stride is a write-only input field in this SDK, not an output
            // pitch query. Native output has one logical row per channel.
            if(width>65536)throw std::runtime_error("invalid OSNet output stride");
            output_step_=width;
        }else if(a.n_dims==4 && a.fmt==RKNN_TENSOR_NHWC &&
                 a.dims[0]==1 && a.dims[1]==1 && a.dims[2]==1 && a.dims[3]==512){
            // All channels of the first/only pixel are contiguous.
        }else throw std::runtime_error("unsupported OSNet feature axes; expected flat512 or 1x1x512");
        const auto required=(511*output_step_+1)*element_bytes_;
        if(a.size_with_stride<required)throw std::runtime_error("OSNet output storage is shorter than its physical layout");
    }
public:
    OsnetReId(const std::string& path,const ReidConfig& config):config_(config){
        if(config.min_crop_width<1 || config.min_crop_height<1)
            throw std::invalid_argument("OSNet minimum crop size must be positive");
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file)throw std::runtime_error("cannot read OSNet model: "+path);
        const auto bytes=file.tellg();
        if(bytes<=0 || bytes>std::streamoff(32*1024*1024))throw std::runtime_error("invalid OSNet model size");
        model_.resize(std::size_t(bytes));file.seekg(0);
        if(!file.read(reinterpret_cast<char*>(model_.data()),bytes))throw std::runtime_error("truncated OSNet model");
        try{
            if(rknn_init(&context_,model_.data(),std::uint32_t(model_.size()),0,nullptr)<0)
                throw std::runtime_error("OSNet rknn_init failed");
            rknn_input_output_num io{};
            if(rknn_query(context_,RKNN_QUERY_IN_OUT_NUM,&io,sizeof(io))<0 || io.n_input!=1 || io.n_output!=1)
                throw std::runtime_error("OSNet must have one input and one output");
            if(rknn_query(context_,RKNN_QUERY_INPUT_ATTR,&input_attr_,sizeof(input_attr_))<0 ||
               input_attr_.fmt!=RKNN_TENSOR_NHWC || input_attr_.n_dims!=4 || input_attr_.dims[0]!=1 ||
               input_attr_.dims[1]!=256 || input_attr_.dims[2]!=128 || input_attr_.dims[3]!=3)
                throw std::runtime_error("OSNet requires native NHWC RGB [1,256,128,3]");
            const auto stride=input_attr_.w_stride?input_attr_.w_stride:128;
            if(stride<128 || stride>65536 || input_attr_.size_with_stride<std::uint64_t(stride)*256*3)
                throw std::runtime_error("invalid OSNet input memory stride");
            rknn_tensor_attr logical_output{};
            if(rknn_query(context_,RKNN_QUERY_OUTPUT_ATTR,&logical_output,sizeof(logical_output))<0 || logical_output.n_elems!=512)
                throw std::runtime_error("cannot query OSNet output metadata");
            // A logical [1,512] FP32 output does not imply zero-copy memory is
            // packed FP32. Bind and decode the SAME validated native descriptor.
            bool native_found=false;std::string layout_error;
            for(auto query:{RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR,RKNN_QUERY_NATIVE_OUTPUT_ATTR}){
                output_attr_={};
                if(rknn_query(context_,query,&output_attr_,sizeof(output_attr_))<0)continue;
                try{validate_output();native_found=true;break;}
                catch(const std::runtime_error& error){layout_error=error.what();}
            }
            if(!native_found)throw std::runtime_error("OSNet requires a supported RKNN native output query/layout: "+layout_error);
            input_=rknn_create_mem(context_,input_attr_.size_with_stride);
            output_=rknn_create_mem(context_,output_attr_.size_with_stride);
            input_attr_.type=RKNN_TENSOR_UINT8; // ImageNet mean/std are fused in this RKNN.
            input_attr_.pass_through=0;
            if(!input_ || !output_ || !input_->virt_addr || !output_->virt_addr ||
               input_->size<input_attr_.size_with_stride || output_->size<output_attr_.size_with_stride ||
               rknn_set_io_mem(context_,input_,&input_attr_)<0 || rknn_set_io_mem(context_,output_,&output_attr_)<0)
                throw std::runtime_error("OSNet memory allocation/bind failed");
            std::memset(input_->virt_addr,0,input_->size);
            for(int warmup=0;warmup<3;++warmup)run();
        }catch(...){cleanup();throw;}
    }
    ~OsnetReId()override{cleanup();}
    std::vector<std::optional<Embedding>> extract(const FrameView& frame,const std::vector<Box>& boxes)override{
        std::vector<std::optional<Embedding>> result(boxes.size());
        if(boxes.empty())return result;
        auto pixels=prepare_reid_rgb(frame);
        FrameView rgb{pixels.data(),pixels.size(),frame.width,frame.height,frame.width*3,PixelFormat::RGB888};
        const auto stride=input_attr_.w_stride?input_attr_.w_stride:128;
        for(std::size_t i=0;i<boxes.size();++i){
            auto crop=make_osnet_crop(rgb,boxes[i],config_);if(!crop)continue;
            std::memset(input_->virt_addr,0,input_->size);
            for(int y=0;y<256;++y)std::memcpy(static_cast<std::uint8_t*>(input_->virt_addr)+std::size_t(y)*stride*3,
                                          crop->data()+y*128*3,128*3);
            run();std::vector<float> values(512);
            for(std::size_t k=0;k<512;++k){const auto offset=k*output_step_;
                if(output_attr_.type==RKNN_TENSOR_FLOAT32){
                    std::memcpy(&values[k],static_cast<const std::uint8_t*>(output_->virt_addr)+offset*sizeof(float),sizeof(float));
                }else{
                    const int q=output_attr_.type==RKNN_TENSOR_INT8?
                        static_cast<const std::int8_t*>(output_->virt_addr)[offset]:
                        static_cast<const std::uint8_t*>(output_->virt_addr)[offset];
                    values[k]=(q-output_attr_.zp)*output_attr_.scale;
                }
            }
            result[i]=decode_osnet_feature(values);
        }
        return result;
    }
};
}
std::unique_ptr<IReId> make_osnet_reid(const std::string& path,const ReidConfig& config){
    return std::make_unique<OsnetReId>(path,config);
}
}
#else
namespace rvp {
std::unique_ptr<IReId> make_osnet_reid(const std::string&,const ReidConfig&){
    throw std::runtime_error("this build has no RV1106 RKNN OSNet backend; build with RVP_BUILD_RV1106=ON and target SDK");
}
}
#endif
