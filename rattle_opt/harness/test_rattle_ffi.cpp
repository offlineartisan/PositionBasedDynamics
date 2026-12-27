// SPDX-License-Identifier: MIT
// Direct C++ FFI parity & two-reference test harness:
// Compares C++ `PBD::CubicKernel::W` (compiled with `-ffp-contract=off` and default flags)
// against proved Rattle `pbd_cubic_w_{f64,f32}_{base,opt}` in `libpositionbaseddynamics_rattle.so`,
// upstream `pow(1-q, 3)` compatibility oracle, and an independent `long double` reference.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

static inline uint64_t bits_of(double v) {
    uint64_t u;
    std::memcpy(&u, &v, sizeof(u));
    return u;
}
static inline uint32_t bits_of(float v) {
    uint32_t u;
    std::memcpy(&u, &v, sizeof(u));
    return u;
}

static Real W_upstream_pow(const Vector3r &r, Real radius, Real k) {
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

static long double W_ref_ld(const Vector3r &r, long double radius, long double k) {
    const long double dx = r[0], dy = r[1], dz = r[2];
    const long double rl = std::sqrt(dx * dx + dy * dy + dz * dz);
    const long double q = rl / radius;
    if (q <= 0.5L) {
        return k * (6.0L * q * q * q - 6.0L * q * q + 1.0L);
    }
    const long double t = 1.0L - q;
    return k * (2.0L * t * t * t);
}

int main() {
    const Real h = static_cast<Real>(0.1);
    CubicKernel::setRadius(h);
    const Real k = static_cast<Real>(8.0) / (static_cast<Real>(M_PI) * h * h * h);

    std::vector<Real> dx, dy, dz;
    // Boundary & knot inputs (q = 0, 0.25, 0.5-eps, 0.5, 0.5+eps, 0.75, 1.0-eps, 1.0)
    const double edge_qs[] = {0.0, 1e-7, 0.25, 0.4999999, 0.5, 0.5000001, 0.625, 0.75, 0.9, 0.9999999, 1.0};
    for (double q : edge_qs) {
        dx.push_back(static_cast<Real>(q * static_cast<double>(h)));
        dy.push_back(static_cast<Real>(0.0));
        dz.push_back(static_cast<Real>(0.0));
    }
    // 10,000 varied 3D displacements in the support sphere (covering non-multiple-of-8 tail too)
    while (dx.size() < 10003) {
        const double x = (rand_u01() * 2.0 - 1.0) * static_cast<double>(h);
        const double y = (rand_u01() * 2.0 - 1.0) * static_cast<double>(h);
        const double z = (rand_u01() * 2.0 - 1.0) * static_cast<double>(h);
        if (x * x + y * y + z * z <= static_cast<double>(h) * static_cast<double>(h)) {
            dx.push_back(static_cast<Real>(x));
            dy.push_back(static_cast<Real>(y));
            dz.push_back(static_cast<Real>(z));
        }
    }

    const size_t n = dx.size();
    std::vector<Real> out_base(n), out_opt(n), out_cpp(n);

#ifdef USE_DOUBLE
    if (pbd_cubic_w_f64_base(dx.data(), n, dy.data(), n, dz.data(), n, h, k, out_base.data(), n) != 0 ||
        pbd_cubic_w_f64_opt(dx.data(), n, dy.data(), n, dz.data(), n, h, k, out_opt.data(), n) != 0) {
        std::fprintf(stderr, "Rattle FFI call failed!\n");
        return 1;
    }
    // Verify invalid length returns -1
    if (pbd_cubic_w_f64_opt(dx.data(), n, dy.data(), n - 1, dz.data(), n, h, k, out_opt.data(), n) != -1) {
        std::fprintf(stderr, "Rattle FFI length check failed!\n");
        return 1;
    }
#else
    if (pbd_cubic_w_f32_base(dx.data(), n, dy.data(), n, dz.data(), n, h, k, out_base.data(), n) != 0 ||
        pbd_cubic_w_f32_opt(dx.data(), n, dy.data(), n, dz.data(), n, h, k, out_opt.data(), n) != 0) {
        std::fprintf(stderr, "Rattle FFI call failed!\n");
        return 1;
    }
    if (pbd_cubic_w_f32_opt(dx.data(), n, dy.data(), n - 1, dz.data(), n, h, k, out_opt.data(), n) != -1) {
        std::fprintf(stderr, "Rattle FFI length check failed!\n");
        return 1;
    }
#endif

    size_t mismatch_opt_base = 0;
    size_t mismatch_cpp_rattle = 0;
    int64_t max_ulp_cpp_rattle = 0;
    size_t diff_vs_pow = 0;
    int64_t max_ulp_vs_pow = 0;
    size_t closer_to_ref = 0, farther_from_ref = 0;
    long double max_err_cpp = 0.0L, max_err_pow = 0.0L;
    size_t worst_idx = 0;
    Real worst_cpp = 0, worst_pow = 0;
    long double worst_ref = 0;

    for (size_t i = 0; i < n; ++i) {
        const Vector3r r(dx[i], dy[i], dz[i]);
        out_cpp[i] = CubicKernel::W(r);
        if (bits_of(out_opt[i]) != bits_of(out_base[i])) mismatch_opt_base++;
        if (bits_of(out_cpp[i]) != bits_of(out_opt[i])) {
            mismatch_cpp_rattle++;
            int64_t u = std::llabs((int64_t)bits_of(out_cpp[i]) - (int64_t)bits_of(out_opt[i]));
            if (u > max_ulp_cpp_rattle) max_ulp_cpp_rattle = u;
        }
        const Real p = W_upstream_pow(r, h, k);
        const long double ref = W_ref_ld(r, static_cast<long double>(h), static_cast<long double>(k));
        const long double ec = std::fabsl(static_cast<long double>(out_cpp[i]) - ref);
        const long double ep = std::fabsl(static_cast<long double>(p) - ref);
        if (ec > max_err_cpp) max_err_cpp = ec;
        if (ep > max_err_pow) max_err_pow = ep;
        if (bits_of(out_cpp[i]) != bits_of(p)) {
            diff_vs_pow++;
            int64_t u = std::llabs((int64_t)bits_of(out_cpp[i]) - (int64_t)bits_of(p));
            if (u > max_ulp_vs_pow) {
                max_ulp_vs_pow = u;
                worst_idx = i;
                worst_cpp = out_cpp[i];
                worst_pow = p;
                worst_ref = ref;
            }
            if (ec < ep) closer_to_ref++;
            else if (ec > ep) farther_from_ref++;
        }
    }

    std::printf(
        "FFI parity (sizeof(Real)=%zu, n=%zu): rattle_opt_vs_base_mismatch=%zu "
        "cpp_vs_rattle_mismatch=%zu (max_ulp=%lld) | vs_upstream_pow: diff=%zu/%zu "
        "max_ulp=%lld closer=%zu farther=%zu max_abs_err_cpp=%.3Le max_abs_err_pow=%.3Le\n",
        sizeof(Real), n, mismatch_opt_base, mismatch_cpp_rattle, (long long)max_ulp_cpp_rattle,
        diff_vs_pow, n, (long long)max_ulp_vs_pow, closer_to_ref, farther_from_ref,
        max_err_cpp, max_err_pow);
    if (diff_vs_pow > 0) {
        std::printf("  worst diff idx=%zu r=(%.9g,%.9g,%.9g): cpp=%.17g pow=%.17g ref=%.17Lg\n",
                    worst_idx, (double)dx[worst_idx], (double)dy[worst_idx], (double)dz[worst_idx],
                    (double)worst_cpp, (double)worst_pow, worst_ref);
    }

    if (mismatch_opt_base != 0) {
        std::fprintf(stderr, "FAIL: rattle_opt != rattle_base!\n");
        return 1;
    }
#ifdef REQUIRE_EXACT_CPP_RATTLE
    if (mismatch_cpp_rattle != 0) {
        std::fprintf(stderr, "FAIL: cpp != rattle_opt under -ffp-contract=off (%zu mismatches, max_ulp=%lld)!\n",
                     mismatch_cpp_rattle, (long long)max_ulp_cpp_rattle);
        return 1;
    }
#else
    if (max_ulp_cpp_rattle > 2) {
        std::fprintf(stderr, "FAIL: cpp vs rattle_opt drift > 2 ULP (%lld)!\n", (long long)max_ulp_cpp_rattle);
        return 1;
    }
#endif
    if (max_ulp_vs_pow > 2) {
        std::fprintf(stderr, "FAIL: max_ulp_vs_pow > 2 (%lld)!\n", (long long)max_ulp_vs_pow);
        return 1;
    }
    return 0;
}
