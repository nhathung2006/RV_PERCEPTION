#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
exec "$ROOT/build/rv1106/vision_receive" --config "$ROOT/configs/rv1106_bytetrack_reid.json" "$@"
