#pragma once

#include <array>
#include <optional>

namespace lucent::rotation {

// Row-major 3x3 matrix.
using Matrix3 = std::array<std::array<double, 3>, 3>;

// The matrix `t` of the way from `from` to `to`: the rotation of each polar decomposition (M = Q *
// S) slerped along the shorter arc, the symmetric stretch blended linearly. Nothing when either
// matrix is singular or one is a mirror and the other a rotation, since no turn leads between them.
std::optional<Matrix3> between(const Matrix3 &from, const Matrix3 &to, double t);

// The inverse of `m`; nothing when it is singular.
std::optional<Matrix3> inverse(const Matrix3 &m);

using Vector3 = std::array<double, 3>;

// A view rotation looking along `forward`: rows across (up x forward), then forward x across, then
// forward, each of unit length. Nothing when `forward` is zero or parallel to `up`.
std::optional<Matrix3> look_along(const Vector3 &forward, const Vector3 &up);

} // namespace lucent::rotation
