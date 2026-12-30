#include "Camera.h"
#include "CollisionBuilder.h"
#include "ColLibraryReader.h"
#include "DffExporter.h"
#include "ModelDocument.h"
#include "OpenGLRenderer.h"
#include "ProjectFile.h"
#include "RenderWareReader.h"
#include "TxdReader.h"
#include "VertexEditor.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// Test the workspace transitions without opening a desktop window.
#define private public
#include "Application.h"
#undef private
#include <cassert>
int main(int argc, char** argv)
{
    if (argc != 4)
    {
        return 2;
    }
    Application app;
    assert(!app.CanImportIfp());
    app.DropFiles({argv[1]});
    assert(app.animations.empty());
    app.OpenStartupFiles({argv[2]});
    assert(app.SelectedDocument() && !app.CanImportIfp());
    app.DropFiles({argv[1], argv[3]});
    app.ExecuteWorkspaceAction();
    assert(app.CanImportIfp() && !app.animations.empty());
    app.SelectedDocument()->loaded = false;
    assert(!app.CanImportIfp());
    app.SelectedDocument()->loaded = true;
    app.documents.emplace_back(std::make_unique<ModelDocument>());
    app.selectedIndex = 1;
    assert(!app.CanImportIfp());
    app.selectedIndex = 0;
    assert(app.CanImportIfp());
    std::cout << "PASS selection, unloaded row, collision, empty, combined ped and IFP drop\n";
}
