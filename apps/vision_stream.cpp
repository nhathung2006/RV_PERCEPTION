#include "rv_perception/camera.h"
#include "rv_perception/output.h"
#include "rv_perception/runtime_factory.h"
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif
namespace {
volatile std::sig_atomic_t running=1;
void stopped(int){running=0;}
}
int main(int argc,char** argv){
    FILE* protocol=stdout;
    try{
        std::string config="configs/rv1106.json";double seconds=0;
        for(int i=1;i<argc;++i){
            std::string key=argv[i];
            if(key=="--help"){
                std::cout<<"vision_stream --config FILE [--seconds N]\n"
                           "RV1106 camera -> YOLO -> normalized centers as JSONL on stdout.\n"
                           "N=0 runs continuously. Trackers: bytetrack, bytetrack_reid (OSNet).\n";return 0;
            }
            if((key=="--config" || key=="--seconds") && i+1<argc){
                std::string value=argv[++i];
                if(key=="--config")config=value;
                else{std::size_t used=0;seconds=std::stod(value,&used);if(used!=value.size())throw std::invalid_argument("invalid duration");}
            }else throw std::invalid_argument("unknown or incomplete argument: "+key);
        }
        if(!std::isfinite(seconds) || seconds<0)throw std::invalid_argument("seconds must be finite and >= 0");
        auto c=rvp::load_config(config);
        // Defer RKNN initialization until after isolating stdout below.
#ifndef _WIN32
        // Preserve a separate metadata channel even if the vendor RKNN runtime logs to stdout.
        int descriptor=dup(STDOUT_FILENO);
        if(descriptor<0)throw std::runtime_error("cannot duplicate metadata output");
        protocol=fdopen(descriptor,"w");
        if(!protocol){close(descriptor);throw std::runtime_error("cannot open metadata output");}
        if(dup2(STDERR_FILENO,STDOUT_FILENO)<0)throw std::runtime_error("cannot redirect runtime logs");
#endif
        auto perception=rvp::make_perception(c);
        rvp::LatestCamera camera(c.camera_device,c.width,c.height,c.camera_timeout_ms);
        std::signal(SIGINT,stopped);std::signal(SIGTERM,stopped);
        std::cerr<<"mode="<<(c.tracker_backend=="none"?"detect":"tracking")
                 <<" tracker="<<c.tracker_backend<<" coordinates=center_xy_normalized\n";
        const auto start=std::chrono::steady_clock::now();auto next=start;
        std::uint64_t sequence=0;
        while(running){
            if(seconds>0 && std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()>=seconds)break;
            std::this_thread::sleep_until(next);if(!running)break;
            auto frame=camera.next(sequence);sequence=frame.sequence;
            const auto infer_start=std::chrono::steady_clock::now();
            auto result=perception.process(frame.view(),sequence,frame.capture_monotonic_ms);
            auto line=rvp::to_json_line(result);
            if(std::fwrite(line.data(),1,line.size(),protocol)!=line.size() || std::fflush(protocol))throw std::runtime_error("metadata output closed");
            next=infer_start+std::chrono::microseconds(1000000/c.fps_limit);
        }
        if(protocol!=stdout)std::fclose(protocol);
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"vision_stream: "<<e.what()<<'\n';
        if(protocol && protocol!=stdout)std::fclose(protocol);
        return 1;
    }
}
