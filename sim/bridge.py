"""Adapt simulator messages to the existing Python estimator without duplicating it."""
from dataclasses import asdict, replace

from target_state import Config, TargetStateEstimator
from target_state.geometry import letterbox_to_original


def defaults() -> dict:
    """Export the estimator's own defaults for browser bootstrap."""
    result = asdict(Config())
    result["fallback_size"] = list(result["fallback_size"])
    return result


class Session:
    """Independent estimator state for one browser connection."""

    def __init__(self):
        self.config = Config()
        self.estimator = TargetStateEstimator(self.config)

    def configure(self, values: dict) -> dict:
        allowed = {"horizontal_fov_deg", "pitch_deg", "camera_height_m"}
        if set(values) - allowed:
            raise ValueError("unknown estimator camera parameter")
        config = replace(self.config, **values)
        estimator = TargetStateEstimator(config)
        estimator.geometry(config.fallback_size)
        self.config, self.estimator = config, estimator
        return dict(type="configured", config=asdict(config))

    def process(self, message: dict) -> dict:
        size = (message["image_width"], message["image_height"])
        if size != self.config.fallback_size:
            raise ValueError("simulator image size must match Config.fallback_size")
        bbox = message.get("bbox")
        space = message.get("coordinate_space", "original")
        if space not in ("original", "letterbox_320"):
            raise ValueError("unknown bbox coordinate space")
        if bbox is not None and space == "letterbox_320":
            bbox = letterbox_to_original(bbox, size)
        result = self.estimator.update(
            bbox, size, message["capture_monotonic_ms"] / 1000,
            track_id=message.get("track_id"), now=message["now_ms"] / 1000,
        )
        state = asdict(result)
        original_zone = state["zone"]
        ground = None
        if result.distance_m is not None:
            ground = self.estimator.geometry(size).ground(result.p_smoothed)
        side = None
        if original_zone == "OUTSIDE_LATERAL":
            state["zone"] = "OFF_CENTER"
            side = "L" if state["heading_error_px"] < 0 else "R"
        return dict(type="state", frame_id=message["frame_id"],
                    epoch=message.get("epoch"), target_id=message.get("target_id"),
                    track_id=message.get("track_id"), state=state,
                    estimator_zone=original_zone, side=side,
                    estimated_lateral_m=None if ground is None else ground[1],
                    truth=message.get("truth"),
                    capture_monotonic_ms=message["capture_monotonic_ms"],
                    age_ms=message["now_ms"] - message["capture_monotonic_ms"])
