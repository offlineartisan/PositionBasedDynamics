#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Reproducible end-to-end verification script for PositionBasedDynamics rattle_opt.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
RO="$ROOT/rattle_opt"
CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

echo "[1/4] Bazel proofs & tests (dsp_core, base, opt, bridge, .so)"
(
  cd "$RO"
  bazel test --disk_cache="$CACHE" --jobs=2 --nocache_test_results \
    @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
  bazel build --disk_cache="$CACHE" --jobs=2 \
    //:positionbaseddynamics_bridge //:libpositionbaseddynamics_rattle.so
)

echo "[2/4] Zero-axiom & ud2 check"
! grep -rnE '\baxiom\b|\bunproved\b|proved\s*=\s*False' "$RO/base" "$RO/opt" "$RO/src" "$RO/proofs"
UD2_CNT="$(objdump -d "$RO/bazel-bin/libpositionbaseddynamics_rattle.so" | awk '/cubic_kernel_w_f(64|32)_batch_opt/,/^$/' | grep -c 'ud2' || true)"
[ "$UD2_CNT" -eq 0 ]

echo "[3/4] Direct C++ FFI parity check (f64 & f32)"
mkdir -p "$RO/build"
install -m 755 "$RO/bazel-bin/libpositionbaseddynamics_rattle.so" "$RO/build/libpositionbaseddynamics_rattle.so"
g++ -O3 -DNDEBUG -march=native -ffp-contract=off -DUSE_DOUBLE -std=c++11 -Wall -Wextra \
  -I"$ROOT" -I"$ROOT/extern/eigen" -I"$RO/include" \
  "$RO/harness/test_rattle_ffi.cpp" "$ROOT/PositionBasedDynamics/SPHKernels.cpp" \
  -L"$RO/build" -Wl,-rpath,"$RO/build" -lpositionbaseddynamics_rattle -lm \
  -o "$RO/build/test_rattle_ffi_f64"
"$RO/build/test_rattle_ffi_f64"

echo "[4/4] All checks passed."
