// Simulates the RV1106 SDK's exact flattened raw6 metadata, not inference accuracy.
#include "rv_perception/perception.h"
#include "rknn_api.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
std::array<rknn_tensor_mem*,6> heads{};int contexts=0,allocations=0;
enum class Layout { flat, blocked, wrong_axes };
Layout layout=Layout::flat;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
}
extern "C" {
int rknn_init(rknn_context* c,void*,uint32_t,uint32_t,rknn_init_extend*){*c=1;++contexts;return 0;}
int rknn_destroy(rknn_context){--contexts;heads.fill(nullptr);return 0;}
int rknn_query(rknn_context,rknn_query_cmd cmd,void* data,uint32_t){
    if(cmd==RKNN_QUERY_IN_OUT_NUM){auto* io=static_cast<rknn_input_output_num*>(data);io->n_input=1;io->n_output=6;return 0;}
    auto* a=static_cast<rknn_tensor_attr*>(data);const auto index=a->index;std::memset(a,0,sizeof(*a));a->index=index;
    a->type=RKNN_TENSOR_INT8;a->qnt_type=RKNN_TENSOR_QNT_AFFINE_ASYMMETRIC;a->scale=.1f;
    if(cmd==RKNN_QUERY_INPUT_ATTR){
        a->n_dims=4;a->dims[0]=1;a->dims[1]=320;a->dims[2]=320;a->dims[3]=3;a->fmt=RKNN_TENSOR_NHWC;
        a->n_elems=a->size=a->size_with_stride=320*320*3;a->w_stride=320;return 0;
    }
    if(cmd==RKNN_QUERY_OUTPUT_ATTR && index<6){
        const auto side=40u>>(index/2);const auto channels=index%2?64u:1u;
        a->n_dims=3;a->dims[0]=1;a->dims[1]=side*side;a->dims[2]=channels;
        a->fmt=layout==Layout::blocked?RKNN_TENSOR_NC1HWC2:RKNN_TENSOR_UNDEFINED;
        if(layout==Layout::wrong_axes && index==1){a->dims[1]=channels;a->dims[2]=side*side;}
        a->n_elems=a->size=a->size_with_stride=side*side*channels;return 0;
    }
    return -1;
}
rknn_tensor_mem* rknn_create_mem(rknn_context,uint32_t n){auto* m=new rknn_tensor_mem{};m->virt_addr=std::calloc(n,1);m->size=n;++allocations;return m;}
int rknn_destroy_mem(rknn_context,rknn_tensor_mem* m){std::free(m->virt_addr);delete m;--allocations;return 0;}
int rknn_set_io_mem(rknn_context,rknn_tensor_mem* m,rknn_tensor_attr* a){if(a->n_dims==3)heads.at(a->index)=m;return 0;}
int rknn_mem_sync(rknn_context,rknn_tensor_mem*,rknn_mem_sync_mode){return 0;}
int rknn_run(rknn_context,rknn_run_extend*){
    for(std::size_t i=0;i<6;++i){if(!heads[i])return -1;std::memset(heads[i]->virt_addr,i%2?0:156,heads[i]->size);}
    static_cast<std::int8_t*>(heads[0]->virt_addr)[20*40+20]=100;
    return 0;
}
}
int main(int argc,char** argv){try{
    if(argc!=2)throw std::runtime_error("requires a path for the simulated model fixture");
    {std::ofstream model(argv[1],std::ios::binary);model.put('x');if(!model)throw std::runtime_error("cannot create fixture");}
    {
        auto detector=rvp::make_rknn_detector(argv[1],.5f,.45f);
        std::vector<std::uint8_t> rgb(640*480*3);
        rvp::FrameView frame{rgb.data(),rgb.size(),640,480,640*3,rvp::PixelFormat::RGB888};
        auto boxes=detector->detect(frame);
        check(boxes.size()==1,"flat undefined-format heads must decode one fixture detection");
        const auto& b=boxes[0];
        check(std::abs(b.x1-208)<1e-3 && std::abs(b.y1-128)<1e-3 && std::abs(b.x2-448)<1e-3 && std::abs(b.y2-368)<1e-3,
              "detector must remove padding40 and map raw6 output back to640x480");
    }
    check(contexts==0 && allocations==0,"detector resources must be released");
    for(const auto invalid : {Layout::blocked, Layout::wrong_axes}){
        layout=invalid;bool rejected=false;
        try{rvp::make_rknn_detector(argv[1],.5f,.45f);}catch(const std::runtime_error&){rejected=true;}
        check(rejected && contexts==0 && allocations==0,"invalid output layout must fail with cleanup");
    }
    std::cout<<"detector backend: flat UNDEFINED heads, 640x480 restoration, and invalid layouts passed (simulated ABI)\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
