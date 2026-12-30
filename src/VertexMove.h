#pragma once

#include "ModelDocument.h"
#include "Col3.h"
#include "RenderWareReader.h"
#include <array>
#include <cstring>
#include <deque>

class VertexMove
{
    struct Point
    {
        size_t index;
        Vec3 before;
        Vec3 after;
    };

    struct Group
    {
        size_t geometry;
        Mat4 inverse;
        std::vector<Point> points;
        std::array<float, 4> sphere;
        std::array<std::uint8_t, 40> colBounds;
        std::vector<std::array<std::uint8_t, 24>> groupBounds;
    };

    using Change = std::vector<Group>;
    Change pending;
    std::deque<Change> undo;
    std::deque<Change> redo;

    static bool Inverse(const Mat4& matrix, Mat4& inverse)
    {
        const Vec3 x{matrix.m[0], matrix.m[1], matrix.m[2]};
        const Vec3 y{matrix.m[4], matrix.m[5], matrix.m[6]};
        const Vec3 z{matrix.m[8], matrix.m[9], matrix.m[10]};
        const float determinant = Dot(x, Cross(y, z));
        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-10f)
        {
            return false;
        }
        int row = 0;
        for (const auto& v : {Cross(y, z), Cross(z, x), Cross(x, y)})
        {
            inverse.m[row] = v.x / determinant;
            inverse.m[row + 4] = v.y / determinant;
            inverse.m[row + 8] = v.z / determinant;
            ++row;
        }
        return true;
    }

    static void Apply(ModelDocument& document, const Change& change, bool forward)
    {
        for (const auto& group : change)
        {
            auto& geometry = document.model.geometries[group.geometry];
            auto* positions = document.sourceBytes.data() + geometry.positionOffset;
            for (const auto& point : group.points)
            {
                const auto& value = forward ? point.after : point.before;
                geometry.vertices[point.index] = value;
                if (document.model.standaloneCol3)
                {
                    const int16_t xyz[] = {int16_t(value.x * 128), int16_t(value.y * 128),
                                           int16_t(value.z * 128)};
                    std::memcpy(positions + 6 * point.index, xyz, sizeof(xyz));
                    continue;
                }
                const float xyz[] = {value.x, value.y, value.z};
                std::memcpy(positions + 12 * point.index, xyz, sizeof(xyz));
            }
            geometry.bounds = {};
            for (const auto& v : geometry.vertices)
            {
                geometry.bounds.Expand(v);
            }
            if (document.model.standaloneCol3)
            {
                if (forward)
                {
                    Col3::UpdateBounds(document.sourceBytes, geometry);
                }
                else
                {
                    std::memcpy(document.sourceBytes.data() + geometry.colStart + 32, group.colBounds.data(),
                                40);
                    for (size_t i = 0; i < geometry.colGroups.size(); ++i)
                    {
                        std::memcpy(document.sourceBytes.data() + geometry.colGroups[i],
                                    group.groupBounds[i].data(), 24);
                    }
                }
                continue;
            }
            const auto center = geometry.bounds.Center();
            const float sphere[] = {center.x, center.y, center.z, geometry.bounds.Radius()};
            // The bounding sphere starts 24 bytes before the vertices.
            std::memcpy(positions - 24, forward ? sphere : group.sphere.data(), sizeof(sphere));
        }
        RenderWareReader::BuildBounds(document.model);
        document.hasUnsavedChanges = true;
        document.residentProjectData = true;
    }

  public:
    bool collision = false;
    bool enabled = false;
    bool grab = false;
    int axis = 0;
    Vec2 origin{};
    float depth = 0;
    bool Active() const
    {
        return !pending.empty();
    }
    void Cancel()
    {
        pending.clear();
    }

    template <class Selection>
    bool Begin(const ModelDocument& document, const Selection& selection, Vec2 mouse, float distance,
               bool keyboard, size_t pickedGeometry, const Mat4& pickedTransform)
    {
        Cancel();
        axis = 0;
        grab = keyboard;
        origin = mouse;
        depth = distance;
        const auto& model = document.model;
        collision = model.standaloneCol3;
        Change change;
        for (size_t g = 0; g < model.geometries.size(); ++g)
        {
            const auto& geometry = model.geometries[g];
            Group group{};
            group.geometry = g;
            for (size_t i = 0; i < geometry.vertices.size(); ++i)
            {
                if (selection.IsSelected({g, i}))
                {
                    group.points.push_back({i, geometry.vertices[i], geometry.vertices[i]});
                }
            }
            if (group.points.empty())
            {
                continue;
            }
            const size_t offset = geometry.positionOffset;
            if (offset < 24 || offset > document.sourceBytes.size() ||
                geometry.vertices.size() > (document.sourceBytes.size() - offset) / (collision ? 6 : 12))
            {
                return false;
            }
            const auto* positions = document.sourceBytes.data() + offset;
            if (collision)
            {
                group.colBounds =
                    Col3::Read<std::array<uint8_t, 40>>(document.sourceBytes, geometry.colStart + 32);
                for (size_t location : geometry.colGroups)
                {
                    group.groupBounds.push_back(
                        Col3::Read<std::array<uint8_t, 24>>(document.sourceBytes, location));
                }
            }
            else
            {
                for (const auto& point : group.points)
                {
                    const float xyz[] = {point.before.x, point.before.y, point.before.z};
                    if (std::memcmp(positions + 12 * point.index, xyz, sizeof(xyz)))
                    {
                        return false;
                    }
                }
            }
            if (!collision)
            {
                std::memcpy(group.sphere.data(), positions - 24, sizeof(group.sphere));
            }
            Mat4 transform{};
            if (g == pickedGeometry)
            {
                transform = pickedTransform;
            }
            else
            {
                for (const auto& atomic : model.atomics)
                {
                    if (size_t(atomic.geometryIndex) == g && size_t(atomic.frameIndex) < model.frames.size())
                    {
                        transform = model.frames[atomic.frameIndex].worldTransform;
                        break;
                    }
                }
            }
            if (!Inverse(transform, group.inverse))
            {
                return false;
            }
            change.push_back(std::move(group));
        }
        pending = std::move(change);
        return Active();
    }

    void Translate(Vec3 delta)
    {
        for (auto& group : pending)
        {
            const Vec3 local = TransformPoint(group.inverse, delta);
            for (auto& point : group.points)
            {
                point.after = point.before + local;
                if (collision)
                {
                    for (float* value : {&point.after.x, &point.after.y, &point.after.z})
                    {
                        *value = std::clamp(std::round(*value * 128), -32768.f, 32767.f) / 128;
                    }
                }
            }
        }
    }

    void Preview(ModelDocument& document, bool moved) const
    {
        for (const auto& group : pending)
        {
            for (const auto& point : group.points)
            {
                document.model.geometries[group.geometry].vertices[point.index] =
                    moved ? point.after : point.before;
            }
        }
    }

    bool Commit(ModelDocument& document)
    {
        bool changed = false;
        for (const auto& group : pending)
        {
            for (const auto& p : group.points)
            {
                if (!std::isfinite(Length(p.after)))
                {
                    Cancel();
                    return false;
                }
                changed |= Length(p.after - p.before) > 0;
            }
        }
        if (!changed)
        {
            Cancel();
            return false;
        }
        Apply(document, pending, true);
        undo.push_back(std::move(pending));
        pending.clear();
        if (undo.size() > 32)
        {
            undo.pop_front();
        }
        redo.clear();
        return true;
    }

    bool History(ModelDocument& document, bool forward)
    {
        auto& from = forward ? redo : undo;
        auto& to = forward ? undo : redo;
        if (from.empty() || Active())
        {
            return false;
        }
        Apply(document, from.back(), forward);
        to.push_back(std::move(from.back()));
        from.pop_back();
        return true;
    }
};
