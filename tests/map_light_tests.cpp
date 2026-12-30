#include "MapExport.h"
#include "Radiosity.h"
#include <cassert>
#include <iostream>

int main()
{
    namespace fs = std::filesystem;
    const auto dir =
        fs::temp_directory_path() /
        ("odff-map-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "meshes" / "sub");
    std::ofstream(dir / "meshes" / "sub" / "test.ide") << "objs\n101, Example, shared, 100, 0\nend\n";
    std::ofstream(dir / "meshes" / "sub" / "Example.dff") << "fixture";
    std::ofstream(dir / "map.ipl")
        << "inst\n101, example, 2, 1, 2, 3, 0, 0, 0.70710678, 0.70710678, -1\n"
           "101, null, 0, 4, 5, 6, 0, 0, 0, 1, -1\n102, missing, 0, 7, 8, 9, 0, 0, 0, 1, -1\nend\n";
    MapExport::Map map;
    std::string error;
    assert(MapExport::Load(dir / "map.ipl", dir / "meshes", map, error));
    assert(map.files.size() == 1 && map.placements.size() == 3 && map.ideFiles == 1);
    MapExport::Output out;
    assert(MapExport::Generate(map, {{"example", "Example"}}, "", -1000, 19379, out, error));
    assert(out.models == 1 && out.objects == 2 && out.missing.size() == 1);
    assert(out.pawn.find("CreateDynamicObject(-1000") != std::string::npos);
    assert(out.pawn.find("-90.000000, -1, 2, -1") != std::string::npos);
    assert(out.art == "AddSimpleModel(-1, 19379, -1000, \"Example.dff\", \"shared.txd\");\n");
    {
        std::ofstream stream(dir / "binary.ipl", std::ios::binary);
        uint32_t header[19] = {0x79726e62, 1, 0, 0, 0, 0, 0, 76};
        float values[] = {1, 2, 3, 0, 0, 0, 1};
        int fields[] = {101, 5, -1};
        stream.write((char*)header, sizeof(header));
        stream.write((char*)values, sizeof(values));
        stream.write((char*)fields, sizeof(fields));
    }
    assert(MapExport::Load(dir / "binary.ipl", dir / "meshes", map, error));
    assert(map.placements.size() == 1 && map.placements[0].model == "Example" &&
           map.placements[0].interior == 5);
    fs::remove_all(dir);
    std::cout << "PASS text/binary IPL, nested IDE, Streamer and artconfig\n";
    ModelData m;
    Geometry g;
    g.vertices = {{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}};
    g.triangles = {{0, 1, 2, 0}};
    g.colors.assign(3, {0, 0, 0, 55});
    m.geometries.push_back(g);
    Radiosity::Light light;
    light.position = {0, 0, 2};
    light.power = 1;
    light.range = 10;
    light.ambient = 0;
    auto direct = Radiosity::Bake(m, light);
    assert(direct[0][0].a == 55 && direct[0][0].r > 0);
    Geometry ceiling;
    ceiling.vertices = {{-20, -20, 4}, {0, 20, 4}, {20, -20, 4}};
    ceiling.triangles = {{0, 1, 2, 0}};
    m.geometries.push_back(ceiling);
    auto bounce = Radiosity::Bake(m, light);
    assert(bounce[0][0].r > direct[0][0].r);
    light.position.z = 6;
    light.bounce = 0;
    assert(Radiosity::Bake(m, light)[0][0].r == 0);
    std::cout << "PASS direct light, bounce, occlusion, alpha\n";

    light.source = Radiosity::Source::Model;
    assert(Radiosity::Bake(m, light).empty());
    Effect2D red;
    red.position = {0, 0, 2};
    red.pointLightRange = 10;
    red.color = {255, 0, 0, 255};
    red.flags1 = 32;
    auto blue = red;
    blue.color = {0, 0, 255, 128};
    blue.flags1 = 64;
    auto& effects = m.geometries[0].effects2d;
    effects = {red, blue};
    auto day = Radiosity::Bake(m, light)[0][0];
    assert(day.r == direct[0][0].r && day.b == 0 && day.a == 55);
    light.night = true;
    auto night = Radiosity::Bake(m, light)[0][0];
    assert(night.r == 0 && night.b > 0 && std::abs(2 * night.b - day.r) <= 2);
    light.night = false;
    light.bounce = 0.65f;
    assert(Radiosity::Bake(m, light)[0][0].r == bounce[0][0].r);
    light.bounce = 0;
    light.source = Radiosity::Source::Both;
    light.position.z = 2;
    light.rgb[0] = 0;
    light.rgb[1] = 1;
    light.rgb[2] = 0;
    auto both = Radiosity::Bake(m, light)[0][0];
    assert(both.r == day.r && both.g == day.r && both.b == 0);
    light.source = Radiosity::Source::Model;
    effects[0].pointLightRange = 0;
    effects[0].coronaSize = 1;
    light.spriteRange = 10;
    assert(Radiosity::Bake(m, light)[0][0].r == day.r);
    effects[0].type = 1;
    assert(Radiosity::Bake(m, light).empty());
    std::cout << "PASS embedded day/night lights, bounce, placed light, glow and empty model\n";
}
