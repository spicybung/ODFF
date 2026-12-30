#pragma once

#include "Scene.h"

namespace Radiosity
{
    enum class Source
    {
        Placed,
        Model,
        Both
    };

    struct Light
    {
        Vec3 position{};
        float rgb[3] = {1.0f, 0.85f, 0.65f};
        float range = 20;
        float power = 3;
        float ambient = 0.12f;
        float bounce = 0.65f;
        int samples = 16;
        bool night = false;
        Source source = Source::Placed;
        float spriteRange = 0;
    };

    struct Emitter
    {
        Vec3 position;
        Vec3 color;
        float range;
    };

    inline std::vector<Emitter> Sources(const ModelData& model, const Light& light)
    {
        std::vector<Emitter> result;
        if (light.source != Source::Model)
        {
            result.push_back({light.position, {light.rgb[0], light.rgb[1], light.rgb[2]}, light.range});
        }
        if (light.source == Source::Placed)
        {
            return result;
        }
        Scene::ForEachGeometry(model, [&](const Geometry& mesh, const Mat4& transform, bool flash) {
            if (flash)
            {
                return;
            }
            for (const auto& effect : mesh.effects2d)
            {
                const auto c = effect.color;
                if (effect.type != 0 || !c.a || !(c.r || c.g || c.b))
                {
                    continue;
                }
                const auto hours = effect.flags1 & 96u;
                if (hours && !(hours & (light.night ? 64u : 32u)))
                {
                    continue;
                }
                float range = effect.pointLightRange;
                if (range == 0 && effect.coronaSize > 0)
                {
                    range = light.spriteRange;
                }
                const auto position = TransformPoint(transform, effect.position);
                if (!std::isfinite(range) || range <= 0 || !std::isfinite(position.x) ||
                    !std::isfinite(position.y) || !std::isfinite(position.z))
                {
                    continue;
                }
                const Vec3 color{float(c.r), float(c.g), float(c.b)};
                result.push_back({position, color * (c.a / (255.f * 255.f)), range});
            }
        });
        return result;
    }

    struct Patch
    {
        Vec3 a, b, c;
        Vec3 center;
        Vec3 reflectance;
        Vec3 normal;
    };

    struct Node
    {
        Bounds bounds;
        size_t begin = 0, end = 0, left = 0, right = 0;
    };

    class Surfaces
    {
        std::vector<Node> nodes;
        std::vector<Patch> patches;

        size_t Build(size_t begin, size_t end)
        {
            Node node;
            node.begin = begin;
            node.end = end;
            for (size_t i = begin; i < end; ++i)
            {
                const auto& p = patches[i];
                node.bounds.Expand(p.a);
                node.bounds.Expand(p.b);
                node.bounds.Expand(p.c);
            }
            const auto index = nodes.size();
            nodes.push_back(node);
            if (end - begin > 8)
            {
                const auto size = node.bounds.Size();
                auto axis = size.x > size.y ? &Vec3::x : &Vec3::y;
                if (size.z > size.*axis)
                {
                    axis = &Vec3::z;
                }
                const auto middle = (begin + end) / 2;
                std::nth_element(
                    patches.begin() + begin, patches.begin() + middle, patches.begin() + end,
                    [axis](const Patch& a, const Patch& b) { return a.center.*axis < b.center.*axis; });
                nodes[index].left = Build(begin, middle);
                nodes[index].right = Build(middle, end);
            }
            return index;
        }

        const Patch* Trace(size_t index, Vec3 start, Vec3 direction, float& nearest) const
        {
            const auto& node = nodes[index];
            float low = 0, high = nearest;
            for (auto axis : {&Vec3::x, &Vec3::y, &Vec3::z})
            {
                const float a = node.bounds.minimum.*axis - start.*axis,
                            b = node.bounds.maximum.*axis - start.*axis;
                if (std::abs(direction.*axis) < 1e-9f)
                {
                    if (a > 0 || b < 0)
                    {
                        return nullptr;
                    }
                    continue;
                }
                const float t = a / (direction.*axis), u = b / (direction.*axis);
                low = std::max(low, std::min(t, u));
                high = std::min(high, std::max(t, u));
                if (low > high)
                {
                    return nullptr;
                }
            }
            if (node.left)
            {
                auto* first = Trace(node.left, start, direction, nearest);
                auto* second = Trace(node.right, start, direction, nearest);
                return second ? second : first;
            }
            const Patch* hit = nullptr;
            for (size_t i = node.begin; i < node.end; ++i)
            {
                const auto& p = patches[i];
                const Vec3 edge = p.b - p.a, side = p.c - p.a, h = Cross(direction, side);
                const float det = Dot(edge, h);
                if (std::abs(det) < 1e-10f)
                {
                    continue;
                }
                const Vec3 s = start - p.a, q = Cross(s, edge);
                const float u = Dot(s, h) / det, v = Dot(direction, q) / det;
                if (u < 0 || v < 0 || u + v > 1)
                {
                    continue;
                }
                const float t = Dot(side, q) / det;
                if (t > epsilon && t < nearest)
                {
                    nearest = t;
                    hit = &p;
                }
            }
            return hit;
        }

        float epsilon;

      public:
        explicit Surfaces(const ModelData& model)
        {
            epsilon = model.bounds.valid ? std::max(1e-5f, model.bounds.Radius() * 1e-6f) : 1e-5f;
            Scene::ForEachGeometry(model, [&](const Geometry& mesh, const Mat4& transform, bool flash) {
                if (flash)
                {
                    return;
                }
                for (const auto& f : mesh.triangles)
                {
                    if (std::max({f.a, f.b, f.c}) >= mesh.vertices.size())
                    {
                        continue;
                    }
                    const auto c = f.materialIndex < mesh.materials.size()
                                       ? mesh.materials[f.materialIndex].color
                                       : Color4{};
                    if (!c.a)
                    {
                        continue;
                    }
                    Patch patch{};
                    patch.a = TransformPoint(transform, mesh.vertices[f.a]);
                    patch.b = TransformPoint(transform, mesh.vertices[f.b]);
                    patch.c = TransformPoint(transform, mesh.vertices[f.c]);
                    patch.center = (patch.a + patch.b + patch.c) * (1.f / 3);
                    patch.reflectance = Vec3{float(c.r), float(c.g), float(c.b)} * (0.8f / 255);
                    patches.push_back(patch);
                }
            });
            Build(0, patches.size());
            for (auto& p : patches)
            {
                p.normal = Normalize(Cross(p.b - p.a, p.c - p.a));
            }
        }

        float Direct(Vec3 point, Vec3 normal, const Emitter& light) const
        {
            const Vec3 delta = light.position - point;
            float distance = Length(delta);
            if (distance >= light.range)
            {
                return 0;
            }
            if (distance <= epsilon)
            {
                return 1.f;
            }
            const auto direction = delta * (1 / distance);
            const float cosine = Dot(direction, normal);
            if (cosine <= 0)
            {
                return 0;
            }
            const float attenuation = 1 - distance / light.range;
            if (Trace(0, point + normal * epsilon, direction, distance))
            {
                return 0;
            }
            return cosine * attenuation * attenuation;
        }

        Vec3 Illuminate(Vec3 point, Vec3 normal, const std::vector<Emitter>& sources) const
        {
            Vec3 sum{};
            for (const auto& source : sources)
            {
                sum += source.color * Direct(point, normal, source);
            }
            return sum;
        }

        Vec3 Irradiance(Vec3 point, Vec3 normal, const Light& light, const std::vector<Emitter>& sources,
                        float reach) const
        {
            const auto direct = Illuminate(point, normal, sources);
            Vec3 indirect{};
            if (light.bounce > 0 && light.samples > 0)
            {
                const Vec3 right =
                    Normalize(Cross(normal, std::abs(normal.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}));
                const auto up = Cross(normal, right);
                // Sample one bounce.
                for (int i = 0; i < light.samples; ++i)
                {
                    const float r = (i + 0.5f) / light.samples, angle = 2.39996323f * i;
                    const auto dir = normal * std::sqrt(1 - r) +
                                     (right * std::cos(angle) + up * std::sin(angle)) * std::sqrt(r);
                    float distance = reach;
                    const Vec3 origin = point + normal * epsilon;
                    if (const auto* patch = Trace(0, origin, dir, distance);
                        patch && Dot(dir, patch->normal) < 0)
                    {
                        const auto incoming = Illuminate(origin + dir * distance, patch->normal, sources);
                        const auto& tint = patch->reflectance;
                        indirect += Vec3{tint.x * incoming.x, tint.y * incoming.y, tint.z * incoming.z};
                    }
                }
                indirect = indirect * (light.bounce / light.samples);
            }
            return Vec3{light.ambient, light.ambient, light.ambient} + (direct + indirect) * light.power;
        }
    };

    using Colors = std::vector<std::vector<Color4>>;

    inline Colors Bake(const ModelData& model, const Light& light)
    {
        const auto sources = Sources(model, light);
        if (sources.empty())
        {
            return {};
        }
        float reach = 0;
        for (const auto& source : sources)
        {
            reach = std::max(reach, source.range);
        }
        Surfaces scene(model);
        Colors colors(model.geometries.size());
        std::vector<std::vector<Vec3>> sums(colors.size());
        std::vector<size_t> counts(colors.size());
        Scene::ForEachGeometry(model, [&](const Geometry& mesh, const Mat4& transform, bool flash) {
            if (flash)
            {
                return;
            }
            const auto index = &mesh - model.geometries.data();
            auto& values = sums[index];
            values.resize(mesh.vertices.size());
            ++counts[index];
            std::vector<Vec3> normals(values.size());
            for (const auto& f : mesh.triangles)
            {
                if (std::max({f.a, f.b, f.c}) >= values.size())
                {
                    continue;
                }
                const auto& v = mesh.vertices;
                const auto n = Cross(v[f.b] - v[f.a], v[f.c] - v[f.a]);
                for (auto i : {f.a, f.b, f.c})
                {
                    normals[i] += n;
                }
            }
            for (size_t i = 0; i < values.size(); ++i)
            {
                const auto n = i < mesh.normals.size() ? mesh.normals[i] : normals[i];
                values[i] +=
                    scene.Irradiance(TransformPoint(transform, mesh.vertices[i]),
                                     Scene::TransformSurfaceNormal(transform, n), light, sources, reach);
            }
        });
        auto channel = [](float value) { return uint8_t(std::clamp(value, 0.f, 1.f) * 255 + 0.5f); };
        for (size_t g = 0; g < colors.size(); ++g)
        {
            const auto& mesh = model.geometries[g];
            const auto& original = light.night ? mesh.nightColors : mesh.colors;
            for (size_t i = 0; i < sums[g].size(); ++i)
            {
                const auto value = sums[g][i] * (1.f / counts[g]);
                const auto alpha = i < original.size() ? original[i].a : uint8_t(255);
                colors[g].push_back({channel(value.x), channel(value.y), channel(value.z), alpha});
            }
        }
        return colors;
    }
}
