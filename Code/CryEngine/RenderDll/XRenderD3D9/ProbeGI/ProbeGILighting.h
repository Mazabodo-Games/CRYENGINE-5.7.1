// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "ProbeGIMath.h"
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace ProbeGI
{
enum class LightingChange { None, Refresh, Reset };

// This CPU-only identity is independent from light order or GPU buffer indices.
struct TrackedLight
{
    uint64_t id = 0;
    uint32_t type = 0, castsShadow = 1;
    Vec3 position, direction, radiance;
    float range = 0, cosInner = 0, cosOuter = 0;
    float attenuationBulbSize = 0; // Code Modification - Probe Light Attenuation: Shape changes invalidate old bounces.
};

class LightingTracker
{
public:
    void Reset() { m_initialized = false; m_previous.clear(); }

    LightingChange Observe(std::vector<TrackedLight> lights, Vec3 skyUpper, Vec3 skyLower)
    {
        std::sort(lights.begin(), lights.end(), [](const TrackedLight& a, const TrackedLight& b)
        { return a.id < b.id; });
        for (size_t i = 0; i < lights.size(); ++i)
        {
            const TrackedLight& light = lights[i];
            if (!light.id || (i && light.id == lights[i-1].id) || !IsFinite(light.position) ||
                !IsFinite(light.direction) || !IsFinite(light.radiance) || !std::isfinite(light.range) ||
                !std::isfinite(light.cosInner) || !std::isfinite(light.cosOuter) ||
                !std::isfinite(light.attenuationBulbSize)) // Code Modification - Probe Light Attenuation
            {
                // Invalid identity/data cannot justify reusing a previous solution.
                Reset();
                return LightingChange::Reset;
            }
        }
        if (!IsFinite(skyUpper) || !IsFinite(skyLower))
        { Reset(); return LightingChange::Reset; }
        LightingChange change = m_initialized ? LightingChange::None : LightingChange::Reset;
        if (m_initialized)
        {
            size_t oldIndex = 0, newIndex = 0;
            while (oldIndex < m_previous.size() || newIndex < lights.size())
            {
                if (oldIndex == m_previous.size())
                { if (Power(lights[newIndex++].radiance) > 0) Promote(change, LightingChange::Refresh); continue; }
                if (newIndex == lights.size())
                { if (Power(m_previous[oldIndex++].radiance) > 0) Promote(change, LightingChange::Reset); continue; }
                const TrackedLight& before = m_previous[oldIndex]; const TrackedLight& after = lights[newIndex];
                if (before.id < after.id)
                { if (Power(before.radiance) > 0) Promote(change, LightingChange::Reset); ++oldIndex; continue; }
                if (after.id < before.id)
                { if (Power(after.radiance) > 0) Promote(change, LightingChange::Refresh); ++newIndex; continue; }
                if (!Same(before, after))
                {
                    bool reset = before.type != after.type || before.castsShadow != after.castsShadow ||
                        before.attenuationBulbSize != after.attenuationBulbSize || // Code Modification - Probe Light Attenuation
                        Disappeared(before.radiance, after.radiance);
                    const float scale = std::max(1.0f, std::max(before.range, after.range) * 0.5f);
                    // Small continuous motion keeps the feedback solution. A
                    // teleport or abrupt cone reversal is a discontinuity.
                    reset = reset || LengthSquared(after.position - before.position) > scale * scale;
                    if ((before.type == 0 || before.type == 2) &&
                        LengthSquared(before.direction) > 1.0e-12f && LengthSquared(after.direction) > 1.0e-12f)
                        reset = reset || Dot(Normalize(before.direction), Normalize(after.direction)) < 0.5f;
                    Promote(change, reset ? LightingChange::Reset : LightingChange::Refresh);
                }
                ++oldIndex; ++newIndex;
            }
            if (!Same(skyUpper, m_skyUpper) || !Same(skyLower, m_skyLower))
                Promote(change, Disappeared(m_skyUpper, skyUpper) || Disappeared(m_skyLower, skyLower)
                    ? LightingChange::Reset : LightingChange::Refresh);
        }
        m_previous = std::move(lights);
        m_skyUpper = skyUpper; m_skyLower = skyLower; m_initialized = true;
        return change;
    }

private:
    static float Power(Vec3 color) { return std::max(0.0f, std::max(color.x, std::max(color.y, color.z))); }
    static bool Disappeared(Vec3 before, Vec3 after)
    {
        const float oldPower = Power(before), newPower = Power(after);
        // The cache can lag far behind a gradual fade. Exact off must reject
        // that history even when the immediately preceding source was dim.
        return (oldPower > 0 && newPower == 0) ||
            (oldPower > 1.0e-6f && newPower <= std::max(1.0e-7f, oldPower * 0.05f));
    }
    static bool Same(Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
    static bool Same(const TrackedLight& a, const TrackedLight& b)
    {
        return a.id == b.id && a.type == b.type && a.castsShadow == b.castsShadow &&
            Same(a.position, b.position) && Same(a.direction, b.direction) && Same(a.radiance, b.radiance) &&
            a.range == b.range && a.cosInner == b.cosInner && a.cosOuter == b.cosOuter &&
            a.attenuationBulbSize == b.attenuationBulbSize; // Code Modification - Probe Light Attenuation
    }
    static void Promote(LightingChange& current, LightingChange change)
    { if (static_cast<int>(change) > static_cast<int>(current)) current = change; }
    std::vector<TrackedLight> m_previous;
    Vec3 m_skyUpper, m_skyLower;
    bool m_initialized = false;
};
}
