#pragma once
#include "ModelTypes.h"
#include <cstring>
#include <array>

namespace Col3
{
    using Bytes = std::vector<std::uint8_t>;

    template <class T> T Read(const Bytes& data, size_t offset)
    {
        T value{};
        std::memcpy(&value, data.data() + offset, sizeof(T));
        return value;
    }

    inline bool Signature(const Bytes& data)
    {
        return data.size() >= 4 && !std::memcmp(data.data(), "COL3", 4);
    }

    inline void SetName(Bytes& data, size_t offset, std::string name, bool samp)
    {
        if (samp)
        {
            name = "samp";
        }
        if (name.size() > 21)
        {
            size_t end = 21;
            while (end && (static_cast<unsigned char>(name[end]) & 0xc0) == 0x80)
            {
                --end;
            }
            name.resize(end);
        }
        std::memset(data.data() + offset + 8, 0, 22);
        std::memcpy(data.data() + offset + 8, name.data(), name.size());
        if (samp)
        {
            data[offset + 30] = data[offset + 31] = 0;
        }
    }

    inline bool Load(const Bytes& data, ModelData& model, std::string& error)
    {
        ModelData result;
        error = "Invalid COL3 mesh header, face group or vertex index.";
        if (!Signature(data))
        {
            return false;
        }
        size_t start = 0;
        while (start < data.size())
        {
            if (data[start] == 0 && std::all_of(data.begin() + start, data.end(), [](auto b) { return !b; }))
            {
                break;
            }
            if (data.size() - start < 120 || std::memcmp(data.data() + start, "COL3", 4))
            {
                return false;
            }
            const size_t size = size_t(Read<uint32_t>(data, start + 4)) + 8;
            if (size < 120 || size > data.size() - start)
            {
                return false;
            }
            const size_t end = start + size;
            const size_t count = Read<uint16_t>(data, start + 76);
            if (!count)
            {
                start = end;
                continue;
            }
            const size_t positions = start + 4 + Read<uint32_t>(data, start + 96);
            const size_t faces = start + 4 + Read<uint32_t>(data, start + 100);
            if (positions < start + 120 || positions >= faces || faces > end || count > (end - faces) / 8)
            {
                return false;
            }
            Geometry geometry;
            geometry.colStart = start;
            geometry.positionOffset = positions;
            const auto* name = reinterpret_cast<const char*>(data.data() + start + 8);
            geometry.name.assign(name, std::find(name, name + 22, '\0'));
            size_t limit = faces;
            if (Read<uint32_t>(data, start + 80) & 8)
            {
                if (limit - positions < 4)
                {
                    return false;
                }
                const auto groups = Read<uint32_t>(data, faces - 4);
                if (groups > (limit - positions - 4) / 28)
                {
                    return false;
                }
                limit -= 4 + size_t(groups) * 28;
                for (size_t i = limit; i < faces - 4; i += 28)
                {
                    const auto first = Read<uint16_t>(data, i + 24), last = Read<uint16_t>(data, i + 26);
                    if (first > last || last >= count)
                    {
                        return false;
                    }
                    geometry.colGroups.push_back(i);
                }
            }
            const size_t vertexCount = (limit - positions) / 6;
            if (!vertexCount || vertexCount > 65536)
            {
                return false;
            }
            for (size_t i = 0; i < vertexCount; ++i)
            {
                const auto xyz = Read<std::array<int16_t, 3>>(data, positions + i * 6);
                const Vec3 v{xyz[0] / 128.f, xyz[1] / 128.f, xyz[2] / 128.f};
                geometry.vertices.push_back(v);
                geometry.bounds.Expand(v);
                result.bounds.Expand(v);
            }
            for (size_t i = 0; i < count; ++i)
            {
                const auto indices = Read<std::array<uint16_t, 3>>(data, faces + i * 8);
                if (*std::max_element(indices.begin(), indices.end()) >= vertexCount)
                {
                    return false;
                }
                geometry.triangles.push_back({indices[0], indices[1], indices[2], 0});
            }
            result.geometries.push_back(std::move(geometry));
            start = end;
        }
        if (result.geometries.empty())
        {
            error = "This COL3 contains no triangle meshes.";
            return false;
        }
        result.collisionFormat = "COL3";
        result.standaloneCol3 = true;
        model = std::move(result);
        error.clear();
        return true;
    }

    inline void UpdateBounds(Bytes& bytes, const Geometry& geometry)
    {
        Bounds bounds = geometry.bounds;
        const size_t start = geometry.colStart;
        if (Read<uint32_t>(bytes, start + 72) || bytes[start + 78])
        {
            bounds.Expand(Read<Vec3>(bytes, start + 32));
            bounds.Expand(Read<Vec3>(bytes, start + 44));
        }
        const auto center = bounds.Center();
        const float values[] = {bounds.minimum.x, bounds.minimum.y, bounds.minimum.z, bounds.maximum.x,
                                bounds.maximum.y, bounds.maximum.z, center.x,         center.y,
                                center.z,         bounds.Radius()};
        std::memcpy(bytes.data() + start + 32, values, sizeof(values));
        for (size_t offset : geometry.colGroups)
        {
            Bounds group;
            const auto first = Read<uint16_t>(bytes, offset + 24), last = Read<uint16_t>(bytes, offset + 26);
            for (size_t i = first; i <= last; ++i)
            {
                const auto& face = geometry.triangles[i];
                for (auto index : {face.a, face.b, face.c})
                {
                    group.Expand(geometry.vertices[index]);
                }
            }
            std::memcpy(bytes.data() + offset, &group.minimum, 12);
            std::memcpy(bytes.data() + offset + 12, &group.maximum, 12);
        }
    }

    inline Bytes Export(const Bytes& source, const ModelData& model, const std::string& stem, bool samp)
    {
        Bytes result = source;
        for (size_t i = 0; i < model.geometries.size(); ++i)
        {
            const auto& geometry = model.geometries[i];
            auto name = geometry.name;
            if (name.empty() || name == "samp")
            {
                name = stem + (model.geometries.size() > 1 ? "_" + std::to_string(i + 1) : "");
            }
            SetName(result, geometry.colStart, name, samp);
        }
        return result;
    }
}
