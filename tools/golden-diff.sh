#!/usr/bin/env bash
# Structural golden comparison of Resources-widget crops (spike gate G1).
#   tools/golden-diff.sh REF.png CAND.png [--out DIR] [--popup]
#   tools/golden-diff.sh --self-test          synthetic calibration, host only
#   tools/golden-diff.sh --calibrate DIR      repeat floors + mid-vs-wrong ceiling
# Thresholds: tools/fixture/golden-thresholds.json. Needs python3 + numpy + magick.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
command -v magick >/dev/null || { echo "golden-diff: ImageMagick (magick) is required" >&2; exit 2; }
python3 -c 'import numpy' 2>/dev/null || { echo "golden-diff: python3 numpy is required" >&2; exit 2; }
exec python3 -I "$here/golden_diff.py" "$@"
