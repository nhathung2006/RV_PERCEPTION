#include "rv_perception/camera.h"
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <poll.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace rvp {
static void call(int fd,unsigned long request,void* value,const char* name){
    int rc;do{rc=ioctl(fd,request,value);}while(rc<0 && errno==EINTR);
    if(rc<0)throw std::runtime_error(std::string(name)+": "+std::strerror(errno));
}
static double clock_ms(){timespec t{};if(clock_gettime(CLOCK_MONOTONIC,&t))throw std::runtime_error("CLOCK_MONOTONIC unavailable");return t.tv_sec*1000.+t.tv_nsec/1e6;}
struct LatestCamera::Impl {
    struct Buffer{void* address=MAP_FAILED;std::size_t bytes=0;};
    int fd=-1,timeout;bool streaming=false;
    std::atomic<bool> running{true};
    std::vector<Buffer> buffers;
    CapturedFrame latest;
    std::mutex mutex;std::condition_variable changed;
    std::exception_ptr error;
    std::thread worker;
    explicit Impl(int ms):timeout(ms){}
    void cleanup()noexcept{
        running=false;changed.notify_all();if(worker.joinable())worker.join();
        if(streaming){auto type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;ioctl(fd,VIDIOC_STREAMOFF,&type);streaming=false;}
        for(auto& b:buffers)if(b.address!=MAP_FAILED){munmap(b.address,b.bytes);b.address=MAP_FAILED;}
        if(fd>=0){close(fd);fd=-1;}
    }
    ~Impl(){cleanup();}
    void queue(unsigned index){
        v4l2_buffer b{};v4l2_plane plane{};
        b.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;b.memory=V4L2_MEMORY_MMAP;b.index=index;b.length=1;b.m.planes=&plane;
        call(fd,VIDIOC_QBUF,&b,"VIDIOC_QBUF");
    }
    void capture(){
        try{
            CapturedFrame frame;{std::lock_guard<std::mutex> lock(mutex);frame=latest;}
            double last=clock_ms();
            while(running){
                pollfd descriptor{fd,POLLIN,0};int rc=poll(&descriptor,1,100);
                if(rc<0){if(errno==EINTR)continue;throw std::runtime_error("camera poll failed");}
                if(rc==0){if(clock_ms()-last>timeout)throw std::runtime_error("camera frame timeout");continue;}
                if(descriptor.revents&(POLLERR|POLLHUP|POLLNVAL))throw std::runtime_error("camera disconnected/poll error");
                v4l2_buffer b{};v4l2_plane plane{};
                b.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;b.memory=V4L2_MEMORY_MMAP;b.length=1;b.m.planes=&plane;
                if(ioctl(fd,VIDIOC_DQBUF,&b)<0){if(errno==EAGAIN || errno==EINTR)continue;throw std::runtime_error("VIDIOC_DQBUF failed");}
                if(b.index>=buffers.size())throw std::runtime_error("invalid camera buffer index");
                const auto needed=frame.pixels.size();
                if((b.flags&V4L2_BUF_FLAG_ERROR) || plane.data_offset>buffers[b.index].bytes ||
                   plane.bytesused>buffers[b.index].bytes || plane.bytesused<plane.data_offset ||
                   plane.bytesused-plane.data_offset<needed)
                    throw std::runtime_error("camera frame is truncated/invalid");
                if((b.flags&V4L2_BUF_FLAG_TIMESTAMP_MASK)!=V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC ||
                   b.timestamp.tv_sec<0 || b.timestamp.tv_usec<0 || b.timestamp.tv_usec>=1000000)
                    throw std::runtime_error("camera must provide valid monotonic capture timestamps; dequeue time is not capture time");
                frame.capture_monotonic_ms=b.timestamp.tv_sec*1000.+b.timestamp.tv_usec/1000.;
                if(frame.capture_monotonic_ms<=0 || frame.capture_monotonic_ms>clock_ms()+100)
                    throw std::runtime_error("invalid camera capture timestamp");
                std::memcpy(frame.pixels.data(),static_cast<const std::uint8_t*>(buffers[b.index].address)+plane.data_offset,needed);
                queue(b.index);last=clock_ms();
                {std::lock_guard<std::mutex> lock(mutex);frame.sequence=latest.sequence+1;latest=frame;}
                changed.notify_one();
            }
        }catch(...){std::lock_guard<std::mutex> lock(mutex);error=std::current_exception();running=false;changed.notify_all();}
    }
};
LatestCamera::LatestCamera(const std::string& path,int width,int height,int timeout_ms):impl_(std::make_unique<Impl>(timeout_ms)){
    auto& i=*impl_;i.fd=open(path.c_str(),O_RDWR|O_NONBLOCK|O_CLOEXEC);
    if(i.fd<0)throw std::runtime_error("cannot open camera: "+path);
    v4l2_format format{};format.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    format.fmt.pix_mp.width=width;format.fmt.pix_mp.height=height;format.fmt.pix_mp.pixelformat=V4L2_PIX_FMT_NV12;
    format.fmt.pix_mp.field=V4L2_FIELD_NONE;format.fmt.pix_mp.num_planes=1;
    call(i.fd,VIDIOC_S_FMT,&format,"VIDIOC_S_FMT");auto& p=format.fmt.pix_mp;
    if(p.pixelformat!=V4L2_PIX_FMT_NV12 || p.num_planes!=1 || !p.width || !p.height || p.width>4096 || p.height>4096 || p.width%2 || p.height%2 ||
       p.plane_fmt[0].bytesperline<p.width || p.plane_fmt[0].bytesperline>65536 || p.plane_fmt[0].bytesperline%2)
        throw std::runtime_error("camera must provide contiguous one-plane NV12");
    unsigned encoding=p.ycbcr_enc;
    if(encoding==V4L2_YCBCR_ENC_DEFAULT)encoding=V4L2_MAP_YCBCR_ENC_DEFAULT(p.colorspace);
    unsigned quant=p.quantization;
    if(quant==V4L2_QUANTIZATION_DEFAULT)quant=V4L2_MAP_QUANTIZATION_DEFAULT(0,p.colorspace,encoding);
    if((encoding!=V4L2_YCBCR_ENC_601 && encoding!=V4L2_YCBCR_ENC_709 && encoding!=V4L2_YCBCR_ENC_SYCC) ||
       (quant!=V4L2_QUANTIZATION_FULL_RANGE && quant!=V4L2_QUANTIZATION_LIM_RANGE))
        throw std::runtime_error("unsupported camera YCbCr matrix/range");
    i.latest.width=int(p.width);i.latest.height=int(p.height);i.latest.stride=int(p.plane_fmt[0].bytesperline);
    i.latest.full_range=quant==V4L2_QUANTIZATION_FULL_RANGE;i.latest.bt709=encoding==V4L2_YCBCR_ENC_709;
    i.latest.pixels.resize(std::size_t(i.latest.stride)*i.latest.height*3/2);
    v4l2_requestbuffers request{};request.count=4;request.type=format.type;request.memory=V4L2_MEMORY_MMAP;
    call(i.fd,VIDIOC_REQBUFS,&request,"VIDIOC_REQBUFS");
    if(request.count<1 || request.count>32)throw std::runtime_error("invalid camera buffer count");
    i.buffers.resize(request.count);
    for(unsigned index=0;index<request.count;++index){
        v4l2_buffer b{};v4l2_plane plane{};b.type=format.type;b.memory=V4L2_MEMORY_MMAP;
        b.index=index;b.length=1;b.m.planes=&plane;
        call(i.fd,VIDIOC_QUERYBUF,&b,"VIDIOC_QUERYBUF");
        if(plane.length<i.latest.pixels.size())throw std::runtime_error("camera buffer too small");
        i.buffers[index].bytes=plane.length;
        i.buffers[index].address=mmap(nullptr,plane.length,PROT_READ|PROT_WRITE,MAP_SHARED,i.fd,plane.m.mem_offset);
        if(i.buffers[index].address==MAP_FAILED)throw std::runtime_error("camera mmap failed");
        i.queue(index);
    }
    auto type=format.type;call(i.fd,VIDIOC_STREAMON,&type,"VIDIOC_STREAMON");i.streaming=true;
    i.worker=std::thread([&i]{i.capture();});
}
LatestCamera::~LatestCamera()=default;
CapturedFrame LatestCamera::next(std::uint64_t after){
    auto& i=*impl_;std::unique_lock<std::mutex> lock(i.mutex);
    bool woke=i.changed.wait_for(lock,std::chrono::milliseconds(i.timeout+250),[&]{return i.error || !i.running || i.latest.sequence>after;});
    if(i.error)std::rethrow_exception(i.error);
    if(!woke || !i.running || i.latest.sequence<=after)throw std::runtime_error("no fresh camera frame");
    return i.latest;
}
}
