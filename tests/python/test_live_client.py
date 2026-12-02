from contextlib import redirect_stdout
import json
import os
import pathlib
import socket
import sys
import threading
import time
import unittest
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[2]/'tools'))
from network_protocol import read_json,write_json,recv_exact,unpack_header,ProtocolError
from live_client import LiveConnection
from live_camera import LatestSlot
from live_camera import FrameSample
from camera_sender import RunState, arguments, network_worker

class Peer:
    def __init__(self,wrong_id=False,model_failure=False):
        self.server=socket.socket();self.server.bind(('127.0.0.1',0));self.server.listen(1)
        self.port=self.server.getsockname()[1];self.error=None;self.payload=None;self.wrong_id=wrong_id
        self.model_failure=model_failure
        self.worker=threading.Thread(target=self.run,daemon=True);self.worker.start()
    def run(self):
        try:
            with self.server:
                self.server.settimeout(2)
                sock,_=self.server.accept()
                with sock:
                    deadline=time.monotonic()+2
                    write_json(sock,{'protocol':'rvp-live','version':1,'type':'hello','format':'RGB888','max_width':1280,'max_height':720,'max_payload_bytes':2764800,'max_json_bytes':262144,'fps_limit':9},deadline)
                    start=read_json(sock,deadline)
                    write_json(sock,{'protocol':'rvp-live','version':1,'type':'ready','session_id':'session-one','source_stream_id':start['source_stream_id'],'width':2,'height':2,'fps_limit':9},deadline)
                    header=unpack_header(recv_exact(sock,48,deadline));self.payload=recv_exact(sock,header['payload_bytes'],deadline)
                    write_json(sock,{'protocol':'rvp-live','version':1,'type':'result','session_id':'session-one','source_stream_id':start['source_stream_id'],'frame_id':header['frame_id']+(1 if self.wrong_id else 0),'source_time':{'clock':'pc_monotonic','kind':'read_completed','us':header['source_read_completed_us']},'kit_time':{'clock':'kit_monotonic','receive_ms':10,'infer_start_ms':11,'infer_end_ms':12},'processing_ms':1,'result':{'image_width':2,'image_height':2,'coordinate_space':'image_normalized','coordinate_format':'center_xy','mode':'tracking','tracker_status':'ready','objects':[{'track_id':4,'class_name':'person','center':[.5,.25],'detection_confidence':.9,'tracking_score':None,'status':'tracking','source':'bytetrack_reid'}]}},deadline)
                    if self.model_failure:
                        header=unpack_header(recv_exact(sock,48,deadline))
                        recv_exact(sock,header['payload_bytes'],deadline)
                        write_json(sock,{'protocol':'rvp-live','version':1,'type':'error',
                                         'code':'model_failure','message':'RKNN output sync failed'},deadline)
        except Exception as error:self.error=error
    def finish(self):
        self.worker.join(3)
        if self.worker.is_alive():raise AssertionError('loopback peer did not exit')
        if self.error:raise self.error

class ClientTests(unittest.TestCase):
    def _exercise_worker_output(self,case):
        peer=Peer()
        state=RunState();results=LatestSlot();stop=threading.Event()
        args=SimpleNamespace(host='127.0.0.1',port=peer.port,fps=9,once=case=='normal',
                             no_reconnect=False,headless=True,json=False)
        rgb=bytes(12);image=SimpleNamespace(shape=(2,2,3))
        def sample(_,sequence):
            return FrameSample(sequence,time.perf_counter_ns()//1000,image)
        reader,writer=os.pipe()
        try:
            if case!='normal':
                os.set_blocking(writer,False)
                while True:
                    try:
                        if not os.write(writer,b'x'*4096):break
                    except BlockingIOError:
                        break
                os.set_blocking(writer,True)
            worker=threading.Thread(target=network_worker,args=(args,None,results,state,stop),daemon=True)
            with os.fdopen(os.dup(writer),'w',encoding='utf-8') as output:
                with redirect_stdout(output), patch('camera_sender.read_image',side_effect=sample), patch('camera_sender.rgb_bytes',return_value=rgb):
                    worker.start()
                    try:
                        peer.finish()
                        self.assertIsNotNone(results.get(0,1),'worker did not receive the loopback reply')
                        if case=='cancel':
                            self.assertTrue(worker.is_alive())
                            stop.set()
                            worker.join(.5)
                        else:
                            worker.join(1.7)
                        self.assertFalse(worker.is_alive(),'the network worker stayed blocked in stdout')
                    finally:
                        stop.set()
                        if worker.is_alive():
                            # Release the old implementation's blocking write before closing the stream.
                            os.read(reader,4096)
                            worker.join(2)
            self.assertEqual(state.errors,0,'JSON output failure must not reconnect')
            if case=='timeout':
                self.assertRegex(state.fatal,r'stdout.*deadline')
            else:
                self.assertIsNone(state.fatal)
            if case=='normal':
                os.close(writer);writer=None
                with os.fdopen(os.dup(reader),'r',encoding='utf-8') as incoming:
                    lines=incoming.readlines()
                self.assertEqual(len(lines),1)
                self.assertEqual(json.loads(lines[0])['type'],'result')
                self.assertTrue(lines[0].endswith('\n'))
        finally:
            if writer is not None:os.close(writer)
            os.close(reader)

    def test_worker_completes_one_json_line_on_a_drained_pipe(self):
        self._exercise_worker_output('normal')

    def test_worker_cancels_while_stdout_pipe_is_full(self):
        self._exercise_worker_output('cancel')

    def test_worker_fails_without_reconnect_when_stdout_pipe_stays_full(self):
        self._exercise_worker_output('timeout')

    def test_worker_stops_after_model_failure_following_a_good_frame(self):
        peer=Peer(model_failure=True)
        state=RunState();results=LatestSlot();stop=threading.Event()
        args=SimpleNamespace(host='127.0.0.1',port=peer.port,fps=9,once=False,
                             no_reconnect=False,headless=False,json=False)
        image=SimpleNamespace(shape=(2,2,3))
        def sample(_,sequence):
            return FrameSample(sequence,time.perf_counter_ns()//1000-700000,image)
        worker=threading.Thread(target=network_worker,args=(args,None,results,state,stop))
        with patch('camera_sender.read_image',side_effect=sample), patch('camera_sender.rgb_bytes',return_value=bytes(12)):
            worker.start()
            try:
                peer.finish()
                self.assertTrue(stop.wait(.35),'model failure caused a reconnect')
            finally:
                stop.set();worker.join(2)
        self.assertFalse(worker.is_alive())
        self.assertEqual(state.count,1)
        self.assertEqual(state.errors,0)
        self.assertEqual(state.fatal,'model_failure: RKNN output sync failed')
        summary=state.summary(0,{})
        self.assertGreaterEqual(summary['read_to_result_ms_p50'],700)
        self.assertLess(summary['rtt_ms_p50'],summary['read_to_result_ms_p50']-600)

    def test_worker_cancels_cleanly_while_waiting_on_capture(self):
        entered=threading.Event();stop=threading.Event();state=RunState()
        class ObservedSlot(LatestSlot):
            def get(self,*args):
                entered.set()
                return super().get(*args)
        capture=SimpleNamespace(frames=ObservedSlot())
        worker=threading.Thread(target=network_worker,args=(None,capture,LatestSlot(),state,stop))
        worker.start()
        try:
            self.assertTrue(entered.wait(1))
        finally:
            stop.set();capture.frames.close();worker.join(1)
        self.assertFalse(worker.is_alive())
        self.assertIsNone(state.fatal)

    def test_stop_interrupts_an_in_progress_numeric_connect(self):
        entered=threading.Event();stop=threading.Event();outcome=[]
        def pending(*_):
            entered.set();stop.wait(.1)
            return [],[],[]
        def run():
            try:
                LiveConnection('127.0.0.1',8900,2,2,'pc-test',stop.is_set)
            except Exception as error:
                outcome.append(error)
        worker=threading.Thread(target=run)
        with patch.object(socket.socket,'connect_ex',return_value=10035), patch('select.select',side_effect=pending):
            worker.start()
            try:
                self.assertTrue(entered.wait(1))
            finally:
                stop.set();worker.join(1)
        self.assertFalse(worker.is_alive())
        self.assertEqual(len(outcome),1)
        self.assertIsInstance(outcome[0],InterruptedError)

    def test_cli_rejects_incompatible_rate_and_dns_name(self):
        with self.assertRaises(SystemExit):
            arguments(['--host','127.0.0.1','--camera','0','--fps','.1'])
        with self.assertRaises(SystemExit):
            arguments(['--host','localhost','--camera','0'])
        self.assertEqual(arguments(['--host','127.0.0.1','--camera','0','--fps','1']).fps,1)

    def test_exact_rgb_payload_and_result_correspondence(self):
        peer=Peer();pixels=bytes([255,0,0,0,255,0,0,0,255,255,255,255])
        with LiveConnection('127.0.0.1',peer.port,2,2,'pc-test') as client:
            result=client.request_frame(7,123456,pixels)
            self.assertEqual(result['frame_id'],7)
            self.assertEqual(result['result']['objects'][0]['track_id'],4)
        peer.finish();self.assertEqual(peer.payload,pixels)

    def test_result_for_a_different_frame_must_not_reach_preview(self):
        peer=Peer(wrong_id=True)
        with LiveConnection('127.0.0.1',peer.port,2,2,'pc-test') as client:
            with self.assertRaises(ProtocolError):client.request_frame(7,123456,bytes(12))
        peer.finish()

    def test_latest_slot_overwrites_instead_of_queueing(self):
        slot=LatestSlot();slot.put('old');slot.put('middle');slot.put('new')
        generation,value=slot.get(0,.1)
        self.assertEqual(value,'new');self.assertEqual(slot.dropped,2)
        self.assertIsNone(slot.get(generation,.01))
        slot.close();self.assertIsNone(slot.get(generation,.01))

if __name__=='__main__':unittest.main()
