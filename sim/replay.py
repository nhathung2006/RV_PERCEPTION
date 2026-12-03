"""Replay a simulator recording with its actual target/track IDs and optional truth sidecar."""
import argparse
import json
import math
from pathlib import Path
from typing import Iterator

from .bridge import Session


def replay_session(path: Path, truth_path: Path | None = None) -> Iterator[dict]:
    """Yield real-estimator responses. Optional sidecar restores config, epochs and latency."""
    truth = {}
    if truth_path is not None:
        with truth_path.open(encoding="utf-8") as stream:
            truth = {row["frame_id"]: row for line in stream if line.strip()
                     for row in [json.loads(line)]}
    session = Session()
    previous_epoch = None
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            if not line.strip():
                continue
            frame = json.loads(line)
            metadata = truth.get(frame["frame_id"], {})
            values = metadata.get("estimator_assumed", {})
            camera = {key: values.get(key, getattr(session.config, key))
                      for key in ("horizontal_fov_deg", "pitch_deg", "camera_height_m")}
            if any(getattr(session.config, key) != value for key, value in camera.items()):
                session.configure(camera)
            epoch = metadata.get("epoch")
            if epoch != previous_epoch:
                session.estimator.reset()
                previous_epoch = epoch
            detections = frame["detections"]
            if len(detections) > 1:
                raise ValueError("simulator replay expects a selected target, at most one detection")
            detection = detections[0] if detections else {}
            latency = metadata.get("latency_ms", 0)
            delay = math.ceil(latency * 30 / 1000) * 1000 / 30
            yield session.process(dict(
                frame_id=frame["frame_id"], epoch=epoch, image_width=frame["image_width"],
                image_height=frame["image_height"], capture_monotonic_ms=frame["capture_monotonic_ms"],
                now_ms=frame["capture_monotonic_ms"] + delay, bbox=detection.get("bbox_xyxy"),
                track_id=detection.get("track_id", frame.get("target_id", 1)) if detections else None,
                target_id=frame.get("target_id"), truth=metadata.get("target_truth")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--truth", type=Path)
    args = parser.parse_args()
    for result in replay_session(args.session, args.truth):
        print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main()
