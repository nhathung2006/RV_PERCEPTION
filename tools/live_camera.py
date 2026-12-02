"""Bounded capture and presentation helpers; no neural networks run on the PC."""
from dataclasses import dataclass
import threading
import time

class LatestSlot:
    def __init__(self):
        self._condition=threading.Condition();self._generation=0;self._taken=0
        self._value=None;self._closed=False;self._error=None;self.dropped=0
    def put(self,value):
        with self._condition:
            if self._closed:return
            if self._generation>self._taken and self._value is not None:self.dropped+=1
            self._generation+=1;self._value=value;self._condition.notify_all()
    def get(self,after,timeout=.1):
        end=time.monotonic()+timeout
        with self._condition:
            while self._generation<=after and not self._closed and self._error is None:
                remaining=end-time.monotonic()
                if remaining<=0:return None
                self._condition.wait(min(remaining,.1))
            if self._error is not None:raise RuntimeError(str(self._error))
            if self._generation<=after:return None
            self._taken=self._generation
            return self._generation,self._value
    def peek(self):
        with self._condition:return self._value
    def clear(self):
        with self._condition:
            self._value=None;self._generation+=1;self._taken=self._generation;self._condition.notify_all()
    def fail(self,error):
        with self._condition:self._error=error;self._condition.notify_all()
    def close(self):
        with self._condition:self._closed=True;self._condition.notify_all()

@dataclass
class FrameSample:
    frame_id:int
    source_us:int
    bgr:object

def fit_frame(bgr,width,height):
    import cv2
    h,w=bgr.shape[:2]
    scale=min(1.,width/w,height/h)
    if scale<1:bgr=cv2.resize(bgr,(max(2,round(w*scale)),max(2,round(h*scale))),interpolation=cv2.INTER_AREA)
    return bgr

def rgb_bytes(bgr):
    import cv2
    return cv2.cvtColor(bgr,cv2.COLOR_BGR2RGB).tobytes()

class CameraCapture:
    def __init__(self,index,width,height,backend='dshow'):
        self.index=index;self.width=width;self.height=height;self.backend=backend
        self.frames=LatestSlot();self.stop_event=threading.Event();self.info=None
        self.thread=threading.Thread(target=self._run,name='logi-capture',daemon=True)
    def start(self):self.thread.start()
    def stop(self):
        self.stop_event.set();self.frames.close();self.thread.join(3)
    def _run(self):
        import cv2
        capture=None
        try:
            api={'dshow':cv2.CAP_DSHOW,'msmf':cv2.CAP_MSMF,'any':cv2.CAP_ANY}[self.backend]
            capture=cv2.VideoCapture(self.index,api)
            if not capture.isOpened():raise RuntimeError(f'cannot open selected camera index {self.index} using {self.backend}')
            capture.set(cv2.CAP_PROP_FRAME_WIDTH,self.width);capture.set(cv2.CAP_PROP_FRAME_HEIGHT,self.height)
            sequence=0
            while not self.stop_event.is_set():
                ok,image=capture.read();stamp=time.perf_counter_ns()//1000
                if not ok or image is None:raise RuntimeError('selected camera stopped returning frames')
                if self.info is None:self.info={'index':self.index,'backend':self.backend,'capture_width':image.shape[1],'capture_height':image.shape[0]}
                image=fit_frame(image,self.width,self.height)
                sequence+=1;self.frames.put(FrameSample(sequence,stamp,image))
        except Exception as error:self.frames.fail(error)
        finally:
            if capture is not None:capture.release()

def render_preview(image,result,status,fps,rtt_ms,dropped,*,read_to_result_ms=None):
    import cv2
    import numpy as np
    canvas=image.copy() if image is not None else np.zeros((480,640,3),dtype=np.uint8)
    h,w=canvas.shape[:2]
    lost_ids=[]
    if result is not None:
        for obj in result['result']['objects']:
            if obj.get('status')=='lost':
                if obj.get('track_id') is not None:lost_ids.append(str(obj['track_id']))
                continue
            if obj.get('center') is None:continue
            cx,cy=obj['center'];point=(max(0,min(w-1,round(cx*w))),max(0,min(h-1,round(cy*h))))
            cv2.drawMarker(canvas,point,(0,255,0),cv2.MARKER_CROSS,16,2)
            label=f"ID {obj['track_id']}"
            if obj.get('detection_confidence') is not None:label+=f" {obj['detection_confidence']:.2f}"
            cv2.putText(canvas,label,(max(0,min(w-120,point[0]+7)),max(25,point[1]-7)),cv2.FONT_HERSHEY_SIMPLEX,.5,(0,255,0),1,cv2.LINE_AA)
    width=max(w,480)
    latency=f'RTT {rtt_ms:.0f} ms'
    if read_to_result_ms is not None:latency+=f' | read-to-result {read_to_result_ms:.0f} ms'
    lines=[status[:80],f'{fps:.1f} FPS | {latency} | dropped {dropped}']
    font=cv2.FONT_HERSHEY_SIMPLEX
    if lost_ids:
        line='Lost IDs:'
        for track_id in lost_ids:
            candidate=f'{line} {track_id}'
            if cv2.getTextSize(candidate,font,.43,1)[0][0]>width-16:
                lines.append(line)
                line=track_id
            else:
                line=candidate
        lines.append(line)
    canvas=cv2.copyMakeBorder(canvas,0,len(lines)*21+7,0,width-w,cv2.BORDER_CONSTANT,value=(20,20,20))
    for i,line in enumerate(lines):
        cv2.putText(canvas,line,(8,h+18+i*21),font,.43,(240,240,240),1)
    return canvas
