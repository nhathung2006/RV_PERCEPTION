import pathlib
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[2]/'tools'))
import numpy as np
from live_camera import fit_frame,rgb_bytes,render_preview

class PixelTests(unittest.TestCase):
    def test_actual_640x480_frame_is_not_letterboxed_or_stretched_on_pc(self):
        image=np.zeros((480,640,3),dtype=np.uint8)
        self.assertIs(fit_frame(image,640,480),image)
        self.assertEqual(len(rgb_bytes(image)),921600)
        wide=fit_frame(np.zeros((720,1280,3),dtype=np.uint8),640,480)
        self.assertEqual(wide.shape,(360,640,3))
    def test_bgr_capture_converts_to_rgb_wire_bytes(self):
        pixels=np.array([[[0,0,255],[0,255,0]],[[255,0,0],[255,255,255]]],dtype=np.uint8)
        self.assertEqual(rgb_bytes(pixels),bytes([255,0,0,0,255,0,0,0,255,255,255,255]))
    def test_preview_marker_uses_original_frame_and_lost_has_no_marker(self):
        image=np.zeros((480,640,3),dtype=np.uint8)
        result={'result':{'objects':[{'center':[.5,.5],'track_id':1,'detection_confidence':.9,'status':'tracking'}]}}
        rendered=render_preview(image,result,'Live',5,100,0)
        self.assertEqual(rendered[240,320].tolist(),[0,255,0])
        result['result']['objects'][0]['center']=None;result['result']['objects'][0]['status']='lost'
        lost=render_preview(image,result,'Live',5,100,0)
        self.assertEqual(lost[240,320].tolist(),[0,0,0])

    def test_preview_preserves_near_edge_center_and_lists_lost_id_below_image(self):
        import cv2
        image=np.zeros((480,640,3),dtype=np.uint8)
        result={'result':{'objects':[{'center':[.5,.04],'track_id':1,'status':'tracking'},
                                     {'center':None,'track_id':9,'status':'lost'}]}}
        with patch.object(cv2,'putText',wraps=cv2.putText) as text:
            rendered=render_preview(image,result,'Live',5,20,0,read_to_result_ms=735)
        self.assertEqual(rendered[19,320].tolist(),[0,255,0])
        labels=[(call.args[1],call.args[2]) for call in text.call_args_list]
        self.assertTrue(any('Lost IDs: 9' in label and point[1]>=480 for label,point in labels))
        self.assertTrue(any('RTT 20 ms' in label and 'read-to-result 735 ms' in label for label,_ in labels))

if __name__=='__main__':unittest.main()
