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

namespace
{
    using Bytes = std::vector<std::uint8_t>;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void AppendU32(Bytes& bytes, std::uint32_t value)
    {
        for (unsigned int shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }

    Bytes Chunk(std::uint32_t type, const Bytes& payload)
    {
        Bytes bytes;
        AppendU32(bytes, type);
        AppendU32(bytes, static_cast<std::uint32_t>(payload.size()));
        AppendU32(bytes, 0x1803FFFFu);
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        return bytes;
    }

    Bytes EmptyClump()
    {
        Bytes payload = Chunk(1, Bytes(12, 0));
        for (const auto& child : std::vector<Bytes>{Chunk(14, Chunk(1, Bytes(4, 0))),
                Chunk(26, Chunk(1, Bytes(4, 0))), Chunk(3, {})})
        {
            payload.insert(payload.end(), child.begin(), child.end());
        }
        return Chunk(16, payload);
    }

    void WriteFile(const std::filesystem::path& path, const Bytes& bytes)
    {
        std::ofstream stream(path, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        Require(static_cast<bool>(stream), "Could not write fixture");
    }
}

int main(int argc, char** argv)
{
    const std::filesystem::path parent = argc > 1 ? argv[1] : std::filesystem::temp_directory_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = parent / ("odff_import_tests_" + std::to_string(stamp));
    const auto models = directory / "models";
    const auto group = directory / "group";
    const auto empty = directory / "empty";
    std::filesystem::create_directories(models);
    std::filesystem::create_directories(group);
    std::filesystem::create_directories(empty);
    int result = 0;
    try
    {
        const auto original = models / "original.dff";
        const auto invalid = models / "invalid.dff";
        WriteFile(original, EmptyClump());
        WriteFile(invalid, Bytes{1, 2, 3});
        Application application;
        Require(application.LoadDffPaths({original}, true), "Initial import failed");
        ModelDocument* retained = application.documents.front().get();
        retained->hasUnsavedChanges = true;
        application.projectPath = directory / "working.odff";
        application.projectDirty = true;
        application.txdModified = true;
        application.txdManuallyImported = true;
        TxdTextureInfo texture;
        texture.name = "working_texture";
        application.txd.textures.push_back(texture);
        Require(!application.LoadDffPaths({invalid}, true), "Invalid replacement succeeded");
        Require(application.documents.size() == 1 && application.documents.front().get() == retained,
            "Invalid replacement discarded current model");
        Require(application.txd.textures.front().name == "working_texture" && application.txdModified,
            "Invalid replacement discarded texture changes");
        Require(application.projectPath.filename() == "working.odff" && retained->hasUnsavedChanges,
            "Invalid replacement discarded project or dirty state");
        std::cout << "PASS failed replacement preserves project and TXD\n";

        Require(!application.LoadDffPaths({invalid}, false), "All-invalid add succeeded");
        Require(application.documents.size() == 1, "All-invalid add changed workspace");
        application.LoadDffFolder(empty);
        Require(application.documents.front().get() == retained, "Empty folder replaced workspace");
        WriteFile(group / "0_bad.dff", Bytes{9, 8, 7});
        application.LoadDffFolder(group);
        Require(application.documents.front().get() == retained, "All-invalid folder replaced workspace");
        std::cout << "PASS invalid add and empty or invalid folder preserve workspace\n";

        WriteFile(group / "1_good.dff", EmptyClump());
        WriteFile(group / "2_lazy.dff", EmptyClump());
        application.LoadDffFolder(group);
        Require(application.documents.size() == 3 && application.selectedIndex == 1,
            "Folder did not select first valid model");
        Require(application.documents[0]->validationState == ModelValidationState::Failed,
            "Failed folder row was lost");
        Require(application.documents[1]->loaded && !application.documents[2]->loadAttempted,
            "Folder lazy loading was lost");
        Require(application.dffGroupOpen && application.projectPath.empty() && application.txd.textures.empty(),
            "Successful replacement did not reset old project state");
        std::cout << "PASS folder selects first valid model and leaves remaining models lazy\n";

        Require(application.LoadDffPaths({original, models / "." / "original.dff"}, false),
            "Valid add failed");
        Require(application.documents.size() == 4, "Duplicate path was added twice");
        Require(application.dffGroupOpen && application.projectDirty, "Added group state was not updated");
        std::cout << "PASS duplicate paths are skipped during add\n";
        std::cout << "4 passed, 0 failed\n";
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL " << exception.what() << '\n';
        result = 1;
    }
    std::filesystem::remove_all(directory);
    return result;
}
