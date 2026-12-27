# Flow Ledger: `InteractiveComputerGraphics/PositionBasedDynamics`

## Step 1: Audit, Oracle & Shipped Baseline
- **Upstream base commit:** `91ad373` (`upstream/master`)
- **License:** MIT (`LICENSE`, no conflicting headers in `PositionBasedDynamics/SPHKernels.{h,cpp}`, `PositionBasedFluids.cpp`, `Common/Common.h`). `rattle-opt` is permissive and publishable after `sanitize_rattle_opt.py`.
- **AI policy:** None stated in repo; no `CONTRIBUTING.md`, `AGENTS.md`, `CLAUDE.md`, or `.github/PULL_REQUEST_TEMPLATE.md`.
- **Issue-first rule:** None.
- **Open overlapping PRs:** None (#207 stiff rods, #200 plectonemes, #197/#185 macOS/MiniGL, #42 edge-edge constraint do not touch `SPHKernels.h`).
- **Disassembly audit on unmodified upstream (`PositionBasedFluids.cpp.o`, `-O3 -DNDEBUG -march=native`):**
  - GCC 16.2.1 (`USE_DOUBLE=ON` & `OFF`): 2× `call pow@PLT` in `computePBFDensity` (fluid and boundary neighbor loops).
  - Clang 23.1.5 (`USE_DOUBLE=ON` & `OFF`): 5× `call pow@PLT` in `computePBFDensity`.
- **Frozen upstream oracle digests** (11 edge cases `q ∈ [0, 1]` + 1,728 particles `computePBFDensity`, `h = 0.1`):
  - `USE_DOUBLE=ON` (`f64`, 1,739 elements): `e10027bc22a6f942d5ac58bb9819b19b4d94858c5fa43b9f3886225dccef99ff`
  - `USE_DOUBLE=OFF` (`f32`, 1,739 elements): `dea57b12cc18ceaaf14dec1a7e6ff38c7c3b90b576ebed46282bf159d41badab`
- **Candidate triage (`t*t*t` vs `t*t*t + m_inv_radius`):**
  - `t*t*t` only: `3.42×–4.22×` faster on `computePBFDensity` (default `f64`), max diff vs upstream `pow` = `2 ULP`, identical max absolute error vs `long double` reference (`7.305e-13`), zero ABI change.
  - `t*t*t + m_inv_radius`: introduces `69,793 ULP` relative drift near `q = 1.0` (`1/0.1` rounding amplified by `1-q` cancellation and cubing) and adds a new static member symbol (`CubicKernel::m_inv_radius`) breaking ABI / risking desync with `protected: m_radius`. Rejected.
- **Separate upstream defect observed (not mixed into this PR per `BACKPORT.md` §3):**
  - `CubicKernel::gradW(Vector3r(0,0,0))` returns uninitialized stack memory (`6.952558e-310` at `-O2` and `-O0`) on unmodified upstream (`SPHKernels.h:61`). Left untouched in this optimization PR.

## Step 2 & 3: Rattle Proofs (`//base`, `//opt`, `//:libpositionbaseddynamics_rattle.so`)
- **Crates proved (`#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 `dsp_core` duplicates):**
  - `//base:positionbaseddynamics_base`: scalar `cubic_kernel_w_f64_scalar`, `cubic_kernel_w_f32_scalar`, batch loops `cubic_kernel_w_{f64,f32}_batch_base`, plus `base/proofs/Theorems.antt`:
    - Exact ℚ cubic B-spline factor theorems: `P_in(q) - P_out(q) = (2q - 1)^3` (`C⁰`), `P'_in(q) - P'_out(q) = 6(2q - 1)^2` (`C¹`), `P''_in(q) - P''_out(q) = 24(2q - 1)` (`C²`), boundary values at `q = 0, 1`, and exact expansion of `2*(1-q)*(1-q)*(1-q)`.
    - Regime C IEEE-754 ℝ forward-error bounds reusing `@rattle_dsp_proofs//dsp_core` (`Near`/`Estimate`): `cubic_outer64_near` (`≤ 160 * ulp(binary64) * s_k`), `cubic_outer32_near` (`≤ 160 * ulp(binary32) * s_k`), `cubic_inner64_near` (`≤ 96 * ulp(binary64) * s_k`), `cubic_outer64_canon_near`.
  - `//opt:positionbaseddynamics_opt`: branchless AVX2 `f64x4` (`cubic_kernel_w_f64_batch_opt`) and `f32x8` (`cubic_kernel_w_f32_batch_opt`) proved 0-ULP bit-exact to `base` specifications, reusing `dsp_core::{load_f64x4, store_f64x4, load_f32x8, store_f32x8, SimdLanes64, SimdLanes, Canon}`.
  - `//:positionbaseddynamics_bridge` & `//:libpositionbaseddynamics_rattle.so`: C ABI exports `pbd_cubic_w_{f64,f32}_{base,opt}`.
- **Bazel test verdict:** `bazel test --nocache_test_results @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...` -> **3/3 PASSED**.
- **Duplicate scan:** `dup_scan.py --min 2 --extra rattle_opt` -> **0 duplicates** of `dsp_core`.
- **Codegen audit (`objdump -d bazel-bin/libpositionbaseddynamics_rattle.so`):**
  - `cubic_kernel_w_f64_batch_opt`: AVX2 `vmovups`/`vmulpd`/`vaddpd`/`vsqrtpd`/`vdivpd`/`vsubpd`/`vcmplepd`/`vpblendvb`, **0 `ud2` traps**.
  - `cubic_kernel_w_f32_batch_opt`: AVX2 `vmovups`/`vmulps`/`vaddps`/`vsqrtps`/`vdivps`/`vsubps`/`vcmpleps`/`vpblendvps`, **0 `ud2` traps**.
- **Rattle planted-bug checks:**
  - `base/src/lib.rt`: `mul64(2.0_f64, t3)` -> `mul64(3.0_f64, t3)` -> **REJECTED** by proof checker (`cubic_kernel_w_f64_scalar-returns`), restored -> PASS.
  - `opt/src/lib.rt`: `select(inner, outer)` -> `select(outer, inner)` -> **REJECTED** by proof checker (`cubic_kernel_w_f64x4-returns` & `f32x8-returns`), restored -> PASS.

## Step 4: Native Backport & Multi-Target Verification
- **Topic branch:** `perf/cubic-kernel-w-no-pow` (commit `7a10ac3`, off `upstream/master` `91ad373`, `+6/-3` lines in `PositionBasedDynamics/SPHKernels.h` only).
- **Bucket triage:**
  - Bucket A (backported): replacing `pow(static_cast<Real>(1.0) - q, 3)` with `factor = 1 - q; factor2 = factor * factor; factor3 = factor2 * factor; m_k * (2 * factor3)` + `static_cast<Real>(0.5)` / `static_cast<Real>(1.0)`.
  - Bucket B (Rattle-only): SoA AVX2 `f64x4`/`f32x8` batch evaluation (`rattle-opt`), which would require changing upstream's AoS per-neighbor `CubicKernel::W(const Vector3r &)` API.
- **Build & disassembly verification:**
  - CMake Release builds (`-DPBD_LIBS_ONLY=ON`): GCC 16.2.1 (`USE_DOUBLE_PRECISION=ON` and `OFF`) and Clang 23.1.5 (`USE_DOUBLE_PRECISION=ON`) all build 9/9 targets cleanly; `pow@PLT` calls in `PositionBasedFluids.cpp.o` dropped from 2 (GCC) / 5 (Clang) to **0**.
- **Direct FFI parity & two-reference accuracy (10,003 inputs: 11 boundary/knot points + 10,000 3D sphere points):**
  - Default `USE_DOUBLE_PRECISION=ON` (`f64`, `-ffp-contract=off`, GCC 16.2.1 & Clang 23.1.5):
    - `rattle-opt` vs `rattle-base`: **0/10,003 mismatches (0 ULP)**.
    - Native C++ backport vs `rattle-opt`: **0/10,003 mismatches (0 ULP)**.
    - Native C++ backport vs upstream `pow(1-q, 3)`: **1,936/10,003** differ, max **2 ULP** (`959` closer to `long double` reference, `977` farther); max absolute error identical (`7.305e-13` vs `7.305e-13`). Worst case `idx=13`: `r=(0.0663801151, -0.00996671581, -0.0507617882)`, backport `20.252364378958877`, upstream `20.25236437895887`, `long double` ref `20.252364378958905`.
    - Default FP contraction (`-O3 -march=native`): vs upstream `pow(1-q, 3)` (`1,919/10,003` differ, max **2 ULP**, `950` closer, `969` farther, identical max abs error `7.305e-13`).
  - `USE_DOUBLE_PRECISION=OFF` (`f32`, GCC 16.2.1):
    - Native C++ backport vs upstream `pow(1-q, 3)`: **3,025/10,003** differ, max **2 ULP** (`1,453` closer, `1,572` farther); max absolute error identical (`4.067e-04` vs `4.067e-04`). (Note: Eigen3 `Vector3f::squaredNorm()` uses right-associative `x² + (y² + z²)` whereas `Vector3d::squaredNorm()` and Rattle `vec3_norm32` use `(x² + y²) + z²`.)
  - `#undef NO_DISTANCE_TEST` (`q > 1.0` guard active): verified `W(1.0*h) == 0` and `W(1.5*h) == 0` in both `f64` and `f32`.
- **Sanitizers:** GCC 16.2.1 `-O2 -g -fsanitize=address,undefined` clean (0 errors).
- **Native planted-bug checks (all 4 caught):**
  1. `factor2 * factor` -> `factor2` -> CAUGHT
  2. `2.0 * factor3` -> `3.0 * factor3` -> CAUGHT
  3. `q <= 0.5` -> `q <= 0.4` -> CAUGHT
  4. `1.0 - q` -> `1.0 + q` -> CAUGHT
- **Emulated ARM64 (`zig c++ 0.17.1 -target aarch64-linux-musl -O3`, `qemu-aarch64-static`, 1,001 points):**
  - Default contraction & `-ffp-contract=off`: `q <= 0.5`: 0 diffs (0 ULP); `q > 0.5`: 97/1,001 diffs, max **2 ULP**, identical max error `5.910e-13`.
- **Complete cost (GCC 16.2.1 `-O3 -DNDEBUG -march=native -DUSE_DOUBLE`):**
  - `computePBFDensity` stack frame (`-fstack-usage`): **`112 bytes -> 16 bytes`** (**−96 bytes**).
  - Minimal linked binary (`size`): **`5351 -> 4914`** `.text` (−437 B), `640 -> 632` `.data` (−8 B), `6031 -> 5586` total (−445 B).
  - Undefined runtime symbols (`nm -u`): **`pow@GLIBC_2.29` removed**, 0 new symbols.
- **Interleaved pinned CPU-0 benchmarks (`AMD Ryzen 9 7900X3D`, x86-64 Linux, `taskset -c 0`, `CLOCK_THREAD_CPUTIME_ID`, 30 rounds after 5 warmup, 25 rounds for `large-16^3`):**

| Config / Compiler | Workload | `computePBFDensity` (us) | Full PBF Iter (us) | Direct `W` (us) | `rattle-base` / `rattle-opt` (us) |
|---|---|---:|---:|---:|---:|
| GCC 16.2.1 `-O3 -DNDEBUG -march=native -DUSE_DOUBLE` (default) | `small-6^3` (216 pts, 7,658 pairs) | 149.8 → 40.2 (**3.73×**) | 230.8 → 144.6 (**1.60×**) | 126.0 → 41.5 (**3.04×**) | — |
| GCC 16.2.1 `-O3 -DNDEBUG -march=native -DUSE_DOUBLE` (default) | `fluid-12^3` (1,728 pts, 78,660 pairs) | 1619.1 → 390.4 (**4.15×**) | 2771.9 → 1549.2 (**1.79×**) | 1406.5 → 341.6 (**4.12×**) | 357.2 (3.94×) / 101.4 (13.87×) |
| GCC 16.2.1 `-O3 -DNDEBUG -march=native -DUSE_DOUBLE` (default) | `large-16^3` (4,096 pts, 197,376 pairs) | 4038.5 → 957.6 (**4.22×**) | 6984.6 → 3878.6 (**1.80×**) | 3510.6 → 824.5 (**4.26×**) | — |
| GCC 16.2.1 `-O3 -DNDEBUG -march=x86-64 -DUSE_DOUBLE` (`CI_BUILD`) | `fluid-12^3` (78,660 pairs) | 1298.7 → 379.4 (**3.42×**) | 2412.0 → 1531.0 (**1.58×**) | 1212.1 → 342.6 (**3.54×**) | 351.8 (3.45×) / 93.2 (13.00×) |
| GCC 16.2.1 `-O3 -DNDEBUG -march=native` (`USE_DOUBLE=OFF`, `float`) | `fluid-12^3` (78,660 pairs) | 1554.1 → 381.4 (**4.07×**) | 2665.3 → 1508.3 (**1.77×**) | 1333.4 → 254.5 (**5.24×**) | 86.4 (15.43×) / 50.8 (26.27×) |
| Clang 23.1.5 `-O3 -DNDEBUG -march=native -DUSE_DOUBLE` | `fluid-12^3` (78,732 pairs) | 1536.3 → 382.6 (**4.01×**) | 2616.3 → 1531.4 (**1.71×**) | 1321.9 → 333.6 (**3.96×**) | 354.6 (3.73×) / 92.5 (14.29×) |
| Clang 23.1.5 `-O3 -DNDEBUG -march=native` (`USE_DOUBLE=OFF`, `float`) | `fluid-12^3` (78,732 pairs) | 1529.9 → 338.5 (**4.52×**) | 2580.3 → 1412.6 (**1.83×**) | 1314.5 → 261.4 (**5.03×**) | 70.0 (18.78×) / 55.4 (23.72×) |

## Cleanroom `dsp_core` Proof Candidates
- None required (existing `dsp_core` `Canon`, `SimdLanes`, `SimdLanes64`, `Near`, `Estimate` covered every reusable building block; cubic B-spline factor identities are SPH-specific).
