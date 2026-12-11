// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ProbeGI
{
struct Vec2
{
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float a, float b) : x(a), y(b) {}
};

struct Vec3
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float a, float b, float c) : x(a), y(b), z(c) {}
    Vec3 operator+(Vec3 b) const { return Vec3(x + b.x, y + b.y, z + b.z); }
    Vec3 operator-(Vec3 b) const { return Vec3(x - b.x, y - b.y, z - b.z); }
    Vec3 operator*(float s) const { return Vec3(x * s, y * s, z * s); }
    Vec3 operator/(float s) const { return Vec3(x / s, y / s, z / s); }
};

inline float Dot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline float LengthSquared(Vec3 v) { return Dot(v, v); }
inline float Length(Vec3 v) { return std::sqrt(LengthSquared(v)); }
inline bool IsFinite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
inline Vec3 Normalize(Vec3 v)
{
    const float d = LengthSquared(v);
    return d > 1.0e-20f && std::isfinite(d) ? v / std::sqrt(d) : Vec3(0, 0, 1);
}
inline float Clamp(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }
inline float SignNotZero(float x) { return x >= 0.0f ? 1.0f : -1.0f; }

// Coordinates cover [-1, 1]. The lower hemisphere folds across the diamond.
inline Vec2 OctEncode(Vec3 direction)
{
    const Vec3 n = Normalize(direction);
    const float inv = 1.0f / (std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z));
    Vec2 p(n.x * inv, n.y * inv);
    if (n.z < 0.0f)
        p = Vec2((1.0f - std::fabs(p.y)) * SignNotZero(p.x),
                 (1.0f - std::fabs(p.x)) * SignNotZero(p.y));
    return p;
}
inline Vec3 OctDecode(Vec2 p)
{
    Vec3 n(p.x, p.y, 1.0f - std::fabs(p.x) - std::fabs(p.y));
    const float t = Clamp(-n.z, 0.0f, 1.0f);
    n.x += n.x >= 0.0f ? -t : t;
    n.y += n.y >= 0.0f ? -t : t;
    return Normalize(n);
}

// These functions match the GPU atlas and ray parameterization. Unlike the
// standard octahedral functions above, equal square areas subtend equal solid
// angles, so uniform texel samples do not require a varying sampling PDF.
inline Vec3 DirectionFromEqualAreaUV(Vec2 uv)
{
    constexpr float pi = 3.14159265358979323846f;
    const Vec2 q(uv.x*2 - 1, uv.y*2 - 1);
    const float d = 1 - std::fabs(q.x) - std::fabs(q.y);
    const float r = 1 - std::fabs(d);
    const float angle = r > 1.0e-12f ? pi*0.25f*((std::fabs(q.y)-std::fabs(q.x))/r + 1) : 0;
    const float radius = r*std::sqrt(std::max(2-r*r, 0.0f));
    return Vec3(radius*std::cos(angle)*SignNotZero(q.x),
                radius*std::sin(angle)*SignNotZero(q.y), SignNotZero(d)*(1-r*r));
}
inline Vec2 EqualAreaUVFromDirection(Vec3 direction)
{
    constexpr float pi = 3.14159265358979323846f;
    const Vec3 n = Normalize(direction);
    const float r = std::sqrt(Clamp(1-std::fabs(n.z), 0, 1));
    const float angle = std::atan2(std::fabs(n.y), std::max(std::fabs(n.x), 1.0e-20f))*(2/pi);
    Vec2 q(r*(1-angle), r*angle);
    if (n.z < 0) q = Vec2(1-q.y, 1-q.x);
    return Vec2(q.x*SignNotZero(n.x)*0.5f+0.5f, q.y*SignNotZero(n.y)*0.5f+0.5f);
}

// CPU reference for the GPU's per-cell stratified ray pattern. The open
// 16-bit interval prevents float rounding from moving a ray to another bin.
inline uint32_t MixRayBits(uint32_t value)
{
    value ^= value >> 16u;
    value *= 0x7feb352du;
    value ^= value >> 15u;
    value *= 0x846ca68bu;
    return value ^ (value >> 16u);
}
inline Vec2 RaySampleUV(uint32_t rayIndex, uint32_t resolution, uint32_t slot,
                        uint32_t generation, uint32_t frame, bool jitter = true)
{
    Vec2 offset(0.5f, 0.5f);
    if (jitter)
    {
        const uint32_t seed = MixRayBits(slot ^ MixRayBits(generation + 0x9e3779b9u)
            ^ MixRayBits(frame + 0x85ebca6bu));
        const uint32_t x = MixRayBits(seed ^ (rayIndex * 0x9e3779b9u));
        const uint32_t y = MixRayBits(x ^ 0x68bc21ebu);
        offset = Vec2((float(x & 65535u) + 0.5f) / 65536.0f,
                      (float(y & 65535u) + 0.5f) / 65536.0f);
    }
    return Vec2((float(rayIndex % resolution) + offset.x) / float(resolution),
                (float(rayIndex / resolution) + offset.y) / float(resolution));
}
inline uint32_t PositiveModulo(int32_t value, uint32_t modulus)
{
    const int64_t m = static_cast<int64_t>(modulus);
    const int64_t r = static_cast<int64_t>(value) % m;
    return static_cast<uint32_t>(r < 0 ? r + m : r);
}

struct Moments { float mean = 0, meanSquared = 0; };

// Distances and both moments must use the same unit and normalization scale.
inline float VisibilityWeight(float distance, Moments moments, float minimum = 0.05f)
{
    if (distance <= moments.mean)
        return 1.0f;
    const float variance = std::max(moments.meanSquared - moments.mean * moments.mean, 1.0e-6f);
    const float delta = distance - moments.mean;
    const float p = variance / (variance + delta * delta);
    return std::max(Clamp(minimum, 0.0f, 1.0f), p * p * p);
}
inline float CrushWeight(float weight, float threshold = 0.2f)
{
    const float w = std::max(weight, 0.0f);
    return w < threshold && threshold > 0 ? w*w*w / (threshold*threshold) : w;
}
inline float WrappedNormalWeight(Vec3 normal, Vec3 towardProbe)
{
    const float w = Clamp((Dot(Normalize(normal), Normalize(towardProbe)) + 1.0f) * 0.5f, 0.0f, 1.0f);
    return w*w + 0.2f;
}

// The field stores E/pi. A Lambertian surface multiplies the result by albedo
// exactly once. Nonlinear interpolation reduces bright-probe light bleeding.
class IrradianceAccumulator
{
public:
    void Add(Vec3 irradianceOverPi, float weight)
    {
        if (!(weight > 0) || !std::isfinite(weight) || !IsFinite(irradianceOverPi)) return;
        m_sum = m_sum + Vec3(std::sqrt(std::max(irradianceOverPi.x, 0.0f)),
                            std::sqrt(std::max(irradianceOverPi.y, 0.0f)),
                            std::sqrt(std::max(irradianceOverPi.z, 0.0f))) * weight;
        m_weight += weight;
    }
    Vec3 Resolve() const
    {
        if (!(m_weight > 1.0e-12f)) return Vec3();
        const Vec3 x = m_sum / m_weight;
        return Vec3(x.x*x.x, x.y*x.y, x.z*x.z);
    }
    float Weight() const { return m_weight; }
private:
    Vec3 m_sum;
    float m_weight = 0;
};
}
