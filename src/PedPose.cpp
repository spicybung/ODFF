#include "PedPose.h"
#include "RenderWareReader.h"
#include "Scene.h"
#include <functional>

namespace PedPose
{
    using Ifp::Bytes;
    using Ifp::Reader;

    bool Compatible(const ModelDocument& document)
    {
        if (!document.loaded || document.model.standaloneCol3)
        {
            return false;
        }
        if (!document.beforePose.empty())
        {
            return true;
        }
        for (const auto& frame : document.model.frames)
        {
            if (frame.boneIds.size() >= 3)
            {
                for (const auto& mesh : document.model.geometries)
                {
                    if (mesh.skinStart)
                    {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    static Mat4 Inverse(const Mat4& m)
    {
        const Vec3 a{m.m[0], m.m[1], m.m[2]}, b{m.m[4], m.m[5], m.m[6]}, c{m.m[8], m.m[9], m.m[10]};
        const float determinant = Dot(a, Cross(b, c));
        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-10f)
        {
            throw std::runtime_error("Invalid bone transform.");
        }
        Mat4 inverse;
        int i = 0;
        for (auto row : {Cross(b, c), Cross(c, a), Cross(a, b)})
        {
            row = row * (1 / determinant);
            inverse.m[i] = row.x;
            inverse.m[i + 4] = row.y;
            inverse.m[i + 8] = row.z;
            inverse.m[i + 12] = -Dot(row, {m.m[12], m.m[13], m.m[14]});
            ++i;
        }
        return inverse;
    }

    static std::string BoneName(const std::string& text)
    {
        std::string name;
        for (unsigned char c : text)
        {
            if (std::isalnum(c))
            {
                name.push_back(char(std::tolower(c)));
            }
        }
        if (name.compare(0, 5, "bip01") == 0)
        {
            name.erase(0, 5);
        }
        return name;
    }

    static void Deform(Geometry& mesh, const Bytes& data, const std::vector<Frame>& frames,
                       const Ifp::Clip& clip, int time)
    {
        if (!mesh.skinStart || mesh.skinEnd > data.size() || mesh.skinStart > mesh.skinEnd)
        {
            throw std::runtime_error("This model needs a skinned ped mesh.");
        }
        Reader skin{data, mesh.skinStart, mesh.skinEnd};
        const auto bones = skin.Read<uint8_t>();
        const auto used = skin.Read<uint8_t>();
        skin.Skip(2 + used);
        const size_t count = mesh.vertices.size();
        const size_t indices = skin.offset;
        skin.Skip(count * 4);
        const size_t weights = skin.offset;
        skin.Skip(count * 16);
        const auto root = std::find_if(frames.begin(), frames.end(),
                                       [&](const Frame& f) { return f.boneIds.size() == bones; });
        if (!bones || root == frames.end())
        {
            throw std::runtime_error("The mesh and skeleton have different bone counts.");
        }
        std::vector<Mat4> inverseBind(bones), world(bones), matrices(bones);
        std::vector<int> slots(frames.size(), -1), nodes(bones, -1);
        for (int i = 0; i < bones; ++i)
        {
            if (!used)
            {
                skin.Skip(4);
            }
            auto& m = inverseBind[i];
            m = skin.Read<Mat4>();
            m.m[3] = m.m[7] = m.m[11] = 0;
            m.m[15] = 1;
            for (size_t j = 0; j < frames.size(); ++j)
            {
                if (root->boneIds[i] >= 0 && frames[j].boneId == root->boneIds[i])
                {
                    slots[j] = i;
                    nodes[i] = int(j);
                    break;
                }
            }
            if (nodes[i] < 0)
            {
                throw std::runtime_error("A bone is missing from this ped.");
            }
        }
        std::vector<int> state(bones);
        int matched = 0;
        std::function<void(int)> evaluate = [&](int i) {
            if (state[i] == 2)
            {
                return;
            }
            if (state[i] == 1)
            {
                throw std::runtime_error("Invalid bone hierarchy.");
            }
            state[i] = 1;
            const auto& node = frames[nodes[i]];
            const int parent = node.parentIndex < 0 ? -1 : slots.at(node.parentIndex);
            Mat4 local = Inverse(inverseBind[i]);
            if (parent >= 0)
            {
                evaluate(parent);
                local = Multiply(inverseBind[parent], local);
            }
            const auto name = BoneName(node.name);
            const auto track = std::find_if(clip.tracks.begin(), clip.tracks.end(), [&](const Ifp::Track& t) {
                return t.id >= 0 ? t.id == node.boneId : !name.empty() && name == BoneName(t.name);
            });
            if (track != clip.tracks.end())
            {
                local = Ifp::Sample(*track, float(time), local);
                ++matched;
            }
            world[i] = parent < 0 ? local : Multiply(world[parent], local);
            matrices[i] = Multiply(world[i], inverseBind[i]);
            state[i] = 2;
        };
        for (int i = 0; i < bones; ++i)
        {
            evaluate(i);
        }
        if (!matched)
        {
            throw std::runtime_error("This clip has no matching bones.");
        }
        for (size_t i = 0; i < count; ++i)
        {
            Vec3 point{}, normal{};
            float total = 0;
            for (size_t j = 0; j < 4; ++j)
            {
                const size_t slot = i * 4 + j;
                float weight;
                std::memcpy(&weight, data.data() + weights + slot * 4, 4);
                if (!std::isfinite(weight) || weight < 0)
                {
                    throw std::runtime_error("Invalid skin weight.");
                }
                if (weight == 0)
                {
                    continue;
                }
                const auto& matrix = matrices.at(data[indices + slot]);
                point += TransformPoint(matrix, mesh.vertices[i]) * weight;
                if (i < mesh.normals.size())
                {
                    normal += Scene::TransformSurfaceNormal(matrix, mesh.normals[i]) * weight;
                }
                total += weight;
            }
            if (total > 0)
            {
                mesh.vertices[i] = point * (1 / total);
                if (i < mesh.normals.size())
                {
                    mesh.normals[i] = Normalize(normal);
                }
            }
            if (!std::isfinite(Length(mesh.vertices[i])))
            {
                throw std::runtime_error("Invalid posed vertex.");
            }
        }
    }

    static void CopyEdits(const ModelData& source, ModelData& target)
    {
        for (size_t i = 0; i < target.geometries.size(); ++i)
        {
            auto& mesh = target.geometries[i];
            const auto& original = source.geometries.at(i);
            mesh.colors = original.colors;
            mesh.nightColors = original.nightColors;
            mesh.materials = original.materials;
            mesh.flags = original.flags;
        }
    }

    bool Preview(const ModelDocument& source, const Ifp::Clip& clip, int frame, bool onGround,
                 ModelData& model, std::string& error)
    {
        try
        {
            if (!Compatible(source))
            {
                throw std::runtime_error("Open a ped DFF with a skeleton.");
            }
            const Bytes& bytes = source.beforePose.empty() ? source.sourceBytes : source.beforePose;
            if (source.beforePose.empty())
            {
                model = source.model;
            }
            else
            {
                if (!RenderWareReader().LoadBytes(bytes, model, error))
                {
                    return false;
                }
                CopyEdits(source.model, model);
            }
            Bounds bounds;
            for (auto& mesh : model.geometries)
            {
                Deform(mesh, bytes, model.frames, clip, frame);
                for (auto v : mesh.vertices)
                {
                    bounds.Expand(v);
                }
            }
            if (!bounds.valid)
            {
                throw std::runtime_error("This ped has no vertices.");
            }
            const Vec3 shift =
                onGround ? Vec3{-bounds.Center().x, -bounds.Center().y, -bounds.minimum.z} : Vec3{};
            for (auto& mesh : model.geometries)
            {
                mesh.bounds = {};
                for (auto& v : mesh.vertices)
                {
                    v += shift;
                    mesh.bounds.Expand(v);
                }
            }
            for (auto& atomic : model.atomics)
            {
                atomic.frameIndex = 0;
            }
            model.frames.assign(1, Frame{});
            RenderWareReader::BuildBounds(model);
            error.clear();
            return true;
        }
        catch (const std::exception& e)
        {
            error = e.what();
            return false;
        }
    }

    static void Write32(Bytes& data, size_t offset, uint32_t value)
    {
        if (offset > data.size() || data.size() - offset < 4)
        {
            throw std::runtime_error("Incomplete DFF.");
        }
        std::memcpy(data.data() + offset, &value, 4);
    }
    static void Add32(Bytes& data, uint32_t value)
    {
        data.resize(data.size() + 4);
        Write32(data, data.size() - 4, value);
    }

    static void StaticChunks(Reader input, Bytes& out, uint32_t parent)
    {
        while (input.Left())
        {
            const auto start = input.offset;
            const auto type = input.Read<uint32_t>(), length = input.Read<uint32_t>(),
                       version = input.Read<uint32_t>();
            const size_t begin = input.offset;
            input.Skip(length);
            Reader child{input.data, begin, input.offset};
            if (parent == 3 &&
                (type == 0x116 || (type == 31 && length >= 4 && child.Read<uint32_t>() == 0x116)))
            {
                continue;
            }
            const size_t dest = out.size();
            out.insert(out.end(), input.data.begin() + start, input.data.begin() + begin);
            if (type == 14 && parent == 16)
            {
                // One root frame keeps the pose fixed when loaded as an object.
                Add32(out, 1);
                Add32(out, 60);
                Add32(out, version);
                Add32(out, 1);
                for (int j = 0; j < 12; ++j)
                {
                    Add32(out, j == 0 || j == 4 || j == 8 ? 0x3f800000 : 0);
                }
                Add32(out, 0xffffffff);
                Add32(out, 0);
                Add32(out, 3);
                Add32(out, 0);
                Add32(out, version);
            }
            else if ((parent == 16 && (type == 26 || type == 20)) || (parent == 26 && type == 15) ||
                     ((parent == 15 || parent == 20) && type == 3))
            {
                StaticChunks(child, out, type);
            }
            else
            {
                out.insert(out.end(), input.data.begin() + begin, input.data.begin() + input.offset);
                if (parent == 20 && type == 1 && length >= 4)
                {
                    Write32(out, dest + 12, 0);
                }
            }
            Write32(out, dest + 4, uint32_t(out.size() - dest - 12));
        }
    }

    static bool Install(ModelDocument& document, Bytes bytes, std::string& error)
    {
        ModelData parsed;
        if (!RenderWareReader().LoadBytes(bytes, parsed, error))
        {
            return false;
        }
        CopyEdits(document.model, parsed);
        document.model = std::move(parsed);
        document.sourceBytes = std::move(bytes);
        document.hasUnsavedChanges = true;
        document.residentProjectData = true;
        return true;
    }

    bool Apply(ModelDocument& document, const Ifp::Clip& clip, int frame, bool onGround, std::string& error)
    {
        ModelData pose;
        if (!Preview(document, clip, frame, onGround, pose, error))
        {
            return false;
        }
        try
        {
            Bytes original = document.beforePose.empty() ? document.sourceBytes : document.beforePose;
            Bytes patched = original;
            for (const auto& g : pose.geometries)
            {
                auto write = [&](size_t offset, const void* memory, size_t count) {
                    if (offset > patched.size() || count > patched.size() - offset)
                    {
                        throw std::runtime_error("Incomplete mesh.");
                    }
                    std::memcpy(patched.data() + offset, memory, count);
                };
                write(g.positionOffset, g.vertices.data(), 12 * g.vertices.size());
                if (g.normalOffset)
                {
                    write(g.normalOffset, g.normals.data(), 12 * g.normals.size());
                }
                const Vec3 c = g.bounds.Center();
                const float sphere[] = {c.x, c.y, c.z, g.bounds.Radius()};
                write(g.positionOffset - 24, sphere, sizeof(sphere));
            }
            Reader root{patched, 0, patched.size()};
            if (root.Read<uint32_t>() != 16)
            {
                throw std::runtime_error("Expected a DFF clump.");
            }
            const auto length = root.Read<uint32_t>();
            root.Skip(4);
            root.Skip(length);
            Bytes out(patched.begin(), patched.begin() + 12);
            StaticChunks({patched, 12, root.offset}, out, 16);
            Write32(out, 4, uint32_t(out.size() - 12));
            out.insert(out.end(), patched.begin() + root.offset, patched.end());
            if (!Install(document, std::move(out), error))
            {
                return false;
            }
            document.beforePose = std::move(original);
            return true;
        }
        catch (const std::exception& e)
        {
            error = e.what();
            return false;
        }
    }

    bool Restore(ModelDocument& document, std::string& error)
    {
        if (document.beforePose.empty())
        {
            return false;
        }
        if (!Install(document, document.beforePose, error))
        {
            return false;
        }
        document.beforePose.clear();
        return true;
    }
}
