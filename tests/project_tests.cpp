#include "ProjectFile.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace
{
    using Bytes = std::vector<std::uint8_t>;

    void Require(bool condition, const std::string& message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    void Append(Bytes& bytes, const Bytes& extra)
    {
        bytes.insert(bytes.end(), extra.begin(), extra.end());
    }

    void U32(Bytes& bytes, std::uint32_t value)
    {
        for (unsigned int shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }

    void F32(Bytes& bytes, float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        U32(bytes, bits);
    }

    std::uint32_t U32At(const Bytes& bytes, std::size_t offset)
    {
        Require(offset <= bytes.size() && bytes.size() - offset >= 4, "Truncated test word");
        return static_cast<std::uint32_t>(bytes[offset]) |
            (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    }

    void SetU32(Bytes& bytes, std::size_t offset, std::uint32_t value)
    {
        for (std::size_t index = 0; index < 4; ++index)
        {
            bytes.at(offset + index) = static_cast<std::uint8_t>(value >> (index * 8));
        }
    }

    std::size_t Child(const Bytes& bytes, std::size_t parent, std::uint32_t type)
    {
        const std::size_t end = parent + 12 + U32At(bytes, parent + 4);
        std::size_t cursor = parent + 12;
        while (cursor + 12 <= end)
        {
            if (U32At(bytes, cursor) == type)
            {
                return cursor;
            }
            cursor += 12 + U32At(bytes, cursor + 4);
        }
        throw std::runtime_error("Missing test fixture chunk");
    }

    Bytes Words(std::initializer_list<std::uint32_t> values)
    {
        Bytes bytes;
        for (std::uint32_t value : values)
        {
            U32(bytes, value);
        }
        return bytes;
    }

    Bytes Chunk(std::uint32_t type, const Bytes& payload)
    {
        Bytes bytes = Words({type, static_cast<std::uint32_t>(payload.size()), 0x1803FFFFu});
        Append(bytes, payload);
        return bytes;
    }

    Bytes ModelBytes()
    {
        Bytes frame = Words({1});
        for (float value : {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 4.0f, 5.0f, 6.0f})
        {
            F32(frame, value);
        }
        Append(frame, Words({0xFFFFFFFFu, 0}));
        Bytes frames = Chunk(1, frame);
        const std::string name = "this_original_frame_name_must_stay_intact";
        Bytes frameName(name.begin(), name.end());
        frameName.push_back(0);
        Append(frames, Chunk(3, Chunk(0x0253F2FEu, frameName)));

        Bytes geometry = Words({0x00000002u, 1, 3, 1});
        Append(geometry, Bytes{2, 0, 1, 0, 0, 0, 0, 0});
        for (float value : {0.0f, 0.0f, 0.0f, 2.0f})
        {
            F32(geometry, value);
        }
        Append(geometry, Words({1, 0}));
        for (float value : {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})
        {
            F32(geometry, value);
        }
        Bytes texture = Chunk(1, Words({0x1102}));
        Append(texture, Chunk(2, Bytes{'s', 'o', 'u', 'r', 'c', 'e', 0, 0}));
        Append(texture, Chunk(2, Bytes{0, 0, 0, 0}));
        Append(texture, Chunk(3, {}));
        Bytes material = Chunk(1, Words({0, 0xFFFFFFFFu, 0, 1}));
        Append(material, Chunk(6, texture));
        Append(material, Chunk(3, {}));
        Bytes materials = Chunk(1, Words({1, 0xFFFFFFFFu}));
        Append(materials, Chunk(7, material));
        Bytes geometryChunk = Chunk(1, geometry);
        Append(geometryChunk, Chunk(8, materials));
        Append(geometryChunk, Chunk(3, {}));
        Bytes geometries = Chunk(1, Words({1}));
        Append(geometries, Chunk(15, geometryChunk));
        Bytes atomic = Chunk(1, Words({0, 0, 5, 0}));
        Append(atomic, Chunk(3, {}));
        Bytes clump = Chunk(1, Words({1, 0, 0}));
        Append(clump, Chunk(14, frames));
        Append(clump, Chunk(26, geometries));
        Append(clump, Chunk(20, atomic));
        Append(clump, Chunk(3, {}));
        Bytes source = Chunk(16, clump);
        Append(source, Bytes{0xEF, 0xAA, 0x34, 0x00, 0x7F});
        return source;
    }

    Bytes ReadFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    void WriteFile(const std::filesystem::path& path, const Bytes& bytes)
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        Require(static_cast<bool>(file), "Could not write test data");
    }

    OdffProject SampleProject(const std::filesystem::path& directory)
    {
        OdffProject project;
        ModelDocument document;
        document.sourcePath = directory / "originals_moved" / "sample.dff";
        document.displayName = "sample.dff";
        document.sourceBytes = ModelBytes();
        std::string error;
        RenderWareReader reader;
        Require(reader.LoadBytes(document.sourceBytes, document.model, error), error);
        document.loaded = true;
        document.loadAttempted = true;
        document.hasCollision = true;
        document.collision.mode = CollisionMode::Box;
        document.collision.bounds = document.model.bounds;
        document.collisionExportMode = CollisionExportMode::AttachOrReplace;
        document.dynamicLighting = true;
        document.showNightVertexColors = true;
        document.vertexPaintNight = true;
        document.vertexPaintThrough = true;
        document.vertexPaintBrushRadius = 32.0f;
        document.dayVertexPaintColor = {210, 80, 140, 255};
        document.nightVertexPaintColor = {31, 42, 73, 255};
        document.model.geometries.front().colors.assign(3, document.dayVertexPaintColor);
        document.model.geometries.front().nightColors.assign(3, document.nightVertexPaintColor);
        document.model.geometries.front().flags |= 8;
        document.model.geometries.front().materials.front().textureName = "changed";
        document.textureNameChanges.emplace_back("source", "changed");
        document.materialStateModified = true;
        document.vertexColorStateModified = true;
        document.hasUnsavedChanges = true;
        document.breakableEnabled = true;
        document.breakableStateInitialized = true;
        project.documents.push_back(std::move(document));
        project.groupOpen = true;
        project.viewMode = 2;
        project.cameraTarget = {1.0f, 2.0f, 3.0f};
        project.cameraYaw = 100.0f;
        project.cameraPitch = 42.0f;
        project.cameraRoll = 5.0f;
        project.cameraDistance = 33.0f;
        project.showCollision = false;
        project.showEffects = false;
        project.showGrid = false;
        project.effectPreview.useGameTime = true;
        project.effectPreview.hour = 21.5f;
        project.effectPreview.animate = true;
        return project;
    }
}

int main(int argc, char** argv)
{
    const std::filesystem::path parent = argc > 1 ? argv[1] : std::filesystem::temp_directory_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path directory = parent / ("odff_project_tests_" + std::to_string(stamp));
    std::filesystem::create_directories(directory);
    int passed = 0;
    int failed = 0;
    auto test = [&](const std::string& name, const std::function<void()>& action)
    {
        try
        {
            action();
            ++passed;
            std::cout << "PASS " << name << '\n';
        }
        catch (const std::exception& exception)
        {
            ++failed;
            std::cerr << "FAIL " << name << ": " << exception.what() << '\n';
        }
    };

    test("embedded project restores edited models without original files", [&]
    {
        const OdffProject original = SampleProject(directory);
        const auto path = directory / "sample.odff";
        std::string error;
        Require(ProjectFile::Save(path, original, error), error);
        OdffProject restored;
        Require(ProjectFile::Load(path, restored, error), error);
        Require(restored.documents.size() == 1, "Model count changed");
        const ModelDocument& document = restored.documents.front();
        Require(document.loaded && document.residentProjectData, "Embedded model was not resident");
        Require(document.sourceBytes == original.documents.front().sourceBytes, "Original DFF bytes changed");
        Require(document.model.frames.front().name == original.documents.front().model.frames.front().name, "Project save shortened a frame name");
        Require(document.model.geometries.front().colors.front().g == 80, "Day color lost");
        Require(document.model.geometries.front().nightColors.front().b == 73, "Night color lost");
        Require(document.model.geometries.front().materials.front().textureName == "changed", "Material rename lost");
        Require(document.textureNameChanges == original.documents.front().textureNameChanges, "Export rename map lost");
        Require(document.vertexColorStateModified && document.materialStateModified && document.hasUnsavedChanges, "Export dirty state lost");
        Require(document.hasCollision && document.collisionExportMode == CollisionExportMode::AttachOrReplace, "Pending collision lost");
        Require(document.breakableEnabled && document.dynamicLighting && document.vertexPaintNight, "Model options lost");
        Require(restored.cameraDistance == 33.0f && restored.cameraRoll == 5.0f && restored.cameraTarget.z == 3.0f, "Camera state lost");
        Require(restored.groupOpen && restored.viewMode == 2 && !restored.showGrid, "Workspace options lost");
        Require(restored.effectPreview.useGameTime && restored.effectPreview.animate &&
            restored.effectPreview.hour == 21.5f, "Lighting preview options lost");
    });

    test("project checksum failure leaves destination workspace unchanged", [&]
    {
        const auto path = directory / "damaged.odff";
        std::string error;
        Require(ProjectFile::Save(path, SampleProject(directory), error), error);
        Bytes bytes = ReadFile(path);
        bytes.back() ^= 0x80;
        WriteFile(path, bytes);
        OdffProject untouched;
        untouched.cameraYaw = 987.0f;
        Require(!ProjectFile::Load(path, untouched, error), "Damaged project was accepted");
        Require(untouched.documents.empty() && untouched.cameraYaw == 987.0f, "Failed load changed workspace");
    });

    test("project embeds modified TXD pixels and names", [&]
    {
        OdffProject original = SampleProject(directory);
        original.txd.sourcePath = directory / "missing_textures" / "sample.txd";
        TxdTextureInfo texture;
        texture.name = "changed";
        TxdMipLevel image;
        image.width = 2;
        image.height = 2;
        image.rgbaPixels = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 220, 80, 150, 255};
        std::string error;
        Require(TxdReader::ReplaceImage(texture, image, error), error);
        original.txd.textures.push_back(texture);
        original.txdModified = true;
        const auto path = directory / "textured.odff";
        Require(ProjectFile::Save(path, original, error), error);
        OdffProject restored;
        Require(ProjectFile::Load(path, restored, error), error);
        Require(restored.txdModified && restored.txd.textures.size() == 1, "TXD state lost");
        Require(restored.txd.textures.front().name == "changed", "Texture name lost");
        Require(restored.txd.textures.front().mipLevels.front().rgbaPixels == image.rgbaPixels, "Edited pixels changed");
        Require(restored.txd.sourcePath == original.txd.sourcePath, "TXD source path changed");
    });

    test("project preserves failed rows alongside edited models", [&]
    {
        OdffProject mixed = SampleProject(directory);
        ModelDocument failed;
        failed.sourcePath = directory / "bad.dff";
        failed.displayName = "bad.dff";
        failed.sourceBytes = {1, 2, 3};
        failed.validationState = ModelValidationState::Failed;
        failed.validationError = "Root chunk is truncated.";
        failed.loadAttempted = true;
        mixed.documents.push_back(failed);
        ModelDocument missing = failed;
        missing.sourcePath = directory / "missing.dff";
        missing.displayName = "missing.dff";
        missing.sourceBytes.clear();
        missing.validationError = "Could not open DFF file.";
        mixed.documents.push_back(missing);
        std::string error;
        const auto path = directory / "mixed.odff";
        Require(ProjectFile::Save(path, mixed, error), error);
        OdffProject restored;
        Require(ProjectFile::Load(path, restored, error), error);
        Require(restored.documents.size() == 3, "Failed rows were dropped");
        Require(restored.documents[0].loaded && restored.documents[0].vertexColorStateModified,
            "Valid edited model was not restored");
        Require(!restored.documents[1].loaded && restored.documents[1].loadAttempted &&
            restored.documents[1].residentProjectData &&
            restored.documents[1].validationState == ModelValidationState::Failed,
            "Failed row state changed");
        Require(restored.documents[1].sourceBytes == failed.sourceBytes &&
            restored.documents[1].validationError == failed.validationError,
            "Failed row bytes or diagnostic lost");
        Require(restored.documents[2].sourcePath == missing.sourcePath &&
            restored.documents[2].sourceBytes.empty() &&
            restored.documents[2].validationError == missing.validationError,
            "Missing row reference or diagnostic lost");
        restored.documents.erase(restored.documents.begin());
        restored.effectPreview.hour = 24.0f;
        Require(ProjectFile::Save(path, restored, error), error);
        OdffProject failedOnly;
        Require(ProjectFile::Load(path, failedOnly, error), error);
        Require(failedOnly.documents.size() == 2 && !failedOnly.documents.front().loaded &&
            failedOnly.effectPreview.hour == 24.0f, "Failed-only project or midnight setting lost");
    });

    test("invalid source is rejected before overwriting project", [&]
    {
        const auto path = directory / "preserved.odff";
        std::string error;
        OdffProject valid = SampleProject(directory);
        Require(ProjectFile::Save(path, valid, error), error);
        const Bytes original = ReadFile(path);
        valid.documents.front().sourceBytes.resize(4);
        Require(!ProjectFile::Save(path, valid, error), "Invalid source was saved");
        Require(ReadFile(path) == original, "Failed save damaged original project");
    });

    test("empty project round trip", [&]
    {
        const auto path = directory / "empty.odff";
        std::string error;
        OdffProject empty;
        Require(ProjectFile::Save(path, empty, error), error);
        OdffProject restored = SampleProject(directory);
        Require(ProjectFile::Load(path, restored, error), error);
        Require(restored.documents.empty(), "Empty project retained previous models");
    });

    test("unsupported version and truncated project are rejected", [&]
    {
        const auto path = directory / "unsupported.odff";
        std::string error;
        Require(ProjectFile::Save(path, SampleProject(directory), error), error);
        Bytes bytes = ReadFile(path);
        bytes[8] = 99;
        WriteFile(path, bytes);
        OdffProject restored;
        Require(!ProjectFile::Load(path, restored, error), "Unsupported version accepted");
        bytes.resize(12);
        WriteFile(path, bytes);
        Require(!ProjectFile::Load(path, restored, error), "Truncated project accepted");
    });

    test("DFF byte import preserves caller model on failure", [&]
    {
        RenderWareReader reader;
        ModelData model;
        std::string error;
        Require(reader.LoadBytes(ModelBytes(), model, error), error);
        const std::string name = model.frames.front().name;
        Bytes truncated = ModelBytes();
        truncated.resize(20);
        Require(!reader.LoadBytes(truncated, model, error), "Truncated DFF accepted");
        Require(model.frames.front().name == name && model.geometries.size() == 1, "Failed import changed existing model");
    });

    test("DFF import rejects oversized counts and cyclic frames", [&]
    {
        RenderWareReader reader;
        std::string error;
        ModelData model;
        const Bytes valid = ModelBytes();
        Require(reader.LoadBytes(valid, model, error), error);
        const std::size_t frames = Child(valid, Child(valid, 0, 14), 1);
        const std::size_t geometry = Child(valid, Child(valid, Child(valid, 0, 26), 15), 1);
        const std::size_t atomic = Child(valid, Child(valid, 0, 20), 1);
        for (const auto& change : std::vector<std::pair<std::size_t, std::uint32_t>>{
                {frames + 12, 0xFFFFFFFFu}, {geometry + 20, 0xFFFFFFFFu},
                {frames + 64, 0u}, {atomic + 16, 99u}})
        {
            Bytes damaged = valid;
            SetU32(damaged, change.first, change.second);
            Require(!reader.LoadBytes(damaged, model, error), "Invalid counts or frame hierarchy accepted");
            Require(model.geometries.front().vertices.size() == 3, "Failed import changed existing geometry");
        }
        DffValidationResult validation;
        Require(reader.ValidateBytes(valid, validation), validation.error);
        Require(validation.valid && validation.atomicCount == 1, "Memory validation failed");
    });

    std::filesystem::remove_all(directory);
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
