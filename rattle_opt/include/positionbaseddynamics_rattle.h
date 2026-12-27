/* SPDX-License-Identifier: MIT */
#ifndef POSITIONBASEDDYNAMICS_RATTLE_H
#define POSITIONBASEDDYNAMICS_RATTLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Proved scalar (`base`) and AVX2 SIMD (`opt`) batch evaluators for
 * `PBD::CubicKernel::W(r)` over SoA displacement arrays `(dx, dy, dz)`.
 *
 * Preconditions for all functions:
 *   - All slice pointers must be non-NULL when len > 0.
 *   - `out_ptr` must not alias `dx_ptr`, `dy_ptr`, or `dz_ptr`.
 *   - All slice lengths (`dx_len`, `dy_len`, `dz_len`, `out_len`) must match;
 *     otherwise returns -1 without writing `out_ptr`.
 *   - Returns 0 on success.
 */

int32_t pbd_cubic_w_f64_base(
    const double *dx_ptr, size_t dx_len,
    const double *dy_ptr, size_t dy_len,
    const double *dz_ptr, size_t dz_len,
    double radius,
    double k,
    double *out_ptr, size_t out_len);

int32_t pbd_cubic_w_f64_opt(
    const double *dx_ptr, size_t dx_len,
    const double *dy_ptr, size_t dy_len,
    const double *dz_ptr, size_t dz_len,
    double radius,
    double k,
    double *out_ptr, size_t out_len);

int32_t pbd_cubic_w_f32_base(
    const float *dx_ptr, size_t dx_len,
    const float *dy_ptr, size_t dy_len,
    const float *dz_ptr, size_t dz_len,
    float radius,
    float k,
    float *out_ptr, size_t out_len);

int32_t pbd_cubic_w_f32_opt(
    const float *dx_ptr, size_t dx_len,
    const float *dy_ptr, size_t dy_len,
    const float *dz_ptr, size_t dz_len,
    float radius,
    float k,
    float *out_ptr, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* POSITIONBASEDDYNAMICS_RATTLE_H */
