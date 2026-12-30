#pragma once

#include "MathTypes.h"
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>

namespace Ifp
{
    using Bytes = std::vector<uint8_t>;

    class Reader
    {
      public:
        const Bytes& data;
        size_t offset;
        size_t end;
        size_t Left() const
        {
            return end - offset;
        }
        void Skip(size_t count)
        {
            if (count > Left())
            {
                throw std::runtime_error("The animation file ends early.");
            }
            offset += count;
        }
        template <class T> T Read()
        {
            T value;
            Skip(sizeof(T));
            std::memcpy(&value, data.data() + offset - sizeof(T), sizeof(T));
            return value;
        }
        std::string Text(size_t length)
        {
            Skip(length);
            const char* start = reinterpret_cast<const char*>(data.data() + offset - length);
            return {start, std::find(start, start + length, '\0')};
        }
        Reader Chunk(const std::string& expected)
        {
            if (Text(4) != expected)
            {
                throw std::runtime_error("Expected " + expected + " in the IFP.");
            }
            const size_t length = Read<uint32_t>();
            const auto begin = offset;
            Skip(length);
            Skip(std::min((4 - length % 4) % 4, Left()));
            return {data, begin, begin + length};
        }
    };

    struct Key
    {
        std::array<float, 4> q{};
        Vec3 translation{};
        float time = 0;
    };
    struct Track
    {
        int id = -1;
        std::string name;
        bool moves = false;
        std::vector<Key> keys;
    };
    struct Clip
    {
        std::string name;
        std::vector<Track> tracks;
        int last = 0;
    };

    inline void Append(Clip& clip, Track& track, Key key)
    {
        float length = 0;
        for (auto v : key.q)
        {
            length += v * v;
        }
        if (!std::isfinite(length) || length < 1e-10f || !std::isfinite(Length(key.translation)) ||
            !std::isfinite(key.time) || key.time < 0 || key.time > 1000000)
        {
            throw std::runtime_error("Invalid key in " + clip.name);
        }
        for (auto& v : key.q)
        {
            v /= std::sqrt(length);
        }
        if (!track.keys.empty() && key.time < track.keys.back().time)
        {
            throw std::runtime_error("Frames are out of order in " + clip.name);
        }
        track.keys.push_back(key);
        clip.last = std::max(clip.last, int(std::lround(key.time)));
    }

    inline void ReadSa(Reader& file, std::vector<Clip>& clips)
    {
        file.Skip(24);
        const auto count = file.Read<uint32_t>();
        for (uint32_t i = 0; i < count; ++i)
        {
            Clip clip;
            clip.name = file.Text(24);
            const auto bones = file.Read<uint32_t>();
            file.Skip(8);
            for (uint32_t b = 0; b < bones; ++b)
            {
                Track track;
                track.name = file.Text(24);
                const auto type = file.Read<uint32_t>();
                const auto frames = file.Read<uint32_t>();
                track.id = file.Read<int32_t>();
                if (type != 3 && type != 4)
                {
                    throw std::runtime_error("Unknown SA animation track.");
                }
                track.moves = type == 4;
                for (uint32_t k = 0; k < frames; ++k)
                {
                    Key key;
                    for (float& v : key.q)
                    {
                        v = file.Read<int16_t>() / 4096.f;
                    }
                    key.time = float(file.Read<uint16_t>());
                    if (track.moves)
                    {
                        key.translation = {file.Read<int16_t>() / 1024.f, file.Read<int16_t>() / 1024.f,
                                           file.Read<int16_t>() / 1024.f};
                    }
                    Append(clip, track, key);
                }
                if (!track.keys.empty())
                {
                    clip.tracks.push_back(std::move(track));
                }
            }
            if (!clip.tracks.empty())
            {
                clips.push_back(std::move(clip));
            }
        }
    }

    inline void ReadAnpk(Reader& file, std::vector<Clip>& clips)
    {
        auto info = file.Chunk("INFO");
        const auto count = info.Read<uint32_t>();
        for (uint32_t i = 0; i < count; ++i)
        {
            Clip clip;
            auto name = file.Chunk("NAME");
            clip.name = name.Text(name.Left());
            auto animation = file.Chunk("DGAN");
            auto header = animation.Chunk("INFO");
            const auto bones = header.Read<uint32_t>();
            for (uint32_t i = 0; i < bones; ++i)
            {
                auto channel = animation.Chunk("CPAN");
                auto bone = channel.Chunk("ANIM");
                Track track;
                track.name = bone.Text(28);
                const auto count = bone.Read<uint32_t>();
                bone.Skip(8);
                if (bone.Left() == 4)
                {
                    track.id = bone.Read<int32_t>();
                }
                if (!count)
                {
                    continue;
                }
                auto peek = channel;
                const auto type = peek.Text(4);
                if (type != "KR00" && type != "KRT0" && type != "KRTS")
                {
                    throw std::runtime_error("Unknown ANPK track.");
                }
                auto values = channel.Chunk(type);
                track.moves = type != "KR00";
                for (uint32_t k = 0; k < count; ++k)
                {
                    Key key;
                    for (auto& v : key.q)
                    {
                        v = values.Read<float>();
                    }
                    key.q[3] = -key.q[3];
                    if (track.moves)
                    {
                        key.translation = values.Read<Vec3>();
                    }
                    if (type == "KRTS")
                    {
                        values.Skip(12);
                    }
                    key.time = values.Read<float>() * 30.f;
                    Append(clip, track, key);
                }
                clip.tracks.push_back(std::move(track));
            }
            if (!clip.tracks.empty())
            {
                clips.push_back(std::move(clip));
            }
        }
    }

    inline bool Load(const std::filesystem::path& path, std::vector<Clip>& result, std::string& error)
    {
        try
        {
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            const auto length = input.tellg();
            if (length < 8 || length > 256 * 1024 * 1024)
            {
                throw std::runtime_error("Invalid IFP file size.");
            }
            Bytes data(static_cast<size_t>(length));
            input.seekg(0);
            if (!input.read(reinterpret_cast<char*>(data.data()), length))
            {
                throw std::runtime_error("Could not read IFP.");
            }
            Reader reader{data, 0, data.size()};
            const auto format = reader.Text(4);
            const size_t size = reader.Read<uint32_t>();
            if (size > reader.Left())
            {
                throw std::runtime_error("Incomplete IFP.");
            }
            reader.end = 8 + size;
            std::vector<Clip> clips;
            if (format == "ANP3")
            {
                ReadSa(reader, clips);
            }
            else if (format == "ANPK")
            {
                ReadAnpk(reader, clips);
            }
            else
            {
                throw std::runtime_error("Choose an ANP3 or ANPK animation file.");
            }
            if (clips.empty())
            {
                throw std::runtime_error("No animations found.");
            }
            result = std::move(clips);
            error.clear();
            return true;
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            return false;
        }
    }

    inline Mat4 Sample(const Track& track, float frame, const Mat4& rest)
    {
        const auto& keys = track.keys;
        auto high = std::lower_bound(keys.begin(), keys.end(), frame,
                                     [](const Key& key, float time) { return key.time < time; });
        if (high == keys.end())
        {
            high = keys.end() - 1;
        }
        const auto low = high == keys.begin() ? high : high - 1;
        const float t = low == high || high->time <= low->time
                            ? 0.f
                            : std::clamp((frame - low->time) / (high->time - low->time), 0.f, 1.f);
        float dot = 0;
        for (int i = 0; i < 4; ++i)
        {
            dot += low->q[i] * high->q[i];
        }
        const float angle = std::acos(std::min(1.f, std::abs(dot)));
        const float left = angle < 0.001f ? 1 - t : std::sin((1 - t) * angle) / std::sin(angle);
        const float right = (dot < 0 ? -1 : 1) * (angle < 0.001f ? t : std::sin(t * angle) / std::sin(angle));
        std::array<float, 4> q{};
        for (int i = 0; i < 4; ++i)
        {
            q[i] = left * low->q[i] + right * high->q[i];
        }
        const auto [x, y, z, w] = q;
        Mat4 matrix = rest;
        matrix.m[0] = 1 - 2 * (y * y + z * z);
        matrix.m[1] = 2 * (x * y + w * z);
        matrix.m[2] = 2 * (x * z - w * y);
        matrix.m[4] = 2 * (x * y - w * z);
        matrix.m[5] = 1 - 2 * (x * x + z * z);
        matrix.m[6] = 2 * (y * z + w * x);
        matrix.m[8] = 2 * (x * z + w * y);
        matrix.m[9] = 2 * (y * z - w * x);
        matrix.m[10] = 1 - 2 * (x * x + y * y);
        if (track.moves)
        {
            const auto pos = low->translation * (1 - t) + high->translation * t;
            matrix.m[12] = pos.x;
            matrix.m[13] = pos.y;
            matrix.m[14] = pos.z;
        }
        return matrix;
    }
}
