#pragma once

#include "AtomicFile.h"
#include "MathTypes.h"
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace MapExport
{
    namespace fs = std::filesystem;

    struct Placement
    {
        int id = 0;
        int interior = 0;
        std::string model;
        std::string texture;
        Vec3 position;
        Vec3 rotation;
    };

    struct Map
    {
        fs::path source;
        std::vector<Placement> placements;
        std::vector<fs::path> files;
        size_t invalid = 0;
        size_t ideFiles = 0;
    };

    inline std::string Key(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    }

    inline bool ValidName(const std::string& name)
    {
        return !name.empty() && name.size() <= 128 &&
               name.find_first_of("/\\\"\r\n;:") == std::string::npos && name != "." && name != "..";
    }

    inline std::string Clean(std::string text)
    {
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0)
        {
            text.erase(0, 3);
        }
        const size_t comment = text.find_first_of("#;");
        if (comment != std::string::npos)
        {
            text.resize(comment);
        }
        const auto first = text.find_first_not_of(" \t\r");
        if (first == std::string::npos)
        {
            return {};
        }
        text = text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
        std::replace(text.begin(), text.end(), ',', ' ');
        return text;
    }

    inline bool Rotation(double x, double y, double z, double w, Vec3& angles)
    {
        const double norm = x * x + y * y + z * z + w * w;
        if (!std::isfinite(norm) || norm < 1e-15)
        {
            return false;
        }
        const double k = 2 / norm;
        const double pitch = std::clamp(k * (y * z - x * w), -1.0, 1.0);
        constexpr double degrees = 180 / 3.141592653589793;
        angles.x = float(std::asin(pitch) * degrees);
        if (std::abs(pitch) > 0.99999999)
        {
            angles.y = 0;
            angles.z = float(std::atan2(k * (x * y - z * w), 1 - k * (y * y + z * z)) * degrees);
        }
        else
        {
            angles.y = float(-std::atan2(k * (x * z + y * w), 1 - k * (x * x + y * y)) * degrees);
            angles.z = float(-std::atan2(k * (x * y + z * w), 1 - k * (x * x + z * z)) * degrees);
        }
        return true;
    }

    inline bool Load(const fs::path& path, const fs::path& folder, Map& result, std::string& error)
    {
        Map map;
        map.source = path;
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            error = "Could not read the IPL.";
            return false;
        }
        std::map<int, std::string> ids;
        std::map<std::string, std::string> textures;
        std::map<std::string, fs::path> files;
        std::vector<fs::path> definitions;
        auto collect = [&](const fs::directory_entry& item) {
            std::error_code ec;
            if (!item.is_regular_file(ec))
            {
                return;
            }
            const auto ext = Key(item.path().extension().u8string());
            if (ext == ".ide")
            {
                definitions.push_back(item.path());
            }
            if (ext == ".dff")
            {
                files.emplace(Key(item.path().stem().u8string()), item.path());
            }
        };
        std::error_code ec;
        for (fs::directory_iterator it(path.parent_path().empty() ? fs::path(".") : path.parent_path(), ec),
             end;
             it != end && !ec; it.increment(ec))
        {
            if (Key(it->path().extension().u8string()) == ".dff")
            {
                collect(*it);
            }
        }
        if (!folder.empty())
        {
            for (fs::recursive_directory_iterator
                     it(folder, fs::directory_options::skip_permission_denied, ec),
                 end;
                 it != end && !ec; it.increment(ec))
            {
                collect(*it);
            }
            if (ec)
            {
                error = ec.message();
                return false;
            }
        }
        std::sort(definitions.begin(), definitions.end());
        for (const auto& file : definitions)
        {
            std::ifstream ide(file);
            if (!ide)
            {
                continue;
            }
            ++map.ideFiles;
            std::string line;
            bool objects = false;
            while (std::getline(ide, line))
            {
                line = Clean(line);
                const auto key = Key(line);
                if (key == "objs" || key == "tobj" || key == "anim")
                {
                    objects = true;
                    continue;
                }
                if (key == "end")
                {
                    objects = false;
                    continue;
                }
                if (!objects)
                {
                    continue;
                }
                std::istringstream fields(line);
                int id;
                std::string name, txd;
                if (fields >> id >> name >> txd && ValidName(name) && ValidName(txd))
                {
                    ids.emplace(id, name);
                    textures.emplace(Key(name), txd);
                }
            }
        }
        auto add = [&](Placement p, double x, double y, double z, double w) {
            auto found = ids.find(p.id);
            if ((p.model.empty() || Key(p.model) == "null" || p.model == "-1") && found != ids.end())
            {
                p.model = found->second;
            }
            if (!ValidName(p.model) || !std::isfinite(Length(p.position)) ||
                !Rotation(x, y, z, w, p.rotation))
            {
                ++map.invalid;
                return;
            }
            auto texture = textures.find(Key(p.model));
            if (texture != textures.end())
            {
                p.texture = texture->second;
            }
            p.interior &= 255;
            map.placements.push_back(std::move(p));
        };
        char signature[4]{};
        input.read(signature, 4);
        input.clear();
        input.seekg(0);
        if (!std::memcmp(signature, "bnry", 4))
        {
            if (ids.empty())
            {
                error = "Binary IPL requires a folder with matching IDE files.";
                return false;
            }
            std::array<uint32_t, 9> header{};
            if (!input.read(reinterpret_cast<char*>(header.data()), sizeof(header)) ||
                header[7] < sizeof(header))
            {
                error = "Invalid binary IPL header.";
                return false;
            }
            input.seekg(header[7]);
            for (uint32_t i = 0; i < header[1]; ++i)
            {
                float values[7];
                int32_t fields[3];
                if (!input.read(reinterpret_cast<char*>(values), sizeof(values)) ||
                    !input.read(reinterpret_cast<char*>(fields), sizeof(fields)))
                {
                    error = "Truncated binary IPL.";
                    return false;
                }
                Placement p;
                p.position = {values[0], values[1], values[2]};
                p.id = fields[0];
                p.interior = fields[1];
                add(p, values[3], values[4], values[5], values[6]);
            }
        }
        else
        {
            std::string line;
            bool inst = false;
            while (std::getline(input, line))
            {
                line = Clean(line);
                if (Key(line) == "inst")
                {
                    inst = true;
                    continue;
                }
                if (Key(line) == "end")
                {
                    inst = false;
                    continue;
                }
                if (!inst || line.empty())
                {
                    continue;
                }
                Placement p;
                std::istringstream fields(line);
                double x, y, z, w;
                if (!(fields >> p.id >> p.model >> p.interior >> p.position.x >> p.position.y >>
                      p.position.z >> x >> y >> z >> w))
                {
                    ++map.invalid;
                    continue;
                }
                add(p, x, y, z, w);
            }
        }
        if (map.placements.empty())
        {
            error = "No usable IPL instances. Check the IDE folder and inst section.";
            return false;
        }
        std::set<std::string> selected;
        for (const auto& placement : map.placements)
        {
            const auto key = Key(placement.model);
            auto file = files.find(key);
            if (file != files.end() && selected.insert(key).second)
            {
                map.files.push_back(file->second);
            }
        }
        result = std::move(map);
        return true;
    }

    struct Output
    {
        std::string pawn;
        std::string art;
        std::set<std::string> missing;
        size_t objects = 0;
        size_t models = 0;
    };

    inline bool Generate(const Map& map, const std::map<std::string, std::string>& models,
                         const std::string& sharedTxd, int firstId, int baseId, Output& output,
                         std::string& error)
    {
        if (firstId > -1000 || firstId < -30000 || baseId <= 0 || baseId > 19999)
        {
            error = "Check the base and custom model IDs.";
            return false;
        }
        Output generated;
        std::map<std::string, int> custom;
        std::ostringstream pawn, art;
        pawn << std::fixed << std::setprecision(6);
        pawn << "#define FILTERSCRIPT\n#include <a_samp>\n#include <streamer>\n\npublic "
                "OnFilterScriptInit()\n{\n";
        for (const auto& p : map.placements)
        {
            const auto key = Key(p.model);
            auto model = models.find(key);
            if (model == models.end())
            {
                generated.missing.insert(p.model);
                continue;
            }
            auto [it, fresh] = custom.emplace(key, firstId - int(custom.size()));
            if (it->second < -30000)
            {
                error = "Custom model IDs exhausted.";
                return false;
            }
            if (fresh)
            {
                const auto txd =
                    !p.texture.empty() ? p.texture : (!sharedTxd.empty() ? sharedTxd : model->second);
                if (!ValidName(model->second) || !ValidName(txd))
                {
                    error = "Invalid DFF or TXD filename.";
                    return false;
                }
                art << "AddSimpleModel(-1, " << baseId << ", " << it->second << ", \"" << model->second
                    << ".dff\", \"" << txd << ".txd\");\n";
            }
            pawn << "    CreateDynamicObject(" << it->second;
            for (float value :
                 {p.position.x, p.position.y, p.position.z, p.rotation.x, p.rotation.y, p.rotation.z})
            {
                pawn << ", " << (std::abs(value) < 0.0000005f ? 0.f : value);
            }
            pawn << ", -1, " << p.interior << ", -1, 300.0, 300.0);\n";
            ++generated.objects;
        }
        if (!generated.objects)
        {
            error = "No IPL placements match the open DFF models.";
            return false;
        }
        pawn << "    return 1;\n}\n";
        generated.models = custom.size();
        generated.pawn = pawn.str();
        generated.art = art.str();
        output = std::move(generated);
        return true;
    }
}
