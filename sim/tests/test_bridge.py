"""The simulator must delegate geometry/state to the existing Python estimator."""
import json
import subprocess
from pathlib import Path

import pytest

from sim.bridge import Session, defaults
from target_state import Config
from target_state.replay import replay
from target_state import TargetStateEstimator
from sim.replay import replay_session


def packet(bbox=(300, 0, 340, 370), track_id=1, **extra):
    return dict(type="frame", frame_id=1, capture_monotonic_ms=1000,
                image_width=640, image_height=480, bbox=bbox,
                track_id=track_id, target_id=track_id, now_ms=1000, **extra)


def test_defaults_from_real_config():
    assert defaults()["horizontal_fov_deg"] == Config().horizontal_fov_deg
    assert defaults()["fallback_size"] == list(Config().fallback_size)


def test_off_center_adapter_keeps_original_result():
    session = Session()
    result = session.process(packet((490, 0, 530, 370)))
    assert result["state"]["zone"] == "OFF_CENTER"
    assert result["estimator_zone"] == "OUTSIDE_LATERAL"
    assert result["side"] == "R"
    assert result["state"]["heading_error_px"] > 0


def test_id_change_and_missing_and_stale():
    session = Session()
    session.process(packet())
    result = session.process(packet((100, 0, 140, 370), track_id=2))
    assert result["state"]["p_smoothed"] == (120, 370)
    message = packet(bbox=None, track_id=None)
    message["now_ms"] = 1500
    result = session.process(message)
    assert result["state"]["flags"]["target_lost"]
    assert result["state"]["flags"]["stale"]
    assert result["estimated_lateral_m"] is None


def test_letterbox_adapter_and_config():
    session = Session()
    message = packet((150, 40, 170, 225), coordinate_space="letterbox_320")
    assert session.process(message)["state"]["p_raw"] == (320, 370)
    response = session.configure({"pitch_deg": 5})
    assert response["config"]["pitch_deg"] == 5
    with pytest.raises(ValueError):
        session.configure({"camera_height_m": -1})
    assert session.config.pitch_deg == 5


def test_recorded_selected_target_is_readable_by_existing_replay(tmp_path):
    record = dict(frame_id=1, capture_monotonic_ms=0, image_width=640,
                  image_height=480, target_id=4,
                  detections=[dict(bbox_xyxy=[300, 0, 340, 370],
                                   confidence=1., track_id=4)])
    path = tmp_path / "session.jsonl"
    path.write_text(json.dumps(record) + "\n", encoding="utf-8")
    states = list(replay(path, TargetStateEstimator(Config())))
    assert len(states) == 1 and states[0].zone == "IN_BOX"


def test_actual_three_person_at_1_5_m_beyond_side_edge():
    script = Path(__file__).resolve().parents[1] / "measure.mjs"
    measurements = json.loads(subprocess.check_output(["node", str(script)], text=True))
    person = measurements["lateral"]
    assert person["root_forward"] == 1.5
    assert person["root_lateral"] == .55
    result = Session().process(packet(person["bbox"]))
    assert result["state"]["zone"] == "OFF_CENTER"
    assert result["side"] == "R"
    assert result["state"]["range_error_px"] == 0
    assert result["estimated_lateral_m"] > 0


def test_sim_replay_preserves_id_changes_and_sidecar_latency(tmp_path):
    rows = [
        dict(frame_id=1,capture_monotonic_ms=0,image_width=640,image_height=480,
             target_id=1,detections=[dict(bbox_xyxy=[300,0,340,370],confidence=1,track_id=1)]),
        dict(frame_id=2,capture_monotonic_ms=33.333,image_width=640,image_height=480,
             target_id=2,detections=[dict(bbox_xyxy=[480,0,520,370],confidence=1,track_id=2)]),
    ]
    path = tmp_path / "recording.jsonl"
    path.write_text("".join(json.dumps(row)+"\n" for row in rows),encoding="utf-8")
    truth = tmp_path / "recording.truth.jsonl"
    truth.write_text(json.dumps(dict(frame_id=2,latency_ms=500,epoch=0))+"\n",encoding="utf-8")
    states = list(replay_session(path,truth))
    assert states[1]["state"]["p_smoothed"] == (500,370)
    assert states[1]["state"]["zone"] == "OFF_CENTER"
    assert states[1]["state"]["flags"]["stale"]
