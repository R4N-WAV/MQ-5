#!/usr/bin/env bash
# Repeatable export: renders every palette/state/view, then composes review sheets.
# Usage: render_all.sh <python-with-bpy> <render-dir> <sheet-dir> [samples]
set -euo pipefail
PY=$1; RD=$2; OUT=$3; S=${4:-48}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$RD" "$OUT"
for p in midnight graphite champagne deepblue; do
  "$PY" "$HERE/mq5_scene.py" --palette $p --state neutral --view expanded --samples $S --out "$RD/${p}_exp_neutral.png"
  "$PY" "$HERE/mq5_scene.py" --palette $p --state moving  --view expanded --samples $S --out "$RD/${p}_exp_moving.png"
  "$PY" "$HERE/mq5_scene.py" --palette $p --state neutral --view compact  --samples $S --out "$RD/${p}_compact.png"
  "$PY" "$HERE/mq5_scene.py" --palette $p --state neutral --view knob     --samples $((S*2)) --out "$RD/${p}_knob.png"
done
"$PY" "$HERE/compose_proposals.py" "$RD" "$OUT"
