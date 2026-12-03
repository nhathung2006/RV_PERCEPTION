"""Draw selected-person state on an original BGR image or a blank replay canvas."""
from __future__ import annotations

import argparse
import json
from dataclasses import asdict
from pathlib import Path
from typing import Iterator

import cv2
import numpy as np

from . import Config, TargetState, TargetStateEstimator
from .geometry import Box, Geometry, Point

FIXTURE = Path(__file__).resolve().parents[1] / "tests/fixtures/tracking_detections.jsonl"


def _pixel(point: Point) -> tuple[int, int]:
    return round(point[0]), round(point[1])


def draw_state(state: TargetState, bbox: Box | None, geom: Geometry,
               frame: np.ndarray | None = None) -> np.ndarray:
    """Draw rectified geometry. The optional frame is an original BGR image."""
    w, h = geom.size
    if frame is None:
        image = np.zeros((h, w, 3), dtype=np.uint8)
    else:
        if frame.shape != (h, w, 3):
            raise ValueError("frame must match the estimator geometry")
        image = frame.copy()
    if bbox is not None:
        cv2.rectangle(image, _pixel(bbox[:2]), _pixel(bbox[2:]), (190, 120, 40), 2)
    if geom.distortion is not None:
        image = cv2.undistort(image, geom.matrix, geom.distortion, None, geom.matrix)
    cv2.line(image, (round(geom.cx), 0), (round(geom.cx), h-1), (130, 130, 130), 1)
    cv2.rectangle(image, _pixel(state.box[:2]), _pixel(state.box[2:]), (70, 200, 70), 2)
    if state.p_raw is not None:
        cv2.circle(image, _pixel(state.p_raw), 6, (0, 180, 255), 2)
        cv2.drawMarker(image, _pixel(state.p_smoothed), (255, 235, 80), cv2.MARKER_CROSS, 9, 1)
    distance = "--" if state.distance_m is None else f"{state.distance_m:.2f} m"
    heading = "--" if state.heading_error_px is None else (
        f"{state.heading_error_px:+.1f} px / {state.heading_error_deg:+.1f} deg")
    flags = ", ".join(key for key, active in asdict(state.flags).items() if active)
    lines = (f"{state.zone or 'LOST'}   d: {distance}", f"heading: {heading}",
             f"flags: {flags or '-'}", "o raw foot   + EMA foot")
    for index, line in enumerate(lines):
        origin = (6, 18 + index*18)
        cv2.putText(image, line, origin, cv2.FONT_HERSHEY_SIMPLEX, .45, (0, 0, 0), 3, cv2.LINE_AA)
        cv2.putText(image, line, origin, cv2.FONT_HERSHEY_SIMPLEX, .45, (240, 240, 240), 1, cv2.LINE_AA)
    return image


def replay(path: Path, estimator: TargetStateEstimator, output: Path | None = None,
           show: bool = False) -> Iterator[TargetState]:
    """Use a synthetic ID for the single detection and capture time as virtual now."""
    if output is not None:
        output.mkdir(parents=True, exist_ok=True)
    try:
        with path.open(encoding="utf-8") as stream:
            for line in stream:
                if not line.strip():
                    continue
                frame = json.loads(line)
                size = (frame["image_width"], frame["image_height"])
                timestamp = frame["capture_monotonic_ms"] / 1000
                detections = frame["detections"]
                if len(detections) > 1:
                    raise ValueError("single-target replay requires at most one detection per frame")
                bbox = tuple(detections[0]["bbox_xyxy"]) if detections else None
                state = estimator.update(bbox, size, timestamp, 1 if detections else None, now=timestamp)
                if output is not None or show:
                    image = draw_state(state, bbox, estimator.geometry(size))
                    if output is not None:
                        name = output / f"frame_{frame['frame_id']:06d}.png"
                        if not cv2.imwrite(str(name), image):
                            raise OSError(f"could not write {name}")
                    if show:
                        cv2.imshow("Target state", image)
                        if cv2.waitKey(150) & 0xff in (27, ord("q")):
                            break
                yield state
    finally:
        if show:
            cv2.destroyAllWindows()


def main() -> None:
    """Run with python -m target_state.replay [fixture] [--save-dir DIR] [--show]."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path, nargs="?", default=FIXTURE)
    parser.add_argument("--save-dir", type=Path)
    parser.add_argument("--show", action="store_true")
    parser.add_argument("--calibration", type=Path)
    args = parser.parse_args()
    default = Config()
    print("Default stop box (640x480):", TargetStateEstimator(default).geometry(default.fallback_size).box)
    estimator = TargetStateEstimator(Config(calibration_file=args.calibration))
    for state in replay(args.fixture, estimator, args.save_dir, args.show or args.save_dir is None):
        print(json.dumps(asdict(state), allow_nan=False))


if __name__ == "__main__":
    main()
