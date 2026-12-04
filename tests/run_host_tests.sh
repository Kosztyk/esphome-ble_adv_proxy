#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CXX:-g++} -std=c++20 -Wall -Wextra -Wno-unused-variable -Wno-unused-parameter \
  -Itests/stubs -Icomponents/ble_adv_proxy \
  components/ble_adv_proxy/ble_adv_proxy.cpp tests/test_proxy.cpp -o "$OUT/test_proxy"
"$OUT/test_proxy"
python3 - <<'PY'
from pathlib import Path
import ast
ast.parse(Path('components/ble_adv_proxy/__init__.py').read_text())
print('Python schema syntax: PASS (not full ESPHome configuration validation)')
PY
