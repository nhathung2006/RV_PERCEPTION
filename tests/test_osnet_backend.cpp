// RKNN ABI simulator: exercises the actual OSNet factory, binding, dequantization
// and cleanup without claiming model inference or hardware accuracy.
#include "rv_perception/reid.h"
#include "rknn_api.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
rknn_tensor_mem* bound_output=nullptr;
int contexts=0,allocations=0;
bool native_available=true;
int native_mode=0;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
}
extern "C" {
int rknn_init(rknn_context* context,void*,uint32_t,uint32_t,rknn_init_extend*){*context=1;++contexts;return 0;}
int rknn_destroy(rknn_context){--contexts;bound_output=nullptr;return 0;}
int rknn_query(rknn_context,rknn_query_cmd cmd,void* data,uint32_t){
    if(cmd==RKNN_QUERY_IN_OUT_NUM){auto* io=static_cast<rknn_input_output_num*>(data);io->n_input=1;io->n_output=1;return 0;}
    auto* attr=static_cast<rknn_tensor_attr*>(data);std::memset(attr,0,sizeof(*attr));
    if(cmd==RKNN_QUERY_INPUT_ATTR){
        attr->n_dims=4;attr->dims[0]=1;attr->dims[1]=256;attr->dims[2]=128;attr->dims[3]=3;
        attr->fmt=RKNN_TENSOR_NHWC;attr->type=RKNN_TENSOR_UINT8;attr->w_stride=128;
        attr->size=attr->size_with_stride=256*128*3;attr->n_elems=256*128*3;return 0;
    }
    if(cmd==RKNN_QUERY_OUTPUT_ATTR){
        // Logical model output differs from the memory NPU actually writes.
        attr->n_dims=2;attr->dims[0]=1;attr->dims[1]=512;attr->n_elems=512;
        attr->fmt=RKNN_TENSOR_NCHW;attr->type=RKNN_TENSOR_FLOAT32;
        attr->size=attr->size_with_stride=512*4;return 0;
    }
    if(cmd==RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR || cmd==RKNN_QUERY_NATIVE_OUTPUT_ATTR){
        if(!native_available)return -1;
        if(native_mode==4 && cmd==RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR)return -1;
        attr->n_dims=4;attr->dims[0]=1;attr->dims[1]=1;attr->dims[2]=1;attr->dims[3]=512;attr->n_elems=512;
        attr->fmt=RKNN_TENSOR_NHWC;attr->type=RKNN_TENSOR_INT8;
        attr->qnt_type=RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC;attr->scale=.25f;attr->zp=-5;
        attr->size=attr->size_with_stride=512;
        if(native_mode==1 || native_mode==4){
            attr->fmt=RKNN_TENSOR_NCHW;attr->dims[1]=512;attr->dims[2]=1;attr->dims[3]=1;
            attr->w_stride=2;attr->size_with_stride=1024;
        }else if(native_mode==2 || native_mode==3){
            attr->n_dims=2;attr->dims[0]=1;attr->dims[1]=512;attr->dims[2]=attr->dims[3]=0;
            attr->fmt=RKNN_TENSOR_UNDEFINED;
            if(native_mode==2){attr->type=RKNN_TENSOR_UINT8;attr->zp=128;}
            else{attr->type=RKNN_TENSOR_FLOAT32;attr->qnt_type=RKNN_TENSOR_QNT_NONE;attr->size=attr->size_with_stride=2048;}
        }
        return 0;
    }
    return -1;
}
rknn_tensor_mem* rknn_create_mem(rknn_context,uint32_t size){
    auto* memory=new rknn_tensor_mem{};memory->virt_addr=std::calloc(size,1);memory->size=size;++allocations;return memory;
}
int rknn_destroy_mem(rknn_context,rknn_tensor_mem* memory){std::free(memory->virt_addr);delete memory;--allocations;return 0;}
int rknn_set_io_mem(rknn_context,rknn_tensor_mem* memory,rknn_tensor_attr* attr){
    if(attr->n_elems==512){
        const auto expected=native_mode==2?RKNN_TENSOR_UINT8:(native_mode==3?RKNN_TENSOR_FLOAT32:RKNN_TENSOR_INT8);
        if(attr->type!=expected)return -1;
        bound_output=memory;
    }
    return 0;
}
int rknn_mem_sync(rknn_context,rknn_tensor_mem*,rknn_mem_sync_mode){return 0;}
int rknn_run(rknn_context,rknn_run_extend*){
    if(!bound_output)return -1;
    const bool padded=native_mode==1 || native_mode==4;
    if(native_mode==3){
        std::memset(bound_output->virt_addr,0,bound_output->size);
        auto* feature=static_cast<float*>(bound_output->virt_addr);feature[0]=3;feature[1]=4;
    }else if(native_mode==2){
        std::memset(bound_output->virt_addr,128,bound_output->size);
        auto* feature=static_cast<std::uint8_t*>(bound_output->virt_addr);feature[0]=131;feature[1]=132;
    }else{
        std::memset(bound_output->virt_addr,padded?127:251,bound_output->size);
        auto* feature=static_cast<std::int8_t*>(bound_output->virt_addr);
        const int step=padded?2:1;for(int i=0;i<512;++i)feature[i*step]=-5;
        feature[0]=-2;feature[step]=-1;
    }
    return 0;
}
}
int main(int argc,char** argv){try{
    if(argc!=2)throw std::runtime_error("requires writable temporary model path");
    {std::ofstream model(argv[1],std::ios::binary);model<<"simulated model";}
    for(native_mode=0;native_mode<5;++native_mode){
        auto reid=rvp::make_osnet_reid(argv[1]);
        std::vector<std::uint8_t> rgb(32*64*3,100);
        rvp::FrameView frame{rgb.data(),rgb.size(),32,64,32*3,rvp::PixelFormat::RGB888};
        auto output=reid->extract(frame,{{0,0,32,64,.9f},{0,0,2,2,.9f}});
        check(output.size()==2 && output[0] && !output[1],"OSNet optional features must preserve ROI index");
        check(std::abs((*output[0])[0]-.6f)<1e-6 && std::abs((*output[0])[1]-.8f)<1e-6,
              "OSNet must read native INT8 output, apply zero point/scale, then normalize");
    }
    check(contexts==0 && allocations==0,"OSNet destructor must release context and both buffers");
    native_available=false;bool rejected=false;
    try{rvp::make_osnet_reid(argv[1]);}catch(const std::runtime_error&){rejected=true;}
    check(rejected && contexts==0 && allocations==0,"unknown physical output layout must fail with clean resources");
    std::cout<<"osnet backend: 5 native layout/type cases, dequantization, ROI indexing and cleanup passed (simulated ABI)\n";
}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;}}
