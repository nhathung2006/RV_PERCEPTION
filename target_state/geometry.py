"""Original-image coordinates and pitch-only pinhole ground-plane geometry."""
from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

import cv2
import numpy as np

Point = tuple[float, float]
Box = tuple[float, float, float, float]
Size = tuple[int, int]


@dataclass(frozen=True)
class Config:
    """All estimator settings. Pixel margins refer to the current image size."""

    camera: str = "Logitech C270 HD"
    fallback_size: Size = (640, 480)
    horizontal_fov_deg: float = 50.
    pitch_deg: float = 0.
    camera_height_m: float = .25
    d_near: float = 1.
    d_far: float = 2.
    box_width_fraction: float = .5
    ema_alpha: float = .5
    entry_margin_px: float = 2.
    exit_margin_px: float = 5.
    border_margin_px: float = 2.
    stale_threshold_s: float = .3
    lost_reset_frames: int = 3
    calibration_file: Path | str | None = None

    def __post_init__(self) -> None:
        values = (self.horizontal_fov_deg, self.pitch_deg, self.camera_height_m,
                  self.d_near, self.d_far, self.box_width_fraction, self.ema_alpha,
                  self.entry_margin_px, self.exit_margin_px, self.border_margin_px,
                  self.stale_threshold_s)
        if not all(map(math.isfinite, values)):
            raise ValueError("estimator settings must be finite")
        if not 0 < self.horizontal_fov_deg < 180 or not -90 < self.pitch_deg < 90:
            raise ValueError("invalid camera angles")
        if not 0 < self.d_near < self.d_far or self.camera_height_m <= 0:
            raise ValueError("invalid camera height or stop distances")
        if not 0 < self.ema_alpha <= 1 or not 0 < self.box_width_fraction <= 1:
            raise ValueError("alpha and box width fraction must be in (0, 1]")
        if not 0 <= self.entry_margin_px < self.exit_margin_px:
            raise ValueError("exit margin must exceed nonnegative entry margin")
        if min(self.border_margin_px, self.stale_threshold_s, self.lost_reset_frames) < 0:
            raise ValueError("border, time and missing-frame thresholds must be nonnegative")
        if not isinstance(self.lost_reset_frames, int):
            raise ValueError("lost reset threshold must be an integer frame count")
        validate_size(self.fallback_size)


def validate_size(size: Size) -> None:
    if len(size) != 2 or any(not isinstance(n, (int, np.integer)) or n <= 0 for n in size):
        raise ValueError("frame size must contain positive integer width and height")


def clip_box(box: Box, size: Size) -> Box | None:
    """Clip continuous xyxy edges to [0,W] x [0,H], as in the C++ pipeline."""
    x1, y1, x2, y2 = box
    if not all(map(math.isfinite, box)):
        raise ValueError("nonfinite bbox")
    x1, y1 = max(0., x1), max(0., y1)
    x2, y2 = min(size[0], x2), min(size[1], y2)
    return (x1, y1, x2, y2) if x1 < x2 and y1 < y2 else None


def letterbox_to_original(box: Box, size: Size, model_size: Size = (320, 320)) -> Box | None:
    """Undo C++ rounded resize and integer padding. Use only on model-space boxes."""
    validate_size(size)
    validate_size(model_size)
    w, h = size
    tw, th = model_size
    scale = min(tw / w, th / h)
    rw, rh = max(1, math.floor(w * scale + .5)), max(1, math.floor(h * scale + .5))
    left, top = (tw - rw) // 2, (th - rh) // 2
    x1, y1, x2, y2 = box
    return clip_box(((x1-left)*w/rw, (y1-top)*h/rh, (x2-left)*w/rw, (y2-top)*h/rh), size)


@dataclass(frozen=True)
class Calibration:
    matrix: np.ndarray
    distortion: np.ndarray
    size: Size | None

    @classmethod
    def load(cls, path: Path | str) -> Calibration:
        """Read OpenCV YAML or NumPy camera_matrix/mtx/K and dist/D arrays."""
        path = Path(path)
        if path.suffix.lower() == ".npz":
            with np.load(path, allow_pickle=False) as data:
                return cls._read(data.get)
        fs = cv2.FileStorage(str(path), cv2.FILE_STORAGE_READ)
        try:
            if not fs.isOpened():
                raise ValueError(f"cannot read calibration {path}")

            def get(key: str):
                node = fs.getNode(key)
                if node.empty():
                    return None
                if node.isInt() or node.isReal():
                    return node.real()
                return node.mat()

            return cls._read(get)
        finally:
            fs.release()

    @classmethod
    def _read(cls, get: Callable) -> Calibration:
        def first(*keys: str):
            for key in keys:
                value = get(key)
                if value is not None:
                    return value
            return None

        k = first("camera_matrix", "mtx", "K")
        if k is None:
            fx, fy, cx, cy = (get(key) for key in ("fx", "fy", "cx", "cy"))
            if any(value is None for value in (fx, fy, cx, cy)):
                raise ValueError("calibration needs K or fx, fy, cx, cy")
            k = [[fx, 0, cx], [0, fy, cy], [0, 0, 1]]
        k = np.asarray(k, dtype=float)
        dist = np.asarray(first("distortion_coefficients", "dist_coeffs", "distCoeffs", "dist", "D"),
                          dtype=float).reshape(-1)
        if k.shape != (3, 3) or not np.isfinite(k).all() or min(k[0, 0], k[1, 1]) <= 0:
            raise ValueError("invalid camera matrix")
        if not np.allclose(k[2], (0, 0, 1)) or k[0, 1] != 0 or k[1, 0] != 0:
            raise ValueError("camera matrix must use the OpenCV zero-skew pinhole convention")
        if dist.size not in (4, 5, 8, 12, 14) or not np.isfinite(dist).all():
            raise ValueError("invalid OpenCV distortion coefficients")
        w, h = get("image_width"), get("image_height")
        if (w is None) != (h is None):
            raise ValueError("provide both calibration dimensions")
        if w is not None and not all(float(n).is_integer() for n in (w, h)):
            raise ValueError("calibration dimensions must be integers")
        size = None if w is None else (int(w), int(h))
        if size is not None:
            validate_size(size)
        return cls(k, dist, size)


class Geometry:
    """Image geometry in rectified pixels. Ground coordinates are forward/right metres."""

    def __init__(self, config: Config, size: Size, calibration: Calibration | None):
        validate_size(size)
        self.size = size
        w, h = size
        self.distortion = None
        if calibration is None:
            focal = w / (2 * math.tan(math.radians(config.horizontal_fov_deg / 2)))
            self.matrix = np.array([[focal, 0, w/2], [0, focal, h/2], [0, 0, 1.]])
        else:
            self.matrix = calibration.matrix.copy()
            self.distortion = calibration.distortion
            if calibration.size:
                cw, ch = calibration.size
                if w * ch != h * cw:
                    raise ValueError("calibration aspect ratio differs from frame; calibrate this camera mode")
                self.matrix[:2] *= w / cw
        self.fx, self.fy = float(self.matrix[0, 0]), float(self.matrix[1, 1])
        self.cx, self.cy = float(self.matrix[0, 2]), float(self.matrix[1, 2])
        self.height = config.camera_height_m
        self.pitch = math.radians(config.pitch_deg)
        half = w * config.box_width_fraction / 2
        self.box = (self.cx-half, self.row(config.d_far), self.cx+half, self.row(config.d_near))

    def rectified(self, point: Point) -> Point:
        """Undistort an original pixel using the same K as the rectified canvas."""
        if self.distortion is None:
            return point
        uv = np.array(point, dtype=float).reshape(1, 1, 2)
        x, y = cv2.undistortPoints(uv, self.matrix, self.distortion, P=self.matrix).ravel()
        return float(x), float(y)

    def row(self, forward_m: float) -> float:
        """Project a ground point at positive forward distance onto the image."""
        if not math.isfinite(forward_m) or forward_m <= 0:
            raise ValueError("forward distance must be positive")
        angle = math.atan2(self.height, forward_m) - self.pitch
        if abs(angle) >= math.pi / 2:
            raise ValueError("ground point lies behind the image plane")
        return float(self.cy + self.fy * math.tan(angle))

    def ground(self, point: Point) -> Point | None:
        """Intersect rectified ray with ground, returning (forward, right) in metres."""
        u, v = point
        if v <= self.cy - self.fy * math.tan(self.pitch):
            return None
        y = (v - self.cy) / self.fy
        c, s = math.cos(self.pitch), math.sin(self.pitch)
        down, forward = s + c*y, c - s*y
        if down <= 0 or forward <= 0:
            return None
        scale = self.height / down
        return float(scale * forward), float(scale * (u - self.cx) / self.fx)
