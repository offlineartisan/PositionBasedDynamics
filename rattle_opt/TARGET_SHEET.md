# Target Sheet: `InteractiveComputerGraphics/PositionBasedDynamics`

## 1. Integration & Policy Rules
- **Upstream repository:** `InteractiveComputerGraphics/PositionBasedDynamics`
- **Default / PR base branch:** `master` (HEAD commit `91ad373` at checkout)
- **Root license:** `MIT` (`LICENSE`)
- **Target file licenses:**
  - `PositionBasedDynamics/SPHKernels.h`: MIT (no conflicting header)
  - `PositionBasedDynamics/SPHKernels.cpp`: MIT (no conflicting header)
  - `PositionBasedDynamics/PositionBasedFluids.cpp`: MIT (no conflicting header)
  - `Common/Common.h`: MIT (no conflicting header)
- **Copyleft status:** Permissive (`MIT`). Portable `rattle-opt` branch may be published to fork after `sanitize_rattle_opt.py`.
- **AI / Contribution policy:** No `CONTRIBUTING.md`, `AGENTS.md`, `CLAUDE.md`, or `.github/PULL_REQUEST_TEMPLATE.md` present; no AI restriction and no DCO `Signed-off-by` requirement.
- **Formatter / style:** Tab-indented Allman braces in `PositionBasedDynamics/SPHKernels.h`, C++11 (`CMAKE_CXX_STANDARD 11`).
- **Open PRs touching target files:** None (#207 stiff rods, #200 plectonemes, #197/#185 macOS/MiniGL, #42 edge-edge constraint).

## 2. Execution Targets, Backends & Configurations
- **Build system:** CMake (`CMakeLists.txt`, `CMake/Common.cmake`, `PositionBasedDynamics/CMakeLists.txt`), vendored Eigen3 (`extern/eigen`).
- **Default build (`CMAKE_BUILD_TYPE=Release`, `USE_DOUBLE_PRECISION=ON`):**
  - Linux x86-64: `-O3 -DNDEBUG -march=native -DUSE_DOUBLE -std=c++11` (or `-march=x86-64` under `-DCI_BUILD=ON`).
  - ARM64: `-O3 -DNDEBUG -mcpu=native -DUSE_DOUBLE -std=c++11`.
  - MSVC: `/MD /MP /Ox /Ob2 /Oi /Ot /D NDEBUG /DUSE_DOUBLE`.
- **Alternate configurations:**
  - `USE_DOUBLE_PRECISION=OFF` (`Real = float`).
  - `#undef NO_DISTANCE_TEST` (distance guard `if (q <= 1.0)` enabled vs default `#define NO_DISTANCE_TEST`).
  - Compilers: GCC 16.2.1 (default), Clang 23.1.5, plus cross-compile check via `zig cc -target aarch64-linux-musl` + `qemu-aarch64-static`.
- **Default FP contraction:** GCC `-O3 -march=native` enables FMA contraction by default (`vfmadd132sd` / `vfmadd213sd` observed in `PositionBasedFluids.cpp.o`); parity against Rattle kernels is verified at `-ffp-contract=off`, and contracted behavior is audited separately.
- **Upstream test suite:** Repository has no CTest suite; library target is `libPositionBasedDynamics.a` (`cmake --build build --target PositionBasedDynamics`).

## 3. Target Function, Callers & Contract
- **Target function:** `PBD::CubicKernel::W(const Vector3r &r)` in `PositionBasedDynamics/SPHKernels.h:35-57`.
- **Real shipped callers:**
  - `PositionBasedFluids::computePBFDensity` (`PositionBasedDynamics/PositionBasedFluids.cpp:29,34`) — called every PBF constraint-projection iteration for every fluid and boundary neighbor pair.
  - `FluidModel::computeBoundaryPsi` / `FluidModel::initModel` (`Demos/FluidDemo/FluidModel.cpp:146`).
  - `TimeStepFluidModel::computeXSPHViscosity` (`Demos/FluidDemo/TimeStepFluidModel.cpp:173`).
- **Root bottleneck:** In 3D SPH, ~87.5–90% of neighbors in the support sphere of radius `h` lie in `0.5 < q <= 1.0` (`1 - 0.5^3 = 7/8`). The `else` branch calls `pow(static_cast<Real>(1.0) - q, 3)`, which both GCC 16 and Clang 23 compile to a `libm` `pow(double, double)` PLT call (with register spills and, in `float` builds, `float -> double -> float` conversions).
- **Numerical contract:**
  - **Against upstream `pow(1-q, 3)`:** Regime C — exact algebraic equivalence over ℚ (`2 * (1 - q)^3 = 2 * factor * factor * factor`), ≤ 2 ULP difference on `q > 0.5`, 0 ULP difference on `q <= 0.5`, and identical maximum absolute error against an independent `long double` reference, with explicit Regime C IEEE-754 forward-error bounds over ℝ proved in Rattle (`Near`/`Estimate`).
  - **Between Rattle scalar (`//base`), Rattle AVX2 (`//opt`), and native C++ backport (`-ffp-contract=off`):** Regime B (`0 ULP` bit-exact).
- **Separate upstream bug observed (kept out of this PR per BACKPORT.md §3):**
  - `CubicKernel::gradW` (`SPHKernels.h:61`) declares uninitialized `Vector3r res;` and returns uninitialized stack memory when `rl <= 1.0e-6` (and calls non-existent `res.zero()` under `#ifndef NO_DISTANCE_TEST`). Confirmed failing on unmodified upstream (`gradW(0,0,0)` returns non-zero stack garbage at `-O0` and `-O2`). Not touched in this performance PR to preserve single-topic scope.

## 4. Verification Matrix & Stack Budget
- **Native x86-64 Linux (AMD Ryzen 9 7900X3D):** GCC 16.2.1 & Clang 23.1.5, `USE_DOUBLE_PRECISION=ON` and `OFF`, ASan+UBSan, `-Wall -Wextra`, `-fstack-usage`, `size`/`nm`, pinned CPU-0 (`taskset -c 0`) interleaved benchmarks (≥ 25 rounds after warmup).
- **Emulated ARM64:** `zig c++ -target aarch64-linux-musl -O3` (default contraction & `-ffp-contract=off`) under `qemu-aarch64-static`.
- **Rattle proofs:** `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 duplicates of `@rattle_dsp_proofs//dsp_core`.
