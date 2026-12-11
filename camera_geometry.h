#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace photo_mode {

struct Vector {
    double x;
    double y;
    double z;
};

inline Vector operator+(Vector a, Vector b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vector operator-(Vector a, Vector b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vector operator*(Vector value, double factor) {
    return {value.x * factor, value.y * factor, value.z * factor};
}
inline double dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline double axis_response(double value, double dead_zone) {
    const double magnitude = std::clamp((std::abs(value) - dead_zone) / (1.0 - dead_zone), 0.0, 1.0);
    return std::copysign(magnitude * (0.35 + 0.65 * magnitude), value);
}

struct Basis {
    Vector right;
    Vector forward;
    Vector up;

    bool is_rotation() const {
        constexpr double tolerance = 0.005;
        return std::abs(dot(right, right) - 1.0) < tolerance
            && std::abs(dot(forward, forward) - 1.0) < tolerance
            && std::abs(dot(up, up) - 1.0) < tolerance
            && std::abs(dot(right, forward)) < tolerance
            && std::abs(dot(right, up)) < tolerance
            && std::abs(dot(forward, up)) < tolerance;
    }
};

struct PackedPosition {
    float x;
    float y;
    float z;
    std::uint32_t cells;

    Vector world() const {
        const auto cell_x = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(cells));
        const auto cell_y = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(cells >> 16));
        return {x + cell_x * 32.0, y + cell_y * 32.0, z};
    }

    static std::optional<PackedPosition> pack(Vector position) {
        const double cell_x = std::trunc(position.x / 32.0);
        const double cell_y = std::trunc(position.y / 32.0);
        if (!(cell_x >= -32768.0 && cell_x <= 32767.0 && cell_y >= -32768.0 && cell_y <= 32767.0)
            || !std::isfinite(position.z)) {
            return std::nullopt;
        }
        const auto low = static_cast<std::uint16_t>(static_cast<std::int16_t>(cell_x));
        const auto high = static_cast<std::uint16_t>(static_cast<std::int16_t>(cell_y));
        return PackedPosition{static_cast<float>(position.x - cell_x * 32.0),
            static_cast<float>(position.y - cell_y * 32.0), static_cast<float>(position.z),
            low | (static_cast<std::uint32_t>(high) << 16)};
    }
};
static_assert(sizeof(PackedPosition) == 16);

struct CameraInput {
    Vector movement;
    double yaw;
    double pitch;
    double zoom;
    double roll;
};

class FreeCamera {
public:
    FreeCamera(Vector lens, const Basis& native_basis)
        : lens_(lens), yaw_(std::atan2(native_basis.forward.x, native_basis.forward.y)),
          pitch_(std::asin(std::clamp(native_basis.forward.z, -1.0, 1.0))) {}

    Basis advance(const Basis& native_basis, const CameraInput& input, double dt, double speed) {
        constexpr double turn = 2.0 * std::numbers::pi;
        constexpr double degrees = std::numbers::pi / 180.0;
        const double seconds = std::clamp(dt, 0.0, 0.1);
        yaw_ = std::remainder(yaw_ + input.yaw * (90.0 * degrees * seconds), turn);
        pitch_ = std::remainder(pitch_ + input.pitch * (70.0 * degrees * seconds), turn);
        roll_ = std::remainder(roll_ + input.roll * (34.0 * degrees * seconds), turn);

        const auto upright = level_basis(yaw_, pitch_);
        const auto native_level = level_basis(std::atan2(native_basis.forward.x, native_basis.forward.y),
            std::asin(std::clamp(native_basis.forward.z, -1.0, 1.0)));
        const double roll = roll_ + std::atan2(dot(native_basis.right, native_level.up),
            dot(native_basis.right, native_level.right));
        const double sin_roll = std::sin(roll);
        const double cos_roll = std::cos(roll);
        const Basis basis{upright.right * cos_roll + upright.up * sin_roll, upright.forward,
            upright.up * cos_roll - upright.right * sin_roll};
        const auto motion = input.movement * (1.0 / std::max(1.0, std::sqrt(dot(input.movement, input.movement))));
        const Vector velocity = basis.right * (motion.x * 4.0)
            + basis.forward * (motion.y * 6.0) + Vector{0.0, 0.0, motion.z * 2.6};
        lens_ = lens_ + velocity * (seconds * speed);
        zoom_ = std::clamp(zoom_ + input.zoom * seconds * speed * 0.58, -1.2, 3.0);
        return basis;
    }

    Vector position() const { return lens_; }
    float fov(float stock) const {
        if (zoom_ == 0 || !std::isfinite(stock) || stock <= 0) return stock;
        return std::clamp(static_cast<float>(stock * std::exp(-zoom_)), 2.25f, 110.0f);
    }

private:
    static Basis level_basis(double yaw, double pitch) {
        const double sy = std::sin(yaw), cy = std::cos(yaw);
        const double sp = std::sin(pitch), cp = std::cos(pitch);
        return {{cy, -sy, 0.0}, {sy * cp, cy * cp, sp}, {-sy * sp, -cy * sp, cp}};
    }

    Vector lens_;
    double yaw_;
    double pitch_;
    double zoom_{};
    double roll_{};
};

}  // namespace photo_mode
