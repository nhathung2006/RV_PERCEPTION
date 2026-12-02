#!/usr/bin/env python3
"""Logi/file -> RGB TCP -> real kit inference -> ID/center preview on the PC."""
import argparse
from collections import deque
import io
import json
import math
import os
from pathlib import Path
import stat
import sys
import threading
import time
import uuid
from live_client import LiveConnection,ModelFailure,numeric_ipv4
from live_camera import CameraCapture,FrameSample,LatestSlot,fit_frame,rgb_bytes,render_preview

def write_line(stream,line,stop=None):
    try:
        fd=stream.fileno()
    except (AttributeError,io.UnsupportedOperation):
        fd=None
    if fd is None or not stat.S_ISFIFO(os.fstat(fd).st_mode):
        print(line,file=stream,flush=True)
        return

    # The network worker owns stdout. Bypass its text buffer for pipes so neither
    # buffered writes nor a flush can wait indefinitely for the reader.
    data=memoryview((line+'\n').encode(stream.encoding or 'utf-8',stream.errors or 'strict'))
    deadline=time.monotonic()+1
    sent=0
    def remaining_time():
        if stop is not None and stop.is_set():
            if sent:raise OSError('output cancelled after a partial line')
            raise InterruptedError('stopped')
        remaining=deadline-time.monotonic()
        if remaining<=0:raise TimeoutError('pipe write deadline expired')
        return remaining

    def wait_to_write():
        interval=min(remaining_time(),.05)
        if stop is None:time.sleep(interval)
        else:stop.wait(interval)

    blocking=os.get_blocking(fd)
    if blocking:
        while True:
            remaining_time()
            try:
                os.set_blocking(fd,False)
                break
            except OSError as error:
                # Windows can refuse a mode change while the pipe buffer is full.
                if getattr(error,'winerror',None)!=231:raise  # ERROR_PIPE_BUSY
                wait_to_write()
    try:
        while sent<len(data):
            remaining_time()
            try:
                count=os.write(fd,data[sent:sent+4096])
            except BlockingIOError:
                count=0
            if count:
                sent+=count
            else:
                wait_to_write()
    finally:
        if blocking:os.set_blocking(fd,True)

def diagnostic(line):
    # A redirected stderr may share the same stalled pipe as stdout.
    try:write_line(sys.stderr,line)
    except OSError:pass

class RunState:
    def __init__(self):
        self.lock=threading.Lock();self.status='Connecting';self.fatal=None
        self.count=0;self.connections=0;self.errors=0;self.session=None
        self.rtts=deque(maxlen=10000);self.read_to_results=deque(maxlen=10000)
        self.processing=deque(maxlen=10000);self.arrivals=deque(maxlen=120)
        self.last_rtt=0.;self.last_read_to_result=0.;self.objects_seen=0;self.started=time.monotonic()
    def update(self,status):
        with self.lock:self.status=status
    def failure(self,error):
        with self.lock:self.errors+=1;self.status='Disconnected: '+str(error)
    def sample(self,response,rtt,read_to_result):
        with self.lock:
            self.count+=1;self.rtts.append(rtt);self.last_rtt=rtt
            self.read_to_results.append(read_to_result);self.last_read_to_result=read_to_result
            self.processing.append(response['processing_ms'])
            self.arrivals.append(time.monotonic());self.objects_seen+=len(response['result']['objects'])
            if response['session_id']!=self.session:self.connections+=1;self.session=response['session_id']
            self.status='Live | session '+self.session
    def snapshot(self):
        with self.lock:
            fps=(len(self.arrivals)-1)/(self.arrivals[-1]-self.arrivals[0]) if len(self.arrivals)>1 and self.arrivals[-1]>self.arrivals[0] else 0.
            return self.status,fps,self.last_rtt,self.last_read_to_result
    def summary(self,dropped,camera):
        def percentile(values,fraction):
            values=sorted(values)
            return values[min(len(values)-1,round((len(values)-1)*fraction))] if values else None
        with self.lock:
            elapsed=time.monotonic()-self.started
            return {'elapsed_seconds':elapsed,'frames':self.count,'effective_fps':self.count/elapsed if elapsed else 0,
                    'rtt_ms_p50':percentile(self.rtts,.5),'rtt_ms_p95':percentile(self.rtts,.95),
                    'read_to_result_ms_p50':percentile(self.read_to_results,.5),'read_to_result_ms_p95':percentile(self.read_to_results,.95),
                    'kit_processing_ms_p50':percentile(self.processing,.5),'kit_processing_ms_p95':percentile(self.processing,.95),
                    'capture_frames_overwritten':dropped,'connections_with_results':self.connections,'connection_errors':self.errors,
                    'objects_returned':self.objects_seen,'camera':camera,'fatal_error':self.fatal,
                    'note':'RTT starts at request send. Read-to-result starts at PC read completion. Percentiles use up to 10000 results.'}

def read_image(args,sequence):
    import cv2
    image=cv2.imread(str(args.image),cv2.IMREAD_COLOR);stamp=time.perf_counter_ns()//1000
    if image is None:raise RuntimeError('cannot read selected image: '+str(args.image))
    return FrameSample(sequence,stamp,fit_frame(image,args.width,args.height))

def network_worker(args,capture,results,state,stop):
    source=uuid.uuid4().hex;connection=None;generation=0;image_sequence=0;backoff=.5;next_send=0.
    def next_sample():
        nonlocal generation,image_sequence
        if capture is None:
            image_sequence+=1;return read_image(args,image_sequence)
        deadline=time.monotonic()+5
        while not stop.is_set():
            item=capture.frames.get(generation,.1)
            if stop.is_set():break
            if item is not None:
                generation,sample=item
                return sample
            if time.monotonic()>deadline:raise RuntimeError('selected camera has not produced a new frame for five seconds')
        raise InterruptedError('stopped')
    try:
        while not stop.is_set():
            if stop.wait(max(0.,next_send-time.monotonic())):break
            sample=next_sample();height,width=sample.bgr.shape[:2]
            try:
                if connection is None or (width,height)!=(connection.width,connection.height):
                    if connection is not None:connection.close()
                    results.clear();state.update(f'Connecting to {args.host}:{args.port}')
                    connection=LiveConnection(args.host,args.port,width,height,source,stop.is_set)
                    state.update('Connected | session '+connection.session_id)
                    # Handshake may take time: pick a fresh camera frame/file read.
                    sample=next_sample();height,width=sample.bgr.shape[:2]
                    if (width,height)!=(connection.width,connection.height):
                        connection.close();connection=None;continue
                rgb=rgb_bytes(sample.bgr)
                sent=time.monotonic()
                response=connection.request_frame(sample.frame_id,sample.source_us,rgb)
                send_ns,receive_ns=connection.last_timing_ns
                rtt=(receive_ns-send_ns)/1000000.
                read_to_result=(receive_ns-sample.source_us*1000)/1000000.
                state.sample(response,rtt,read_to_result);results.put((sample.bgr,response))
            except (InterruptedError,ModelFailure):
                raise
            except (OSError,ValueError) as error:
                if connection is not None:connection.close();connection=None
                results.clear();state.failure(error);diagnostic('Network: '+str(error))
                if args.no_reconnect or args.once:raise RuntimeError(str(error)) from error
                if stop.wait(backoff):break
                backoff=min(5.,backoff*2);next_send=0.
                continue
            if args.headless or args.json:
                try:write_line(sys.stdout,json.dumps(response,allow_nan=False,separators=(',',':')),stop)
                except InterruptedError:raise
                except (OSError,ValueError) as error:raise RuntimeError('stdout: '+str(error)) from error
            next_send=sent+1/min(args.fps,connection.fps_limit);backoff=.5
            if args.once:stop.set();break
    except Exception as error:
        if not (isinstance(error,InterruptedError) and stop.is_set()):
            state.fatal=str(error);state.update('Stopped: '+str(error));stop.set();diagnostic('Live input: '+str(error))
    finally:
        if connection is not None:connection.close()

def arguments(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',required=True,help='numeric IPv4 address of the kit');parser.add_argument('--port',type=int,default=8900)
    source=parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--camera',type=int,help='explicit camera index; select Logi, do not assume index 0')
    source.add_argument('--image',type=Path,help='explicit still image for NPU smoke/benchmark; no camera is opened')
    parser.add_argument('--backend',choices=('dshow','msmf','any'),default='dshow')
    parser.add_argument('--width',type=int,default=640);parser.add_argument('--height',type=int,default=480)
    parser.add_argument('--fps',type=float,default=5,help='1..60 FPS, capped by the receiver');parser.add_argument('--seconds',type=float,default=0)
    parser.add_argument('--once',action='store_true');parser.add_argument('--headless',action='store_true')
    parser.add_argument('--json',action='store_true',help='also print JSON when preview is visible')
    parser.add_argument('--no-reconnect',action='store_true');parser.add_argument('--report',type=Path)
    args=parser.parse_args(argv)
    try:args.host=numeric_ipv4(args.host)
    except ValueError as error:parser.error(str(error))
    if not 1<=args.port<=65535 or not 2<=args.width<=1280 or not 2<=args.height<=720:parser.error('port or geometry is outside protocol bounds')
    if not 1<=args.fps<=60:parser.error('fps must be in [1,60] for the receiver idle timeout')
    if not math.isfinite(args.seconds) or args.seconds<0:parser.error('seconds must be finite and nonnegative')
    if args.camera is not None and args.camera<0:parser.error('camera index must be nonnegative')
    if args.image is not None and not args.image.is_file():parser.error('image file does not exist')
    return args

def main(argv=None):
    args=arguments(argv);stop=threading.Event();results=LatestSlot();state=RunState()
    capture=CameraCapture(args.camera,args.width,args.height,args.backend) if args.camera is not None else None
    if capture is not None:capture.start()
    worker=threading.Thread(target=network_worker,args=(args,capture,results,state,stop),name='kit-network',daemon=False)
    worker.start();started=time.monotonic();title='Logi -> Luckfox | ID and center | Q to close'
    try:
        if not args.headless:
            import cv2
            cv2.namedWindow(title,cv2.WINDOW_NORMAL)
        while not stop.is_set():
            if args.seconds and time.monotonic()-started>=args.seconds:break
            if args.headless:
                stop.wait(.05);continue
            result_pair=results.peek()
            raw=capture.frames.peek() if capture is not None else None
            image,response=result_pair if result_pair is not None else (raw.bgr if raw else None,None)
            status,fps,rtt,read_to_result=state.snapshot()
            cv2.imshow(title,render_preview(image,response,status,fps,rtt,capture.frames.dropped if capture else 0,
                                           read_to_result_ms=read_to_result))
            if cv2.waitKey(10)&255 in (27,ord('q')) or cv2.getWindowProperty(title,cv2.WND_PROP_VISIBLE)<1:break
    except KeyboardInterrupt:pass
    finally:
        stop.set()
        if capture is not None:capture.stop()
        worker.join();results.close()
        if not args.headless:
            import cv2
            cv2.destroyAllWindows()
        report=state.summary(capture.frames.dropped if capture else 0,capture.info if capture else {'source':'explicit_image'})
        if args.report:
            args.report.parent.mkdir(parents=True,exist_ok=True)
            args.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
        diagnostic(json.dumps({'summary':report}))
    return 1 if state.fatal or state.count==0 else 0

if __name__=='__main__':raise SystemExit(main())
