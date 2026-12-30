#pragma once
#include <cctype>
#include "Camera.h"
#include "EffectPreview.h"
#include "ModelDocument.h"
#include "TxdReader.h"

#include <string>
#include <unordered_map>
#include <vector>

enum class ViewMode
{
    Wireframe,
    Solid,
    Material,
    Render
};

namespace Scene
{
    struct WorldLight
    {
        Vec3 position{};
        Vec3 direction{};
        Effect2D effect{};
        float intensity = 1.0f;
    };

    inline WorldLight PlacedLight(const EffectPreviewSettings& settings)
    {
        WorldLight light;
        light.position = settings.placedPosition;
        light.effect.pointLightRange = settings.placedRange;
        light.effect.color = {255, 217, 166, 255};
        return light;
    }

    inline std::string LowerAscii(std::string value)
    {
        for (char& ch : value)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        return value;
    }

    inline bool IsTransientWeaponEffectFrame(const std::string& name)
    {
        const std::string lower = LowerAscii(name);
        return lower == "gunflash" || lower == "muzzleflash" || lower == "muzzle_flash" ||
               lower == "gun_flash";
    }

    inline Vec3 TransformSurfaceNormal(const Mat4& transform, const Vec3& normal)
    {
        const Vec3 first{transform.m[0], transform.m[1], transform.m[2]};
        const Vec3 second{transform.m[4], transform.m[5], transform.m[6]};
        const Vec3 third{transform.m[8], transform.m[9], transform.m[10]};
        const Vec3 cofactorFirst = Cross(second, third);
        const Vec3 cofactorSecond = Cross(third, first);
        const Vec3 cofactorThird = Cross(first, second);
        const float determinant = Dot(first, cofactorFirst);
        Vec3 transformed = cofactorFirst * normal.x + cofactorSecond * normal.y + cofactorThird * normal.z;
        if (determinant < 0.0f)
        {
            transformed = transformed * -1.0f;
        }
        return Normalize(transformed);
    }

    inline std::string NormalizeTextureName(std::string name)
    {
        const std::size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
        {
            name.erase(0, slash + 1);
        }

        const std::size_t dot = name.find_last_of('.');
        if (dot != std::string::npos)
        {
            name.erase(dot);
        }

        return LowerAscii(name);
    }

    inline void CollectGeometryLights(const Geometry& geometry, const Mat4& transform,
                                      const EffectPreviewSettings& effectPreview,
                                      std::vector<WorldLight>& lights)
    {
        for (const Effect2D& effect : geometry.effects2d)
        {
            if (effect.type != 0)
            {
                continue;
            }

            WorldLight light{};
            light.position = TransformPoint(transform, effect.position);
            light.direction = TransformPoint(transform, effect.lookDirection) - TransformPoint(transform, {});
            light.effect = effect;
            light.intensity = EffectPreview::TimeStrength(effect, effectPreview, lights.size()) *
                              static_cast<float>(effect.color.a) / 255.0f;
            lights.push_back(std::move(light));
        }
    }

    inline const TxdTextureInfo* FindTexture(const TxdData* textureDictionary, const std::string& name)
    {
        if (textureDictionary == nullptr || name.empty())
        {
            return nullptr;
        }

        const std::string wantedName = NormalizeTextureName(name);
        for (const TxdTextureInfo& texture : textureDictionary->textures)
        {
            if (NormalizeTextureName(texture.name) == wantedName)
            {
                return &texture;
            }
        }

        return nullptr;
    }

    template <class Callback> void ForEachGeometry(const ModelData& model, Callback visit)
    {
        if (model.atomics.empty())
        {
            for (const Geometry& geometry : model.geometries)
            {
                visit(geometry, Mat4{}, false);
            }
            return;
        }
        for (const Atomic& atomic : model.atomics)
        {
            if (static_cast<size_t>(atomic.geometryIndex) >= model.geometries.size())
            {
                continue;
            }
            const Frame* frame = static_cast<size_t>(atomic.frameIndex) < model.frames.size()
                                     ? &model.frames[atomic.frameIndex]
                                     : nullptr;
            visit(model.geometries[atomic.geometryIndex], frame ? frame->worldTransform : Mat4{},
                  frame && IsTransientWeaponEffectFrame(frame->name));
        }
    }

    inline bool ShowGeometry(const Geometry& geometry, bool flash, ViewMode mode, const TxdData* dictionary)
    {
        if (!flash)
        {
            return true;
        }
        if (mode != ViewMode::Render || !dictionary)
        {
            return false;
        }
        for (const MaterialInfo& material : geometry.materials)
        {
            if (!material.textureName.empty() && FindTexture(dictionary, material.textureName))
            {
                return true;
            }
        }
        return false;
    }

    inline std::vector<WorldLight> CollectLights(const ModelData& model,
                                                 const EffectPreviewSettings& settings)
    {
        std::vector<WorldLight> lights;
        lights.reserve(model.omniLightCount);
        ForEachGeometry(model, [&](const Geometry& geometry, const Mat4& transform, bool) {
            CollectGeometryLights(geometry, transform, settings, lights);
        });
        return lights;
    }

    inline float NightWeight(const ModelDocument& document, const EffectPreviewSettings& settings)
    {
        if (settings.useGameTime && !document.vertexPaintMode)
        {
            return EffectPreview::NightBalance(settings.hour);
        }
        return document.showNightVertexColors ? 1.f : 0.f;
    }

    inline Color4 Mix(Color4 a, Color4 b, float weight)
    {
        auto channel = [weight](int first, int last) {
            return uint8_t(std::lround(first + (last - first) * weight));
        };
        return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a)};
    }

    inline const std::vector<Color4>& Prelight(const Geometry& geometry, float weight,
                                               std::vector<Color4>& mixed)
    {
        const auto size = geometry.vertices.size();
        if (weight > 0 && weight < 1 && geometry.colors.size() == size && geometry.nightColors.size() == size)
        {
            mixed.reserve(size);
            for (size_t i = 0; i < size; ++i)
            {
                mixed.push_back(Mix(geometry.colors[i], geometry.nightColors[i], weight));
            }
            return mixed;
        }
        const auto& colors = weight >= 0.5f ? geometry.nightColors : geometry.colors;
        return colors.size() == size ? colors : mixed;
    }

    inline Color4 SolidShade(const Mat4& transform, const Vec3& normal)
    {
        const Vec3 direction{0.35f, -0.45f, 0.82f};
        const float light = Dot(TransformSurfaceNormal(transform, normal), direction);
        const auto gray = static_cast<std::uint8_t>(148 + 90 * std::clamp(light, -1.f, 1.f));
        return {gray, gray, gray, 255};
    }

    inline Color4 VertexColor(const std::vector<Color4>& vertexColors, std::uint32_t index,
                              const MaterialInfo* material, ViewMode viewMode, float nightWeight,
                              bool useMissingTextureFallback)
    {
        const bool useMaterialColor = viewMode == ViewMode::Material || viewMode == ViewMode::Render;
        const bool useVertexColor = viewMode != ViewMode::Wireframe;
        auto multiplyChannel = [](std::uint8_t left, std::uint8_t right) {
            return static_cast<std::uint8_t>((static_cast<unsigned int>(left) * right + 127) / 255);
        };

        Color4 color{255, 255, 255, 255};

        if (useVertexColor && index < vertexColors.size())
        {
            color = vertexColors[index];
        }
        else if (viewMode == ViewMode::Solid)
        {
            color = Color4{190, 190, 195, 255};
        }

        if (!useMissingTextureFallback && useMaterialColor && material != nullptr)
        {
            color.r = multiplyChannel(color.r, material->color.r);
            color.g = multiplyChannel(color.g, material->color.g);
            color.b = multiplyChannel(color.b, material->color.b);
            color.a = multiplyChannel(color.a, material->color.a);
        }

        if (!useMissingTextureFallback && viewMode == ViewMode::Render)
        {
            const auto environment = Mix({255, 248, 238, 255}, {158, 170, 190, 255}, nightWeight);
            color.r = multiplyChannel(color.r, environment.r);
            color.g = multiplyChannel(color.g, environment.g);
            color.b = multiplyChannel(color.b, environment.b);
        }

        return color;
    }
}
