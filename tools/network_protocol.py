"""Portable RVP live wire protocol. No image or inference dependencies."""
import json
import math
import select
import struct
import time

HEADER=struct.Struct('!4sHHHHIQQIIII')
MAX_JSON=262144
MAX_FRAME=2764800

class ProtocolError(ValueError):
    pass

def unsigned(value,bits,name):
    if isinstance(value,bool) or not isinstance(value,int) or not 0<=value<2**bits:
        raise ProtocolError(f'{name} must be unsigned {bits}-bit integer')
    return value

def geometry(width,height):
    unsigned(width,32,'width');unsigned(height,32,'height')
    if not 2<=width<=1280 or not 2<=height<=720:
        raise ProtocolError('frame geometry must be within 2..1280 by 2..720')
    return width*height*3

def pack_header(frame_id,source_us,width,height):
    unsigned(frame_id,64,'frame_id');unsigned(source_us,64,'source_us')
    return HEADER.pack(b'RVPF',1,48,1,1,0,frame_id,source_us,width,height,geometry(width,height),0)

def unpack_header(data):
    if len(data)!=HEADER.size:raise ProtocolError('header must have 48 bytes')
    magic,version,size,kind,pixel,flags,frame,stamp,width,height,payload,reserved=HEADER.unpack(data)
    if (magic,version,size,kind,pixel,flags,reserved)!=(b'RVPF',1,48,1,1,0,0):
        raise ProtocolError('unsupported frame header')
    if payload!=geometry(width,height):raise ProtocolError('RGB payload size differs from geometry')
    return {'frame_id':frame,'source_read_completed_us':stamp,'width':width,'height':height,'payload_bytes':payload}

def _wait(sock,write,deadline,stop):
    if not isinstance(deadline,(float,int)) or not math.isfinite(deadline):raise ProtocolError('invalid local IO deadline')
    while True:
        if stop is not None and stop():raise InterruptedError('stopped')
        remaining=deadline-time.monotonic()
        if remaining<=0:raise TimeoutError('network operation deadline expired')
        ready=select.select([] if write else [sock],[sock] if write else [],[],min(remaining,.1))
        if ready[1 if write else 0]:return

def recv_exact(sock,size,deadline,stop=None):
    if isinstance(size,bool) or not isinstance(size,int) or not 0<=size<=MAX_FRAME:
        raise ProtocolError('invalid receive length')
    sock.setblocking(False)
    data=bytearray(size);view=memoryview(data);done=0
    while done<size:
        _wait(sock,False,deadline,stop)
        try:count=sock.recv_into(view[done:],min(size-done,65536))
        except (BlockingIOError,InterruptedError):continue
        if not count:raise ConnectionError('peer closed during receive')
        done+=count
    return bytes(data)

def send_exact(sock,data,deadline,stop=None):
    sock.setblocking(False);view=memoryview(data);done=0
    while done<len(view):
        _wait(sock,True,deadline,stop)
        try:count=sock.send(view[done:done+65536])
        except (BlockingIOError,InterruptedError):continue
        if not count:raise ConnectionError('peer closed during send')
        done+=count

def _reject_constant(value):raise ProtocolError('nonfinite JSON value: '+value)

def read_json(sock,deadline,stop=None):
    size=struct.unpack('!I',recv_exact(sock,4,deadline,stop))[0]
    if not 1<=size<=MAX_JSON:raise ProtocolError('JSON length exceeds protocol bounds')
    try:value=json.loads(recv_exact(sock,size,deadline,stop).decode('utf-8'),parse_constant=_reject_constant)
    except (UnicodeError,json.JSONDecodeError) as error:raise ProtocolError('invalid UTF-8 JSON') from error
    if not isinstance(value,dict):raise ProtocolError('JSON message must be an object')
    return value

def write_json(sock,message,deadline,stop=None):
    if not isinstance(message,dict):raise ProtocolError('JSON message must be an object')
    try:data=json.dumps(message,allow_nan=False,separators=(',',':'),ensure_ascii=False).encode('utf-8')
    except (ValueError,TypeError,UnicodeError) as error:raise ProtocolError('message is not finite UTF-8 JSON') from error
    if not 1<=len(data)<=MAX_JSON:raise ProtocolError('JSON length exceeds protocol bounds')
    send_exact(sock,struct.pack('!I',len(data))+data,deadline,stop)
