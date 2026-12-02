"""One-in-flight client for a real RVP receiver; clocks stay in their domains."""
import errno
import ipaddress
import math
import re
import select
import socket
import time
from network_protocol import ProtocolError,geometry,pack_header,read_json,write_json,send_exact,unsigned

class ServerError(ProtocolError):
    def __init__(self,code,message):
        self.code=code
        super().__init__(f'{code}: {message}')

class ModelFailure(ServerError):
    pass

def _message(message,kind):
    if message.get('protocol')!='rvp-live' or type(message.get('version')) is not int or message['version']!=1:
        raise ProtocolError('unexpected protocol or version')
    if message.get('type')=='error':
        code=message.get('code');diagnostic=message.get('message')
        if code not in ('unsupported_version','invalid_frame','frame_timeout','model_failure') or not isinstance(diagnostic,str) or not diagnostic:
            raise ProtocolError('invalid server error')
        error=ModelFailure if code=='model_failure' else ServerError
        raise error(code,diagnostic)
    if message.get('type')!=kind:
        raise ProtocolError('unexpected protocol message; expected '+kind)

def numeric_ipv4(value):
    try:
        if isinstance(value,str):return str(ipaddress.IPv4Address(value))
    except ipaddress.AddressValueError:
        pass
    raise ValueError('host must be a numeric IPv4 address')

def _check_stop(stop):
    if stop is not None and stop():raise InterruptedError('stopped')

def _connect(sock,host,port,stop,timeout):
    _check_stop(stop)
    deadline=time.monotonic()+timeout
    sock.setblocking(False)
    status=sock.connect_ex((host,port))
    if status==0:return
    pending={errno.EINPROGRESS,errno.EALREADY,errno.EWOULDBLOCK,errno.EINTR,
             getattr(errno,'WSAEWOULDBLOCK',10035),getattr(errno,'WSAEINPROGRESS',10036),
             getattr(errno,'WSAEALREADY',10037)}
    if status not in pending:raise OSError(status,f'TCP connect to {host}:{port} failed')
    while True:
        _check_stop(stop)
        remaining=deadline-time.monotonic()
        if remaining<=0:raise TimeoutError(f'TCP connect to {host}:{port} timed out')
        _,writable,failed=select.select([], [sock], [sock], min(remaining,.1))
        if writable or failed:
            _check_stop(stop)
            status=sock.getsockopt(socket.SOL_SOCKET,socket.SO_ERROR)
            if status:raise OSError(status,f'TCP connect to {host}:{port} failed')
            return

def _finite(value,name):
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or value<0:
        raise ProtocolError('invalid '+name)
    return value

class LiveConnection:
    def __init__(self,host,port,width,height,source_stream_id,stop=None,connect_timeout=8):
        geometry(width,height)
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,64}',source_stream_id):raise ProtocolError('invalid source_stream_id')
        self.sock=None;self.width=width;self.height=height;self.stream=source_stream_id;self.stop=stop
        self.last_id=None;self.last_stamp=None
        try:
            host=numeric_ipv4(host)
            self.sock=socket.socket(socket.AF_INET,socket.SOCK_STREAM)
            _connect(self.sock,host,port,stop,connect_timeout)
            hello=read_json(self.sock,time.monotonic()+5,stop);_message(hello,'hello')
            for key,cap in [('max_width',1280),('max_height',720),('max_payload_bytes',2764800),('max_json_bytes',262144),('fps_limit',60)]:
                if type(hello.get(key)) is not int or not 1<=hello[key]<=cap:raise ProtocolError('invalid hello '+key)
            if hello.get('format')!='RGB888' or width>hello['max_width'] or height>hello['max_height'] or width*height*3>hello['max_payload_bytes']:
                raise ProtocolError('receiver cannot accept selected RGB geometry')
            self.fps_limit=hello['fps_limit']
            start={'protocol':'rvp-live','version':1,'type':'start','source_stream_id':source_stream_id,'width':width,'height':height,
                   'format':'RGB888','source_clock':'pc_monotonic','source_time_kind':'read_completed'}
            deadline=time.monotonic()+5;write_json(self.sock,start,deadline,stop)
            ready=read_json(self.sock,deadline,stop);_message(ready,'ready')
            session=ready.get('session_id')
            if not isinstance(session,str) or not 1<=len(session)<=128 or not session.isascii():raise ProtocolError('invalid session_id')
            if ready.get('source_stream_id')!=self.stream or type(ready.get('width')) is not int or type(ready.get('height')) is not int or (ready['width'],ready['height'])!=(width,height):
                raise ProtocolError('ready does not match stream geometry')
            if type(ready.get('fps_limit')) is not int or ready['fps_limit']!=self.fps_limit:raise ProtocolError('ready rate differs from hello')
            self.session_id=session
        except BaseException:
            self.close();raise

    def close(self):
        if self.sock is not None:
            try:self.sock.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            self.sock.close();self.sock=None
    def __enter__(self):return self
    def __exit__(self,*args):self.close()

    def request_frame(self,frame_id,source_us,rgb):
        if self.sock is None:raise ConnectionError('connection is closed')
        header=pack_header(frame_id,source_us,self.width,self.height)
        if len(rgb)!=self.width*self.height*3:raise ProtocolError('RGB data differs from geometry')
        if self.last_id is not None and (frame_id<=self.last_id or source_us<=self.last_stamp):raise ProtocolError('source sequence must increase')
        try:
            deadline=time.monotonic()+1
            send_ns=time.perf_counter_ns()
            send_exact(self.sock,header,deadline,self.stop);send_exact(self.sock,rgb,deadline,self.stop)
            response=read_json(self.sock,time.monotonic()+5,self.stop)
            receive_ns=time.perf_counter_ns()
            self._validate_result(response,frame_id,source_us)
            self.last_id=frame_id;self.last_stamp=source_us
            self.last_timing_ns=(send_ns,receive_ns)
            return response
        except BaseException:
            self.close();raise

    def _validate_result(self,response,frame_id,source_us):
        _message(response,'result')
        if response.get('session_id')!=self.session_id or response.get('source_stream_id')!=self.stream or type(response.get('frame_id')) is not int or response['frame_id']!=frame_id:
            raise ProtocolError('result belongs to a different frame/session')
        source=response.get('source_time',{})
        if not isinstance(source,dict) or source.get('clock')!='pc_monotonic' or source.get('kind')!='read_completed' or type(source.get('us')) is not int or source['us']!=source_us:
            raise ProtocolError('result has a different source timestamp')
        kit=response.get('kit_time',{})
        if not isinstance(kit,dict) or kit.get('clock')!='kit_monotonic':raise ProtocolError('invalid kit clock domain')
        receive=_finite(kit.get('receive_ms'),'receive_ms');begin=_finite(kit.get('infer_start_ms'),'infer_start_ms');end=_finite(kit.get('infer_end_ms'),'infer_end_ms')
        elapsed=_finite(response.get('processing_ms'),'processing_ms')
        if not receive<=begin<=end or abs((end-begin)-elapsed)>.01:raise ProtocolError('inconsistent kit timing')
        result=response.get('result',{})
        if not isinstance(result,dict) or result.get('coordinate_space')!='image_normalized' or result.get('coordinate_format')!='center_xy':raise ProtocolError('unsupported result coordinates')
        if type(result.get('image_width')) is not int or type(result.get('image_height')) is not int or (result['image_width'],result['image_height'])!=(self.width,self.height):raise ProtocolError('result geometry changed')
        objects=result.get('objects')
        if not isinstance(objects,list):raise ProtocolError('missing objects')
        for obj in objects:
            if not isinstance(obj,dict):raise ProtocolError('invalid object')
            track=obj.get('track_id');center=obj.get('center')
            if track is not None:unsigned(track,64,'track_id')
            if center is not None and (not isinstance(center,list) or len(center)!=2 or any(_finite(v,'center')>1 for v in center)):
                raise ProtocolError('center must be normalized')
            if obj.get('status')=='lost' and center is not None:raise ProtocolError('lost object cannot expose a center')
            for key in ('detection_confidence','tracking_score'):
                if obj.get(key) is not None and _finite(obj[key],key)>1:raise ProtocolError('score must be in [0,1]')
