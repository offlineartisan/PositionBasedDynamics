# Flow Ledger: `InteractiveComputerGraphics/PositionBasedDynamics`

## Step 1: Audit, Oracle & Shipped Baseline
- **Upstream base commit:** `91ad373` (`upstream/master`)
- **License:** MIT (`LICENSE`, no conflicting headers in `PositionBasedDynamics/SPHKernels.{h,cpp}`, `PositionBasedFluids.cpp`, `Common/Common.h`). `rattle-opt` is permissive and publishable after `sanitize_rattle_opt.py`.
- **AI policy:** None stated in repo; no `CONTRIBUTING.md`, `AGENTS.md`, `CLAUDE.md`, or PR template.
- **Issue-first rule:** None.
- **Open overlapping PRs:** None (#207, #200, #197, #185, #42 do not touch `SPHKernels.h`).
- **Disassembly audit on unmodified upstream (`PositionBasedFluids.cpp.o`, `-O3 -DNDEBUG -march=native`):**
  - GCC 16.2.1 (`USE_DOUBLE=ON`): 2× `call pow@PLT` in `computePBFDensity` (fluid and boundary loops).
  - GCC 16.2.1 (`USE_DOUBLE=OFF`): 2× `call pow@PLT` in `computePBFDensity`.
  - Clang 23.1.5 (`USE_DOUBLE=ON` and `OFF`): 5× `call pow@PLT` in `computePBFDensity`.
- **Frozen upstream oracle digests** (11 edge cases `q ∈ [0, 1]` + 1,728 particles `computePBFDensity`, `h = 0.1`):
  - `USE_DOUBLE=ON` (`f64`, 1,739 elements): `e10027bc22a6f942d5ac58bb9819b19b4d94858c5fa43b9f3886225dccef99ff`
  - `USE_DOUBLE=OFF` (`f32`, 1,739 elements): `dea57b12cc18ceaaf14dec1a7e6ff38c7c3b90b576ebed46282bf159d41badab`
- **Candidate triage (`t*t*t` vs `t*t*t + m_inv_radius`):**
  - `t*t*t` only: `3.05x–4.34x` faster on direct `W`, `3.50x` faster on `computePBFDensity` (`1112.7 -> 317.8 us`, GCC `f64`), max diff vs upstream `pow` = `2 ULP`, identical max absolute error vs `long double` (`8.224e-13`), zero ABI change.
  - `t*t*t + m_inv_radius`: introduces `69,793 ULP` relative drift near `q = 1.0` (`1/0.1` rounding amplified by `1-q` cancellation and cubing) and adds a new static member symbol (`CubicKernel::m_inv_radius`) breaking ABI / risking desync with `protected: m_radius`. Rejected in favor of clean `t*t*t` only.
- **Separate defect observed (not mixed into this PR):**
  - `CubicKernel::gradW(Vector3r(0,0,0))` returns uninitialized stack memory (`6.952558e-310` at `-O2` and `-O0`) on unmodified upstream (`SPHKernels.h:61`). Kept separate per `BACKPORT.md` §3.

## Step 2 & 3: Rattle Proofs (`//base`, `//opt`, `//:libpositionbaseddynamics_rattle.so`)
- Pending build & verification.

## Step 4: Native Backport & Multi-Target Verification
- Pending.
