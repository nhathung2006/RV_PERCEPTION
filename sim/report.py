"""Print the requested distance table using rendered-mesh measurements and the real estimator."""
import json
import subprocess
from pathlib import Path

from sim.bridge import Session


def main():
    script = Path(__file__).with_name("measure.mjs")
    result = json.loads(subprocess.check_output(["node", str(script)], text=True))
    print("| Person root, m | True foot, m | Foot row, px | Height visible | Detection | Estimated, m | Zone |")
    print("|---:|---:|---:|---:|---|---:|---|")
    for row in result["measurements"]:
        state = Session().process(dict(frame_id=1, image_width=640, image_height=480,
            capture_monotonic_ms=0, now_ms=0, bbox=row["bbox"], track_id=1))["state"]
        estimate = "None" if state["distance_m"] is None else f'{state["distance_m"]:.4f}'
        print(f'| {row["distance"]} | {row["true_foot_forward"]:.4f} | {row["foot_row"]:.2f} | '
              f'{row["visible_fraction"]*100:.1f}% | {"yes" if row["bbox"] else "no"} | {estimate} | {state["zone"]} |')


if __name__ == "__main__":
    main()
