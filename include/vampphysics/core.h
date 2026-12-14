#pragma once

#include <cstdint>
#include <cmath>
#include <array>
#include <string>
#include <limits>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

namespace vampphysics {

// ---------------------------------------------------------------------------
// Fundamental types
// ---------------------------------------------------------------------------
using i8   = std::int8_t;
using i16  = std::int16_t;
using i32  = std::int32_t;
using i64  = std::int64_t;
using u8   = std::uint8_t;
using u16  = std::uint16_t;
using u32  = std::uint32_t;
using u64  = std::uint64_t;
using f32  = float;
using f64  = double;

using MaterialId = u16;
using EntityId   = u32;
using CellCoord  = i32;
using TickId     = u64;

constexpr MaterialId MATERIAL_NONE = 0;
constexpr EntityId   ENTITY_NONE   = std::numeric_limits<EntityId>::max();

// ---------------------------------------------------------------------------
// Math
// ---------------------------------------------------------------------------
struct Vec2i {
    i32 x = 0, y = 0;
    constexpr Vec2i() = default;
    constexpr Vec2i(i32 x_, i32 y_) : x(x_), y(y_) {}
    constexpr Vec2i operator+(const Vec2i& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2i operator-(const Vec2i& o) const { return {x - o.x, y - o.y}; }
    constexpr bool operator==(const Vec2i& o) const { return x == o.x && y == o.y; }
    constexpr bool operator!=(const Vec2i& o) const { return !(*this == o); }
};

struct Vec2f {
    f32 x = 0, y = 0;
    constexpr Vec2f() = default;
    constexpr Vec2f(f32 x_, f32 y_) : x(x_), y(y_) {}
    Vec2f operator+(const Vec2f& o) const { return {x + o.x, y + o.y}; }
    Vec2f operator-(const Vec2f& o) const { return {x - o.x, y - o.y}; }
    Vec2f operator-() const { return {-x, -y}; }
    Vec2f operator*(f32 s) const { return {x * s, y * s}; }
    Vec2f operator/(f32 s) const { return {x / s, y / s}; }
    f32 length() const { return std::sqrt(x * x + y * y); }
    Vec2f normalized() const { f32 l = length(); return l > 0 ? *this / l : Vec2f{0, 0}; }
};

struct Color {
    u8 r, g, b, a;
    constexpr Color(u8 r_=0, u8 g_=0, u8 b_=0, u8 a_=255) : r(r_), g(g_), b(b_), a(a_) {}
    static Color from_temperature(f32 celsius);
};

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------
constexpr f32 GRAVITY = 980.0f;          // px/s^2 (down is +y)
constexpr f32 TEMP_ABSOLUTE_ZERO = -273.15f;
constexpr f32 TEMP_WATER_FREEZE = 0.0f;
constexpr f32 TEMP_WATER_BOIL = 100.0f;
constexpr f32 TICK_DT = 1.0f / 60.0f;    // simulation tick
constexpr i32 MAX_SUBSTEPS = 8;
constexpr i32 CHUNK_SIZE = 64;           // Noita: world is split into 64x64 chunks

// Deterministic RNG (xorshift-style). One instance per chunk so that the
// simulation result does not depend on thread scheduling.
struct Rng {
    u64 s = 0x9E3779B97F4A7C15ull;
    Rng() = default;
    explicit Rng(u64 seed) { reseed(seed); }
    void reseed(u64 seed) {
        s = seed + 0x9E3779B97F4A7C15ull;
        next(); next();
    }
    u32 next() {
        u64 z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z = z ^ (z >> 31);
        return (u32)(z >> 16);
    }
    // uniform integer in [0, n)
    u32 below(u32 n) { return n ? (u32)(((u64)next() * n) >> 32) : 0; }
    // uniform integer in [lo, hi]
    i32 range(i32 lo, i32 hi) { return lo + (i32)below((u32)(hi - lo + 1)); }
    // uniform float in [0,1)
    f32 unit() { return (f32)(next() >> 8) * (1.0f / 16777216.0f); }
    bool chance(f32 p) { return unit() < p; }
    i32 sign() { return (next() & 0x10000) ? 1 : -1; }
};

// ---------------------------------------------------------------------------
// Directions
// ---------------------------------------------------------------------------
constexpr std::array<Vec2i, 9> NEIGHBORS = {{
    Vec2i{0, 0},
    Vec2i{0, 1},
    Vec2i{1, 0},
    Vec2i{0, -1},
    Vec2i{-1, 0},
    Vec2i{1, 1},
    Vec2i{-1, 1},
    Vec2i{1, -1},
    Vec2i{-1, -1},
}};

constexpr std::array<Vec2i, 4> CARDINAL = {{
    Vec2i{0, 1}, Vec2i{1, 0}, Vec2i{0, -1}, Vec2i{-1, 0}
}};

} // namespace vampphysics
