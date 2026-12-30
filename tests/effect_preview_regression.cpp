#include "EffectPreview.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

void Require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

bool Near(float first, float second)
{
    return std::abs(first - second) < 0.0001f;
}

int main()
{
    try
    {
        Effect2D effect;
        effect.color = {255, 64, 32, 128};
        effect.coronaSize = 0.5f;
        effect.coronaFarClip = 100.0f;
        effect.pointLightRange = 10.0f;
        effect.flags1 = 64;
        EffectPreviewSettings settings;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 1.0f), "Inspection hid a night-only light.");
        settings.useGameTime = true;
        settings.hour = 12;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 0.0f), "Clock did not hide a night-only light at noon.");
        settings.hour = 6.5f;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 0.5f), "Dawn fade mismatch.");
        settings.hour = 20.5f;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 0.5f), "Dusk fade mismatch.");
        settings.hour = 23;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 1.0f), "Night-only light missing at night.");
        effect.flags1 = 32 | 64;
        settings.hour = 12;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 1.0f), "Day-and-night light hidden.");
        effect.showMode = 7;
        settings.animate = true;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 1.0f), "Traffic light mode was replaced with an invented cycle.");
        effect.showMode = 3;
        settings.elapsedSeconds = 0.1;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 0.0f), "4X flash off phase incorrect.");
        settings.elapsedSeconds = 0.6;
        Require(Near(EffectPreview::TimeStrength(effect, settings, 0), 1.0f), "4X flash on phase incorrect.");
        std::cout << "PASS: independent inspection clock, authored day/night fades, flash phase, traffic preservation\n";

        effect.flags1 = 0;
        effect.showMode = 0;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {50, 0, 0}), 1), "Far fade begins too soon.");
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {75, 0, 0}), 0.5f), "Far distance fade mismatch.");
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {100, 0, 0}), 0), "Far clip was ignored.");
        effect.flags1 = 16;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {34, 0, 0}), 0), "Long-distance corona visible too close.");
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {42.5f, 0, 0}), 0.5f), "Long-distance transition mismatch.");
        effect.flags1 = 8;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {1, 0, 0}), 0), "Without-corona flag ignored.");
        Require(Near(EffectPreview::PointLightAttenuation(effect, 5), 0.25f), "Corona flag incorrectly changed point light range.");
        effect.flags1 = 0;
        effect.flags2 = 1;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {}, {1, 0, 1}), 0), "Below-only corona visible from above.");
        Require(EffectPreview::CoronaVisibility(effect, {}, {}, {1, 0, -1}) > 0, "Below-only corona invisible from below.");
        effect.flags2 = 8;
        effect.hasLookDirection = true;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {-1, 0, 0}, {1, 0, 0}), 0), "World look direction ignored.");
        Require(EffectPreview::CoronaVisibility(effect, {}, {1, 0, 0}, {1, 0, 0}) > 0, "Facing directional corona hidden.");
        effect.color.a = 0;
        Require(Near(EffectPreview::CoronaVisibility(effect, {}, {1, 0, 0}, {1, 0, 0}), 0), "Zero authored alpha was overridden.");
        effect.pointLightRange = std::numeric_limits<float>::quiet_NaN();
        Require(Near(EffectPreview::PointLightAttenuation(effect, 1), 0), "Invalid point light range was accepted.");
        std::cout << "PASS: per-effect distance, below/direction/without-corona flags, independent point range and zero alpha\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
}
