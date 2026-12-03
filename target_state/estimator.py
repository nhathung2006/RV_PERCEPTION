"""Estimate a selected person's ground contact and zone from an original-frame box."""
from __future__ import annotations

import math
import time
from dataclasses import dataclass
from typing import Literal

from .geometry import Box, Calibration, Config, Geometry, Point, Size, clip_box

Zone = Literal["FAR", "IN_BOX", "TOO_NEAR", "OUTSIDE_LATERAL"]


@dataclass(frozen=True)
class Flags:
    target_lost: bool
    bottom_clipped: bool
    left_clipped: bool
    right_clipped: bool
    stale: bool


@dataclass(frozen=True)
class TargetState:
    """Points/box are in rectified pixels. Raw means before temporal filtering.

    Heading is positive right. Range error is negative above the band, zero
    between its rows and positive below. Distance is forward along the ground.
    Missing measurements carry None. A clipped bottom invalidates distance.
    """

    zone: Zone | None
    distance_m: float | None
    heading_error_px: float | None
    heading_error_deg: float | None
    heading_error_norm: float | None
    range_error_px: float | None
    p_raw: Point | None
    p_smoothed: Point | None
    box: Box
    flags: Flags


def _region(point: Point, box: Box) -> Zone:
    x, y = point
    left, top, right, bottom = box
    if y < top:
        return "FAR"
    if y > bottom:
        return "TOO_NEAR"
    if x < left or x > right:
        return "OUTSIDE_LATERAL"
    return "IN_BOX"


class TargetStateEstimator:
    """One selected target per instance. Timestamp and now use common monotonic seconds."""

    def __init__(self, config: Config):
        self.config = config
        self._calibration = (Calibration.load(config.calibration_file)
                             if config.calibration_file is not None else None)
        self._geometry: Geometry | None = None
        self._size: Size | None = None
        self.reset()

    def geometry(self, size: Size) -> Geometry:
        """Return the projection and fixed stop box for this camera frame size."""
        if self._geometry is None or self._geometry.size != size:
            self._geometry = Geometry(self.config, size, self._calibration)
        return self._geometry

    def reset(self) -> None:
        """Forget the track identity, missing count, EMA and zone history."""
        self._id: int | None = None
        self._point: Point | None = None
        self._zone: Zone | None = None
        self._missing = 0

    def _classify(self, point: Point, raw: Point, box: Box) -> Zone:
        zone = _region(point, box)
        if zone != "IN_BOX":
            return zone
        # A sudden departure must never yield IN_BOX while the EMA catches up.
        measured = _region(raw, box)
        if measured != "IN_BOX":
            return measured
        if self._zone is None or self._zone == "IN_BOX":
            return "IN_BOX"
        # Anchor the hysteresis band inside the physical rectangle. The switch
        # reference is exit_margin inward; exiting at reference - exit_margin
        # reaches the physical edge, re-entry at reference + entry_margin.
        inset = self.config.exit_margin_px + self.config.entry_margin_px
        x, y = point
        left, top, right, bottom = box
        dx, dy = min(inset, (right-left)/2), min(inset, (bottom-top)/2)
        if self._zone == "FAR" and y < top + dy:
            return "FAR"
        if self._zone == "TOO_NEAR" and y > bottom - dy:
            return "TOO_NEAR"
        if self._zone == "OUTSIDE_LATERAL" and min(x-left, right-x) < dx:
            return "OUTSIDE_LATERAL"
        return "IN_BOX"

    def update(self, bbox: Box | None, frame_size: Size | None, timestamp: float,
               track_id: int | None = None, now: float | None = None) -> TargetState:
        """Update using original image xyxy (edges in [0,W] and [0,H]).

        The foot is ((x1+x2)/2, y2). Missing bbox or ID yields target_lost.
        Heading errors use the EMA foot and are positive to the right of cx.
        Vertical range error is measured from the nearest edge, zero in-band.
        """
        now = time.monotonic() if now is None else now
        if not all(map(math.isfinite, (timestamp, now))):
            raise ValueError("timestamps must be finite monotonic seconds")
        size = self.config.fallback_size if frame_size is None else frame_size
        geom = self.geometry(size)
        if size != self._size:
            self.reset()
            self._size = size
        stale = now > timestamp + self.config.stale_threshold_s
        if self._id is not None and track_id is not None and track_id != self._id:
            self.reset()
        clipped = clip_box(bbox, size) if bbox is not None else None
        if clipped is None or track_id is None:
            self._missing += 1
            if self._missing > self.config.lost_reset_frames:
                self.reset()
            return TargetState(None, None, None, None, None, None, None, None,
                               geom.box, Flags(True, False, False, False, stale))

        self._id, self._missing = track_id, 0
        x1, _, x2, y2 = clipped
        w, h = size
        margin = self.config.border_margin_px
        flags = Flags(False, y2 >= h-margin, x1 <= margin, x2 >= w-margin, stale)
        raw = geom.rectified(((x1 + x2) / 2, y2))
        if self._point is None:
            self._point = raw
        else:
            alpha = self.config.ema_alpha
            px, py = self._point
            self._point = (px + alpha*(raw[0]-px), py + alpha*(raw[1]-py))
        x, y = self._point
        self._zone = "TOO_NEAR" if flags.bottom_clipped else self._classify(self._point, raw, geom.box)
        ground = None if flags.bottom_clipped else geom.ground(self._point)
        heading = float(x - geom.cx)
        top, bottom = geom.box[1], geom.box[3]
        return TargetState(
            zone=self._zone, distance_m=None if ground is None else ground[0],
            heading_error_px=heading, heading_error_deg=math.degrees(math.atan2(heading, geom.fx)),
            heading_error_norm=max(-1., min(1., heading / (w/2))),
            range_error_px=y - min(max(y, top), bottom),
            p_raw=raw, p_smoothed=self._point, box=geom.box, flags=flags,
        )
