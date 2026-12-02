#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
exec "$ROOT/build/rv1106/vision_stream" --config "$ROOT/configs/rv1106.json" --seconds "${1:-0}"
