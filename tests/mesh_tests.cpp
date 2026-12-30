#include "VertexEditor.h"
#include "ProjectFile.h"
#include "Scene.h"
#include <iostream>
#include <cassert>

int main(int argc, char** argv)
{
    Geometry g;
    g.vertices.resize(1);
    g.colors = {{20, 80, 100, 255}};
    g.nightColors = {{100, 40, 0, 127}};
    std::vector<Color4> mixed;
    auto c = Scene::Prelight(g, 0.5f, mixed).front();
    assert(c.r == 60 && c.g == 60 && c.b == 50 && c.a == 191);
    for (int i = 1; i < argc; i++)
    {
        ModelDocument doc;
        std::ifstream input(argv[i], std::ios::binary);
        doc.sourceBytes.assign(std::istreambuf_iterator<char>(input), {});
        auto bytes = doc.sourceBytes;
        std::string error;
        assert(Col3::Load(bytes, doc.model, error));
        doc.sourcePath = argv[i];
        doc.displayName = doc.sourcePath.filename().string();
        doc.loaded = true;
        auto& mesh = doc.model.geometries.at(0);
        std::cout << mesh.vertices.size() << " vertices, " << mesh.triangles.size() << " triangles, "
                  << mesh.colGroups.size() << " groups\n";
        auto original = mesh.vertices[0];
        VertexEditorState state;
        state.Bind(doc);
        state.Select({0, 0}, true);
        assert(state.move.Begin(doc, state, {}, 5, false, 0, {}));
        state.move.Translate({0.51f, 0, 0});
        assert(state.move.Commit(doc));
        auto edited = mesh.vertices[0];
        assert(edited.x - original.x == 65 / 128.f);
        ModelData check;
        assert(Col3::Load(doc.sourceBytes, check, error));
        assert(check.geometries[0].vertices[0].x == edited.x);
        assert(state.move.History(doc, false));
        assert(doc.sourceBytes == bytes);
        assert(state.move.History(doc, true));
        for (bool samp : {true, false})
        {
            auto out = Col3::Export(doc.sourceBytes, doc.model, "testmesh", samp);
            assert(Col3::Load(out, check, error));
            assert(check.geometries[0].name == (samp ? "samp" : "testmesh"));
            assert(check.geometries[0].vertices[0].x == edited.x);
        }
        OdffProject project, loaded;
        project.documents.push_back(doc);
        auto path = std::filesystem::temp_directory_path() /
                    ("odff-mesh-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".odff");
        if (!ProjectFile::Save(path, project, error) || !ProjectFile::Load(path, loaded, error))
        {
            throw std::runtime_error(error);
        }
        assert(loaded.documents[0].model.geometries[0].vertices[0].x == edited.x);
        std::filesystem::remove(path);
        bytes.resize(bytes.size() - 1);
        assert(!Col3::Load(bytes, check, error));
    }
    std::cout << "PASS mesh edits and prelight\n";
}
