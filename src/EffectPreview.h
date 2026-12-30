#pragma once

#include "ModelTypes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

struct EffectPreviewSettings
{
    bool useGameTime = false;
    float hour = 12.0f;
    bool animate = false;
    double elapsedSeconds = 0.0;
    Vec3 placedPosition{};
    float placedRange = 0;
};

namespace EffectPreview
{
    inline float PointLightAttenuation(const Effect2D& effect, float distance)
    {
        if (!std::isfinite(effect.pointLightRange) || effect.pointLightRange <= 0.0f ||
            !std::isfinite(distance) || distance < 0.0f || distance >= effect.pointLightRange)
        {
            return 0.0f;
        }
        const float strength = 1.0f - distance / effect.pointLightRange;
        return strength * strength;
    }

    inline float NightBalance(float hour)
    {
        if (!std::isfinite(hour))
        {
            hour = 12.0f;
        }
        hour = std::fmod(hour, 24.0f);
        if (hour < 0.0f)
        {
            hour += 24.0f;
        }
        if (hour < 6.0f || hour >= 21.0f)
        {
            return 1.0f;
        }
        if (hour < 7.0f)
        {
            return 7.0f - hour;
        }
        if (hour < 20.0f)
        {
            return 0.0f;
        }
        return hour - 20.0f;
    }

    inline float TimeStrength(const Effect2D& effect, const EffectPreviewSettings& settings,
                              std::size_t index)
    {
        float strength = 1.0f;
        if (settings.useGameTime)
        {
            const bool day = (effect.flags1 & 32u) != 0;
            const bool night = (effect.flags1 & 64u) != 0;
            if (day != night)
            {
                const float balance = NightBalance(settings.hour);
                strength = night ? balance : 1.0f - balance;
            }
            else if (!day)
            {
                strength = 0.0f;
            }
        }
        if (!settings.animate || strength <= 0.0f)
        {
            return strength;
        }

        const double seconds =
            std::isfinite(settings.elapsedSeconds) ? std::max(0.0, settings.elapsedSeconds) : 0.0;
        const auto milliseconds = static_cast<std::uint32_t>(std::fmod(seconds * 1000.0, 4294967296.0));
        const auto frame = static_cast<std::uint32_t>(std::fmod(seconds * 60.0, 4294967296.0));
        const auto effectIndex = static_cast<std::uint32_t>(index);
        const std::uint32_t seed = effectIndex * 27034u + 43861u;
        if (effect.showMode >= 3 && effect.showMode <= 5)
        {
            const std::uint32_t shift = effect.showMode - 3;
            const std::uint32_t phase = milliseconds + effectIndex * (128u << shift);
            if ((phase & (512u << shift)) == 0)
            {
                strength = 0.0f;
            }
        }
        else if (effect.showMode == 1 || effect.showMode == 2 ||
                 (effect.showMode == 6 && (seed & 255u) <= 16u))
        {
            if (((milliseconds ^ seed) & 0x60u) == 0 && ((seed ^ (milliseconds / 4096u)) & 3u) == 0)
            {
                strength = 0.0f;
            }
        }

        if ((effect.flags1 & 128u) != 0)
        {
            const std::uint32_t variation = (frame * 1103515245u + seed) >> 16;
            strength *= 1.0f - static_cast<float>(variation & 31u) * 0.012f;
        }
        if ((effect.flags2 & 2u) != 0 && ((frame + seed) & 3u) != 0)
        {
            strength = 0.0f;
        }
        if ((effect.flags2 & 16u) != 0)
        {
            const std::uint32_t phase = (frame + seed) & 63u;
            if (phase == 1)
            {
                strength *= 0.5f;
            }
            else if (phase != 0)
            {
                strength = 0.0f;
            }
        }
        return strength;
    }

    inline float CoronaVisibility(const Effect2D& effect, const Vec3& worldPosition,
                                  const Vec3& worldDirection, const Vec3& cameraPosition)
    {
        if (!std::isfinite(effect.coronaSize) || effect.coronaSize <= 0.0f || (effect.flags1 & 8u) != 0 ||
            effect.color.a == 0)
        {
            return 0.0f;
        }
        const Vec3 toCamera = cameraPosition - worldPosition;
        const float distance = Length(toCamera);
        if (!std::isfinite(distance))
        {
            return 0.0f;
        }
        if ((effect.flags2 & 1u) != 0 && cameraPosition.z > worldPosition.z)
        {
            return 0.0f;
        }
        if ((effect.flags2 & 8u) != 0 && effect.hasLookDirection && Dot(worldDirection, toCamera) < 0.0f)
        {
            return 0.0f;
        }
        float strength = 1.0f;
        const float farClip = effect.coronaFarClip;
        if (std::isfinite(farClip) && farClip > 0.0f)
        {
            strength *= std::clamp(2.0f * (farClip - distance) / farClip, 0.0f, 1.0f);
        }
        if ((effect.flags1 & 16u) != 0)
        {
            strength *= std::clamp((distance - 35.0f) / 15.0f, 0.0f, 1.0f);
        }
        return strength;
    }
}
