"""Contracts for original-frame foot measurements and offline replay."""
import math
from pathlib import Path

import cv2
import numpy as np
import pytest

from target_state import Config, TargetStateEstimator
from target_state.geometry import letterbox_to_original
from target_state.replay import replay
from target_state.replay import draw_state


SIZE = (640, 480)
FIXTURE = Path(__file__).resolve().parents[1] / "fixtures/tracking_detections.jsonl"


def observe(est, x, y, track=1):
    return est.update((x - 10, 20, x + 10, y), SIZE, 1., track, now=1.)


def test_default_box_and_metadata():
    est = TargetStateEstimator(Config())
    box = est.geometry(SIZE).box
    print("Default stop box:", box)
    assert box == pytest.approx((160, 325.78028, 480, 411.56055))
    assert est.geometry((576, 324)).box[2] == 432
    assert est.update(None, None, 0, now=0).box == box


@pytest.mark.parametrize("pitch", [-8, 0, 12])
def test_ground_round_trip(pitch):
    geom = TargetStateEstimator(Config(pitch_deg=pitch)).geometry(SIZE)
    angle = math.radians(pitch)
    for d in (1, 1.5, 2):
        z_camera = d * math.cos(angle) + .25 * math.sin(angle)
        u = geom.cx + geom.fx * .4 / z_camera
        v = geom.row(d)
        assert geom.ground((u, v)) == pytest.approx((d, .4))
    horizon = geom.cy - geom.fy * math.tan(angle)
    assert geom.ground((geom.cx, horizon)) is None
    assert geom.ground((geom.cx, horizon - 1)) is None


@pytest.mark.parametrize("size, box, expected", [
    (SIZE, (80, 100, 120, 180), (160, 120, 240, 280)),
    ((576, 324), (0, 70, 320, 250), (0, 0, 576, 324)),
    ((642, 358), (0, 71, 320, 249), (0, 0, 642, 358)),
    (SIZE, (10, 0, 50, 30), None),
])
def test_letterbox(size, box, expected):
    result = letterbox_to_original(box, size)
    assert result == (None if expected is None else pytest.approx(expected))


@pytest.mark.parametrize("suffix", ["npz", "yaml"])
def test_calibrated_pixels_and_resolution(tmp_path, suffix):
    path = tmp_path / ("camera." + suffix)
    k = np.array([[600., 0, 310], [0, 610, 230], [0, 0, 1]])
    dist = np.array([.15, -.02, .001, 0, 0])
    if suffix == "npz":
        np.savez(path, mtx=k, dist=dist, image_width=640, image_height=480)
    else:
        fs = cv2.FileStorage(str(path), cv2.FILE_STORAGE_WRITE)
        try:
            fs.write("camera_matrix", k)
            fs.write("distortion_coefficients", dist)
            fs.write("image_width", 640)
            fs.write("image_height", 480)
        finally:
            fs.release()
    est = TargetStateEstimator(Config(calibration_file=path))
    uv, _ = cv2.projectPoints(np.array([[.3, .25, 1.5]]), np.zeros(3), np.zeros(3), k, dist)
    u, v = uv.ravel()
    state = observe(est, u, v)
    assert state.p_raw == pytest.approx((430, 230 + 610 / 6))
    assert state.distance_m == pytest.approx(1.5)
    assert state.heading_error_deg == pytest.approx(math.degrees(math.atan(.2)))
    assert est.geometry((320, 240)).cx == 155
    with pytest.raises(ValueError, match="aspect"):
        est.geometry((576, 324))


@pytest.mark.parametrize("edge,outside", [(0, "OUTSIDE_LATERAL"), (1, "FAR"),
                                         (2, "OUTSIDE_LATERAL"), (3, "TOO_NEAR")])
def test_hysteresis_and_strict_foot_containment(edge, outside):
    est = TargetStateEstimator(Config(ema_alpha=1))
    boundary = est.geometry(SIZE).box[edge]
    def sample(inward):
        value = boundary + (inward if edge < 2 else -inward)
        return observe(est, value, 370) if edge in (0, 2) else observe(est, 320, value)
    assert sample(20).zone == "IN_BOX"
    assert sample(-1).zone == outside
    for offset in (1, -1, 1, -1):
        assert sample(offset).zone == outside
    assert sample(10).zone == "IN_BOX"


def test_foot_signs_smoothing_and_identity():
    est = TargetStateEstimator(Config(ema_alpha=.5, lost_reset_frames=1))
    assert observe(est, 320, 360).zone == "IN_BOX"
    state = observe(est, 360, 380)
    assert state.p_raw == (360, 380)
    assert state.p_smoothed == (340, 370)
    assert state.heading_error_px == 20
    assert state.heading_error_norm == pytest.approx(20 / 320)
    assert state.range_error_px == 0
    assert observe(est, 220, 340, track=2).p_smoothed == (220, 340)
    lost = est.update(None, SIZE, 1., 2, now=1.)
    assert lost.flags.target_lost and lost.zone is None and lost.heading_error_px is None
    assert observe(est, 240, 360, track=2).p_smoothed == (230, 350)
    for _ in range(2):
        est.update(None, SIZE, 1., 2, now=1.)
    assert observe(est, 350, 390, track=2).p_smoothed == (350, 390)
    assert observe(est, 330, 370, track=None).flags.target_lost
    est.reset()
    assert observe(est, 100, 360).zone == "OUTSIDE_LATERAL"
    est.reset()
    assert observe(est, 320, 300).range_error_px < 0
    est.reset()
    assert observe(est, 320, 430).range_error_px > 0


def test_border_flags_time_and_forced_near():
    est = TargetStateEstimator(Config())
    observe(est, 320, 360)
    state = est.update((1, 20, 100, 479), SIZE, 0., 1, now=.301)
    assert state.flags.bottom_clipped and state.flags.left_clipped and state.flags.stale
    assert not state.flags.right_clipped
    assert state.distance_m is None and state.zone == "TOO_NEAR"
    assert state.heading_error_px < 0
    state = est.update((500, 100, 639, 340), SIZE, 0., 2, now=.3)
    assert state.flags.right_clipped and not state.flags.stale
    assert state.heading_error_px > 0


def test_real_fixture_headless(tmp_path):
    states = list(replay(FIXTURE, TargetStateEstimator(Config()), tmp_path))
    assert len(states) == 6
    assert states[0].p_raw == (75, 180)
    assert states[2].flags.target_lost
    assert all(not state.flags.stale for state in states)
    images = sorted(tmp_path.glob("*.png"))
    assert len(images) == 6
    assert all(cv2.imread(str(path)).shape == (324, 576, 3) for path in images)


def test_raw_foot_departure_and_size_reset():
    est = TargetStateEstimator(Config(ema_alpha=.1))
    observe(est, 320, 370)
    state = observe(est, 500, 370)
    assert state.p_smoothed[0] < state.box[2]
    assert state.zone == "OUTSIDE_LATERAL"
    state = est.update((100, 20, 120, 170), (320, 240), 2, 1, now=2)
    assert state.p_smoothed == (110, 170)


@pytest.mark.parametrize("kwargs", [
    {"lost_reset_frames": 1.5},
    {"lost_reset_frames": float("nan")},
    {"exit_margin_px": 0},
    {"fallback_size": (0, 480)},
    {"camera_height_m": -1},
])
def test_invalid_config(kwargs):
    with pytest.raises(ValueError):
        Config(**kwargs)


def test_invalid_inputs_and_unusable_ray():
    est = TargetStateEstimator(Config())
    with pytest.raises(ValueError):
        est.update((0, 0, float("nan"), 100), SIZE, 0, 1, now=0)
    with pytest.raises(ValueError):
        est.update(None, SIZE, float("inf"), now=0)
    state = observe(est, 320, 200)
    assert state.distance_m is None and state.zone == "FAR"
    state = est.update((20, 10, 10, 20), SIZE, 0, 1, now=0)
    assert state.flags.target_lost


def test_calibration_requires_valid_matrix_and_complete_size(tmp_path):
    path = tmp_path / "bad.npz"
    np.savez(path, K=np.array([[600., 3, 320], [0, 600, 240], [0, 0, 1]]),
             dist=np.zeros(5))
    with pytest.raises(ValueError, match="matrix"):
        TargetStateEstimator(Config(calibration_file=path))
    np.savez(path, fx=600, fy=600, cx=320, cy=240, dist=np.zeros(5), image_width=640)
    with pytest.raises(ValueError, match="both"):
        TargetStateEstimator(Config(calibration_file=path))
    np.savez(path, fx=600, fy=600, cx=320, cy=240, dist=np.zeros(5),
             image_width=640.9, image_height=480)
    with pytest.raises(ValueError, match="integer"):
        TargetStateEstimator(Config(calibration_file=path))


def test_scalar_intrinsics_and_real_frame_visualization(tmp_path):
    path = tmp_path / "camera.npz"
    np.savez(path, fx=600, fy=600, cx=320, cy=240, dist=np.zeros(5))
    est = TargetStateEstimator(Config(calibration_file=path))
    bbox = (300, 20, 340, 340)
    state = est.update(bbox, SIZE, 0, 1, now=0)
    assert state.distance_m == pytest.approx(1.5)
    image = np.zeros((480, 640, 3), dtype=np.uint8)
    result = draw_state(state, bbox, est.geometry(SIZE), image)
    assert result.shape == image.shape and result.any() and not image.any()
    assert result[340, 320].any()


def test_multi_person_replay_requires_target_selection(tmp_path):
    path = tmp_path / "multiple.jsonl"
    path.write_text('{"image_width":640,"image_height":480,"capture_monotonic_ms":0,'
                    '"detections":[{},{}]}', encoding="utf-8")
    with pytest.raises(ValueError, match="at most one"):
        list(replay(path, TargetStateEstimator(Config())))
