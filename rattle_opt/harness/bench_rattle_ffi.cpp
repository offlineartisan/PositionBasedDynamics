// SPDX-License-Identifier: MIT
// Interleaved pinned-CPU multi-arm benchmark:
//   - upstream-shipped `pow(1-q, 3)` (direct W + PositionBasedFluids::computePBFDensity)
//   - native-backport `t*t*t` (direct W + PositionBasedFluids::computePBFDensity)
//   - rattle-base (scalar proved FFI)
//   - rattle-opt  (AVX2 proved FFI)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "PositionBasedDynamics/PositionBasedFluids.h"
#include "PositionBasedDynamics/SPHKernels.h"
#include "positionbaseddynamics_rattle.h"

using namespace PBD;

static uint64_t rng_state = 0x123456789abcdef0ULL;
static double rand_u01() {
    uint64_t x = rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return static_cast<double>(x >> 11) * (1.0 / 9007199254740992.0);
}

static inline Real W_upstream_pow(const Vector3r &r, Real radius, Real k) {
    Real res = 0.0;
    const Real rl = r.norm();
    const Real q = rl / radius;
    if (q <= 0.5) {
        const Real q2 = q * q;
        const Real q3 = q2 * q;
        res = k * (static_cast<Real>(6.0) * q3 - static_cast<Real>(6.0) * q2 + static_cast<Real>(1.0));
    } else {
        res = k * (static_cast<Real>(2.0) * std::pow(static_cast<Real>(1.0) - q, 3));
    }
    return res;
}

__attribute__((noinline))
static Real bench_upstream_pow_loop(const std::vector<Vector3r> &diffs, Real radius, Real k) {
    Real acc = 0;
    for (const auto &d : diffs) acc += W_upstream_pow(d, radius, k);
    return acc;
}

__attribute__((noinline))
static Real bench_current_W_loop(const std::vector<Vector3r> &diffs) {
    Real acc = 0;
    for (const auto &d : diffs) acc += CubicKernel::W(d);
    return acc;
}

int main() {
    const Real particleRadius = static_cast<Real>(0.025);
    const Real h = static_cast<Real>(4.0) * particleRadius;
    CubicKernel::setRadius(h);
    const Real k = static_cast<Real>(8.0) / (static_cast<Real>(M_PI) * h * h * h);
    const Real diam = static_cast<Real>(2.0) * particleRadius;
    const Real spacing = static_cast<Real>(0.85) * diam;
    const Real density0 = static_cast<Real>(1000.0);
    const Real pmass = static_cast<Real>(0.8) * diam * diam * diam * density0;

    std::vector<Vector3r> pos;
    std::vector<Real> mass;
    for (int ix = 0; ix < 12; ++ix)
      for (int iy = 0; iy < 12; ++iy)
        for (int iz = 0; iz < 12; ++iz) {
            pos.emplace_back(
                ix * spacing + static_cast<Real>((rand_u01() - 0.5) * 0.008),
                iy * spacing + static_cast<Real>((rand_u01() - 0.5) * 0.008),
                iz * spacing + static_cast<Real>((rand_u01() - 0.5) * 0.008));
            mass.push_back(pmass);
        }
    const unsigned int N = static_cast<unsigned int>(pos.size());
    std::vector<std::vector<unsigned int>> nbrs(N);
    std::vector<Vector3r> diffs;
    std::vector<Real> dx, dy, dz;
    size_t gt_half = 0;
    for (unsigned int i = 0; i < N; ++i) {
        for (unsigned int j = 0; j < N; ++j) {
            if (i == j) continue;
            Vector3r d = pos[i] - pos[j];
            if (d.squaredNorm() <= h * h) {
                nbrs[i].push_back(j);
                diffs.push_back(d);
                dx.push_back(d[0]);
                dy.push_back(d[1]);
                dz.push_back(d[2]);
                if (d.norm() / h > static_cast<Real>(0.5)) gt_half++;
            }
        }
    }
    const size_t P = diffs.size();
    std::vector<Real> out_rb(P), out_ro(P);

    const int WARMUP = 5;
    const int ROUNDS = 25;
    std::vector<double> t_up(ROUNDS), t_cur(ROUNDS), t_rb(ROUNDS), t_ro(ROUNDS), t_pbf(ROUNDS);
    volatile double sink = 0;

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        auto a0 = std::chrono::steady_clock::now();
        Real s0 = bench_upstream_pow_loop(diffs, h, k);
        auto a1 = std::chrono::steady_clock::now();

        Real s1 = bench_current_W_loop(diffs);
        auto a2 = std::chrono::steady_clock::now();

#ifdef USE_DOUBLE
        pbd_cubic_w_f64_base(dx.data(), P, dy.data(), P, dz.data(), P, h, k, out_rb.data(), P);
        auto a3 = std::chrono::steady_clock::now();
        pbd_cubic_w_f64_opt(dx.data(), P, dy.data(), P, dz.data(), P, h, k, out_ro.data(), P);
        auto a4 = std::chrono::steady_clock::now();
#else
        pbd_cubic_w_f32_base(dx.data(), P, dy.data(), P, dz.data(), P, h, k, out_rb.data(), P);
        auto a3 = std::chrono::steady_clock::now();
        pbd_cubic_w_f32_opt(dx.data(), P, dy.data(), P, dz.data(), P, h, k, out_ro.data(), P);
        auto a4 = std::chrono::steady_clock::now();
#endif

        Real s_pbf = 0;
        for (unsigned int i = 0; i < N; ++i) {
            Real derr, dens;
            PositionBasedFluids::computePBFDensity(i, N, pos.data(), mass.data(), nullptr, nullptr,
                static_cast<unsigned int>(nbrs[i].size()), nbrs[i].data(), density0, false, derr, dens);
            s_pbf += dens;
        }
        auto a5 = std::chrono::steady_clock::now();

        sink = static_cast<double>(s0 + s1 + out_rb[P - 1] + out_ro[P - 1] + s_pbf);
        if (r >= 0) {
            t_up[r]  = std::chrono::duration<double, std::micro>(a1 - a0).count();
            t_cur[r] = std::chrono::duration<double, std::micro>(a2 - a1).count();
            t_rb[r]  = std::chrono::duration<double, std::micro>(a3 - a2).count();
            t_ro[r]  = std::chrono::duration<double, std::micro>(a4 - a3).count();
            t_pbf[r] = std::chrono::duration<double, std::micro>(a5 - a4).count();
        }
    }

    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    double m_up = med(t_up), m_cur = med(t_cur), m_rb = med(t_rb), m_ro = med(t_ro), m_pbf = med(t_pbf);
    std::printf(
        "sizeof(Real)=%zu N=%u pairs=%zu frac_gt_0.5=%.3f (25 rounds, CPU 0, sink=%.3e):\n"
        "  upstream-pow(W):     %7.1f us (1.00x)\n"
        "  compiled-W(SPHKern): %7.1f us (%.2fx)\n"
        "  rattle-base(FFI):    %7.1f us (%.2fx)\n"
        "  rattle-opt(AVX2):    %7.1f us (%.2fx)\n"
        "  computePBFDensity:   %7.1f us\n",
        sizeof(Real), N, P, static_cast<double>(gt_half) / static_cast<double>(P), (double)sink,
        m_up, m_cur, m_up / m_cur, m_rb, m_up / m_rb, m_ro, m_up / m_ro, m_pbf);
    return 0;
}
