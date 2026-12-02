"""Read normalized centers from stdin; this program never controls a robot."""
import json
import math
import sys


def objects_from_line(line):
    frame = json.loads(line)
    if (frame.get('schema_version') != 1
            or frame.get('coordinate_format') != 'center_xy'
            or frame.get('coordinate_space') != 'image_normalized'):
        raise ValueError('unsupported perception output schema')
    for obj in frame['objects']:
        center = obj['center']
        if center is None:
            continue
        if (not isinstance(center, list) or len(center) != 2
                or any(isinstance(v, bool) or not isinstance(v, (int, float))
                       or not math.isfinite(v) or not 0 <= v <= 1 for v in center)):
            raise ValueError('invalid normalized center')
        yield obj


if __name__ == '__main__':
    for line in sys.stdin:
        if line.strip():
            for obj in objects_from_line(line):
                print(json.dumps({'track_id': obj['track_id'], 'center': obj['center'],
                                  'status': obj['status']}, allow_nan=False))
