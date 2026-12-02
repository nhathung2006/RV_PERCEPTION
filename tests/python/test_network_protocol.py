import pathlib
import socket
import struct
import sys
import threading
import time
import unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[2]/'tools'))
from network_protocol import pack_header,unpack_header,recv_exact,send_exact,read_json,ProtocolError

class ProtocolTests(unittest.TestCase):
    def test_header_matches_independent_big_endian_fixture(self):
        expected=bytes.fromhex('52565046 0001 0030 0001 0001 00000000 0000000000000007 000000000001e240 00000280 000001e0 000e1000 00000000')
        self.assertEqual(pack_header(7,123456,640,480),expected)
        self.assertEqual(unpack_header(expected)['payload_bytes'],921600)

    def test_malformed_geometry_and_flags_are_rejected(self):
        for dimensions in [(0,480),(640,721),(2**32-1,480)]:
            with self.assertRaises(ProtocolError):pack_header(7,123456,*dimensions)
        with self.assertRaises(ProtocolError):pack_header(True,123456,640,480)
        raw=bytearray(pack_header(7,123456,640,480));raw[15]=1
        with self.assertRaises(ProtocolError):unpack_header(raw)
        with self.assertRaises(ProtocolError):unpack_header(bytes(47))

    def test_fragmented_read_and_truncated_body(self):
        a,b=socket.socketpair()
        with a,b:
            def send():
                b.sendall(b'abc');time.sleep(.02);b.sendall(b'def');b.shutdown(socket.SHUT_WR)
            worker=threading.Thread(target=send);worker.start()
            self.assertEqual(recv_exact(a,6,time.monotonic()+1),b'abcdef')
            with self.assertRaises(ConnectionError):recv_exact(a,1,time.monotonic()+1)
            worker.join(1)

    def test_deadline_covers_entire_read_and_blocked_write(self):
        a,b=socket.socketpair()
        with a,b:
            b.sendall(b'a')
            with self.assertRaises(TimeoutError):recv_exact(a,2,time.monotonic()+.08)
            a.setsockopt(socket.SOL_SOCKET,socket.SO_SNDBUF,4096)
            with self.assertRaises(TimeoutError):send_exact(a,bytes(1000000),time.monotonic()+.08)

    def test_json_length_utf8_and_nonfinite_values_are_rejected(self):
        for data in [struct.pack('!I',262145),struct.pack('!I',0),struct.pack('!I',1)+b'\xff',struct.pack('!I',9)+b'{"x":NaN}']:
            a,b=socket.socketpair()
            with a,b:
                b.sendall(data)
                with self.assertRaises(ProtocolError):read_json(a,time.monotonic()+1)

if __name__=='__main__':unittest.main()
