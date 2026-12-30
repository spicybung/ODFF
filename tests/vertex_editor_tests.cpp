#include "VertexEditor.h"

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    ModelDocument MakeDocument()
    {
        ModelDocument document;
        document.model.geometries.resize(2);
        for (Geometry& geometry : document.model.geometries)
        {
            geometry.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
            geometry.triangles.push_back({0, 1, 2, 0});
            geometry.flags = 0x0004u;
        }
        return document;
    }
}

int main()
{
    int passed = 0;
    int failed = 0;
    auto run = [&](const char* name, const std::function<void()>& test)
    {
        try
        {
            test();
            ++passed;
            std::cout << "PASS " << name << '\n';
        }
        catch (const std::exception& exception)
        {
            ++failed;
            std::cerr << "FAIL " << name << ": " << exception.what() << '\n';
        }
    };

    run("entering editor and selecting does not create colors", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        editor.SelectAll(true);
        Require(editor.SelectedCount() == 6, "Selection count differs");
        Require(document.model.geometries[0].colors.empty() && document.model.geometries[0].nightColors.empty(), "Selection created colors");
        Require(!document.hasUnsavedChanges && !document.vertexColorStateModified, "Selection dirtied the model");
        Require(!editor.CanUndo(), "Selection created color undo history");
    });

    run("geometry group selection and subtraction", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        editor.activeGeometry = 1;
        editor.SelectAll(true);
        editor.Select({1, 1}, false);
        Require(editor.SelectedCount() == 2, "Subtraction failed");
        Require(!editor.IsSelected({0, 0}) && editor.IsSelected({1, 0}), "Group selection leaked");
        editor.activeGeometry = -1;
        Require(editor.SelectedCount() == 2, "Changing the visible group changed selection");
    });

    run("night paint creates only target layer and can undo creation", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        const Color4 color{35, 65, 110, 255};
        editor.BeginStroke(document);
        Require(editor.ApplyBrush(document, {{{0, 1}, 1.0f}}, true, color), "Night paint did nothing");
        editor.EndStroke(document);
        Require(document.model.geometries[0].nightColors.size() == 3, "Night layer missing");
        Require(document.model.geometries[0].colors.empty(), "Night paint created day colors");
        Require(document.model.geometries[1].nightColors.empty(), "Night paint touched another geometry");
        Require(VertexEditorState::ColorsEqual(document.model.geometries[0].nightColors[1], color), "Night color differs");
        Require(document.vertexColorStateModified && document.hasUnsavedChanges, "Paint did not dirty document");
        Require(editor.Undo(document), "Undo unavailable");
        Require(document.model.geometries[0].nightColors.empty(), "Undo did not remove created layer");
        Require(!document.vertexColorStateModified, "Undo did not restore vertex modified flag");
        Require(editor.Redo(document), "Redo unavailable");
        Require(VertexEditorState::ColorsEqual(document.model.geometries[0].nightColors[1], color), "Redo changed color");
    });

    run("shared instances and repeated frames do not multiply stroke strength", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        editor.BeginStroke(document);
        const Color4 red{255, 0, 0, 255};
        Require(editor.ApplyBrush(document, {{{0, 0}, 0.5f}, {{0, 0}, 0.5f}}, false, red), "First stroke failed");
        Require(document.model.geometries[0].colors[0].g == 128, "Duplicate instance increased strength");
        Require(!editor.ApplyBrush(document, {{{0, 0}, 0.5f}}, false, red), "Repeated frame changed same stroke");
        editor.ApplyBrush(document, {{{0, 0}, 0.75f}}, false, red);
        Require(document.model.geometries[0].colors[0].g == 64, "Stronger coverage did not use original color");
        editor.EndStroke(document);
        Require(editor.Undo(document) && document.model.geometries[0].colors.empty(), "One stroke needed multiple undo operations");
        Require(document.model.geometries[0].flags == 0x0004u, "Undo did not restore geometry flags");
    });

    run("selected-only paint and fill respect geometry group", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        editor.selectedOnly = true;
        editor.Select({0, 1}, true);
        editor.Select({1, 1}, true);
        editor.activeGeometry = 0;
        const Color4 blue{10, 20, 230, 255};
        editor.BeginStroke(document);
        editor.ApplyBrush(document, {{{0, 0}, 1.0f}, {{0, 1}, 1.0f}, {{1, 1}, 1.0f}}, false, blue);
        editor.EndStroke(document);
        Require(document.model.geometries[0].colors[0].b == 255, "Unselected vertex changed");
        Require(VertexEditorState::ColorsEqual(document.model.geometries[0].colors[1], blue), "Selected vertex did not change");
        Require(document.model.geometries[1].colors.empty(), "Paint crossed geometry filter");
        const Color4 pink{210, 90, 160, 255};
        editor.FillSelected(document, false, pink);
        Require(VertexEditorState::ColorsEqual(document.model.geometries[0].colors[1], pink), "Fill failed");
        Require(document.model.geometries[1].colors.empty(), "Fill crossed geometry filter");
    });

    run("copy operations copy actual layer arrays and preserve unselected colors", []
    {
        ModelDocument document = MakeDocument();
        Geometry& geometry = document.model.geometries[0];
        geometry.colors = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}};
        geometry.nightColors.assign(3, {90, 80, 70, 60});
        VertexEditorState editor;
        editor.Bind(document);
        editor.activeGeometry = 0;
        editor.selectedOnly = true;
        editor.Select({0, 1}, true);
        Require(editor.CanCopy(document, false), "Day copy disabled");
        Require(editor.CopyColors(document, false), "Day to night did nothing");
        Require(VertexEditorState::ColorsEqual(geometry.nightColors[1], geometry.colors[1]), "Day to night copied the wrong data");
        Require(geometry.nightColors[0].r == 90 && geometry.nightColors[2].r == 90, "Copy overwrote unselected colors");
        Require(editor.Undo(document) && geometry.nightColors[1].r == 90, "Layer copy undo failed");
        editor.selectedOnly = false;
        Require(editor.CopyColors(document, true), "Night to day did nothing");
        Require(geometry.colors[0].r == 90 && (geometry.flags & 0x0008u) != 0, "Night to day did not create prelight state");
        Require(document.model.geometries[1].colors.empty(), "Copy created colors outside group");
        Require(!editor.CanRedo(), "New edit retained invalid redo history");
    });

    run("empty selection and absent source do not create layers", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        Require(!editor.FillSelected(document, false, {1, 2, 3, 255}), "Empty selection was filled");
        Require(!editor.CanCopy(document, false) && !editor.CopyColors(document, false), "Missing source was copied");
        Require(document.model.geometries[0].colors.empty() && document.model.geometries[0].nightColors.empty(), "No-op created layers");
        Require(!editor.CanUndo() && !document.hasUnsavedChanges, "No-op created history or dirty state");
    });

    run("sample reads the requested layer without mutation", []
    {
        ModelDocument document = MakeDocument();
        document.model.geometries[0].colors.assign(3, {22, 44, 66, 88});
        Color4 sample;
        Require(VertexEditorState::ReadColor(document, {0, 1}, false, sample), "Day sample unavailable");
        Require(sample.r == 22 && sample.a == 88, "Sample differs");
        Require(!VertexEditorState::ReadColor(document, {0, 1}, true, sample), "Missing night sample invented");
        Require(document.model.geometries[0].nightColors.empty(), "Sample created a layer");
    });

    run("brush falloff has a hard center and soft edge", []
    {
        Require(VertexEditorState::BrushWeight(0, 10, 0.5f, 0.8f) == 0.8f, "Brush center strength differs");
        const float middle = VertexEditorState::BrushWeight(7.5f, 10, 0.5f, 0.8f);
        Require(std::abs(middle - 0.4f) < 0.00001f, "Falloff differs");
        Require(VertexEditorState::BrushWeight(10, 10, 0.5f, 0.8f) == 0, "Brush affects outside radius");
    });

    run("front visibility uses triangle depth", []
    {
        VertexOcclusionGrid grid(200, 200);
        grid.AddTriangle({10, 10, 5}, {190, 10, 5}, {10, 190, 5});
        Require(grid.IsVisible({40, 40, 5}, 0.0001f), "Surface vertex was hidden by its own triangle");
        Require(!grid.IsVisible({40, 40, 7}, 0.0001f), "Vertex behind triangle remained selectable");
        Require(grid.IsVisible({40, 40, 3}, 0.0001f), "Front vertex was hidden");
        Require(grid.IsVisible({190, 190, 7}, 0.0001f), "Triangle bounding box hid an uncovered vertex");
    });

    run("occlusion depth is perspective-correct", []
    {
        VertexOcclusionGrid grid(100, 100);
        grid.AddTriangle({0, 0, 1}, {100, 0, 2}, {0, 100, 4});
        Require(!grid.IsVisible({25, 25, 2}, 0.0001f), "Depth was linearly interpolated instead of inverse-depth interpolated");
        Require(grid.IsVisible({25, 25, 1}, 0.0001f), "Visible perspective vertex was hidden");
    });

    run("history is bounded and changing documents clears stale references", []
    {
        ModelDocument document = MakeDocument();
        VertexEditorState editor;
        editor.Bind(document);
        editor.Select({0, 0}, true);
        for (std::uint8_t value = 0; value < 40; ++value)
        {
            editor.FillSelected(document, false, {value, 0, 0, 255});
        }
        int steps = 0;
        while (editor.Undo(document))
        {
            ++steps;
        }
        Require(steps == 32, "Undo history did not retain 32 steps");
        ModelDocument other = MakeDocument();
        editor.Bind(other);
        Require(!editor.CanUndo() && !editor.CanRedo() && editor.SelectedCount() == 0, "New document inherited stale state");
    });

    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
