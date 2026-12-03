"""Exercise the JS test stub in closed loop with the unchanged Python estimator."""
import json
import subprocess
from dataclasses import asdict
from pathlib import Path

from target_state import Config, TargetStateEstimator


def scenario(initial_distance, seconds=60, follow_config=None, profile="default"):
    dt = 1 / 30
    estimator = TargetStateEstimator(Config())
    geometry = estimator.geometry((640, 480))
    runner = Path(__file__).with_name("follow_runner.mjs")
    process = subprocess.Popen(["node", str(runner)], stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, text=True, encoding="utf-8")
    distance = initial_distance
    samples = []
    try:
        for frame in range(round(seconds / dt)):
            # A retained target track supplies a partial box. This isolates controller
            # behavior from the 3D renderer's separate 30% detection threshold.
            row = max(1, min(480, geometry.row(distance)))
            state = estimator.update((300, 0, 340, row), (640, 480),
                                     frame * dt, 1, now=frame * dt)
            request = dict(state=asdict(state), dt=dt)
            if frame == 0:
                request["profile"] = profile
            if frame == 0 and follow_config:
                request["config"] = follow_config
            process.stdin.write(json.dumps(request) + "\n")
            process.stdin.flush()
            command = json.loads(process.stdout.readline())
            distance -= command["applied_v"] * dt
            samples.append(dict(time=(frame + 1) * dt, distance=distance, **command))
    finally:
        process.stdin.close()
        process.wait(timeout=10)
    last_motion = max((row["time"] for row in samples if abs(row["applied_v"]) > .01), default=0)
    invalid = [i for i, row in enumerate(samples)
               if abs(row["applied_v"]) > .01 or not 1 <= row["distance"] <= 2]
    settling = None
    if invalid and invalid[-1] < len(samples) - 1:
        settling = samples[invalid[-1] + 1]["time"]
    last_nonzero = max((row["time"] for row in samples if row["applied_v"] != 0), default=0)
    stop_time = None if samples[-1]["applied_v"] != 0 else last_nonzero + dt
    stable_band = 1 <= distance <= 2
    penetration = max(0, max(s["distance"] for s in samples) - 1) if initial_distance < 1 else max(
        0, 2 - min(s["distance"] for s in samples))
    return dict(initial=initial_distance, final=distance, settling_s=settling,
                stop_s=stop_time, band_penetration_m=penetration,
                last_motion_over_1_cm_s=last_motion,
                in_band=stable_band, max_distance=max(s["distance"] for s in samples),
                min_distance=min(s["distance"] for s in samples),
                last=samples[-1], samples=samples)


if __name__ == "__main__":
    for profile in ("default", "convergence"):
        for distance in (.7, 3):
            result = scenario(distance, profile=profile)
            print(profile, json.dumps({key: value for key, value in result.items() if key != "samples"}))
