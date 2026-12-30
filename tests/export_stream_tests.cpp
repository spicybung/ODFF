#include "VertexEditor.h"
#include "CollisionBuilder.h"
#include "DffExporter.h"
#include "RenderWareReader.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Bytes = std::vector<std::uint8_t>;
    constexpr std::uint32_t Version = 0x1803FFFFu;

    void Require(bool condition, const std::string& message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    void Append(Bytes& destination, const Bytes& source)
    {
        destination.insert(destination.end(), source.begin(), source.end());
    }

    void AppendU32(Bytes& bytes, std::uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }

    void AppendU16(Bytes& bytes, std::uint16_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    void AppendF32(Bytes& bytes, float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        AppendU32(bytes, bits);
    }

    std::uint32_t ReadU32(const Bytes& bytes, std::size_t offset)
    {
        Require(offset <= bytes.size() && bytes.size() - offset >= 4, "Truncated integer");
        return bytes[offset] |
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

    Bytes Words(std::initializer_list<std::uint32_t> words)
    {
        Bytes bytes;
        for (std::uint32_t word : words)
        {
            AppendU32(bytes, word);
        }
        return bytes;
    }

    Bytes Chunk(std::uint32_t type, const Bytes& payload)
    {
        Bytes result = Words({type, static_cast<std::uint32_t>(payload.size()), Version});
        Append(result, payload);
        return result;
    }

    Bytes StringPayload(const std::string& text)
    {
        Bytes result(text.begin(), text.end());
        result.push_back(0);
        while (result.size() % 4 != 0)
        {
            result.push_back(0);
        }
        return result;
    }

    Bytes ReadFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        Require(static_cast<bool>(stream), "Cannot read test file");
        return Bytes(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    void WriteFile(const std::filesystem::path& path, const Bytes& bytes)
    {
        std::ofstream stream(path, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        Require(static_cast<bool>(stream), "Cannot write test file");
    }

    struct Fixture
    {
        Bytes bytes;
        Bytes frameStruct;
        Bytes effects;
        Bytes unknownPlugin;
    };

    Fixture MakeFixture(bool longNames = false, bool pluginUsesCoreId = false)
    {
        Fixture fixture;
        Bytes frames = Words({1});
        for (float value : {0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 17.0f, -9.0f, 3.0f})
        {
            AppendF32(frames, value);
        }
        AppendU32(frames, 0xFFFFFFFFu);
        AppendU32(frames, 0);
        fixture.frameStruct = Chunk(1, frames);
        Bytes frameList = fixture.frameStruct;
        Append(frameList, Chunk(3, Chunk(0x0253F2FEu,
            StringPayload(longNames ? "frame_name_that_is_longer_than_twenty_four_bytes" : "test_model"))));

        Bytes texture = Chunk(1, Words({0x1102u}));
        Append(texture, Chunk(2, StringPayload(longNames ? "texture_name_that_is_longer_than_twenty_four_bytes" : "test_diffuse")));
        Append(texture, Chunk(2, StringPayload(longNames ? "mask_name_that_is_longer_than_twenty_four_bytes" : "test_mask")));
        Append(texture, Chunk(3, {}));
        Bytes materialStruct = Words({0, 0xFFFFFFFFu, 0, 1});
        AppendF32(materialStruct, 1.0f);
        AppendF32(materialStruct, 1.0f);
        AppendF32(materialStruct, 1.0f);
        Bytes material = Chunk(1, materialStruct);
        Append(material, Chunk(6, texture));
        Append(material, Chunk(3, {}));
        Bytes materials = Chunk(1, Words({1, 0xFFFFFFFFu}));
        Append(materials, Chunk(7, material));

        Bytes geometryStruct;
        AppendU16(geometryStruct, 0x0006u);
        geometryStruct.push_back(1);
        geometryStruct.push_back(0);
        AppendU32(geometryStruct, 1);
        AppendU32(geometryStruct, 3);
        AppendU32(geometryStruct, 1);
        for (float value : {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f})
        {
            AppendF32(geometryStruct, value);
        }
        for (std::uint16_t value : {2, 1, 0, 0})
        {
            AppendU16(geometryStruct, value);
        }
        for (float value : {0.0f, 0.0f, 0.0f, 2.0f})
        {
            AppendF32(geometryStruct, value);
        }
        AppendU32(geometryStruct, 1);
        AppendU32(geometryStruct, 0);
        for (float value : {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f})
        {
            AppendF32(geometryStruct, value);
        }

        Bytes lightPayload(80, 0);
        lightPayload[0] = 220;
        lightPayload[1] = 160;
        lightPayload[2] = 90;
        lightPayload[3] = 255;
        Bytes effects = Words({1});
        AppendF32(effects, 0.25f);
        AppendF32(effects, 0.5f);
        AppendF32(effects, 1.0f);
        AppendU32(effects, 0);
        AppendU32(effects, static_cast<std::uint32_t>(lightPayload.size()));
        Append(effects, lightPayload);
        fixture.effects = Chunk(0x0253F2F8u, effects);
        fixture.unknownPlugin = Chunk(pluginUsesCoreId ? 6u : 0x0BADB002u,
            {0x10, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xAB, 0xCD, 0xEF, 0, 7, 9, 11});
        Bytes geometryExtension = fixture.effects;
        Append(geometryExtension, fixture.unknownPlugin);
        Bytes geometry = Chunk(1, geometryStruct);
        Append(geometry, Chunk(8, materials));
        Append(geometry, Chunk(3, geometryExtension));
        Bytes geometryList = Chunk(1, Words({1}));
        Append(geometryList, Chunk(15, geometry));

        Bytes atomic = Chunk(1, Words({0, 0, 5, 0}));
        Append(atomic, Chunk(3, {}));
        Bytes clump = Chunk(1, Words({1, 0, 0}));
        Append(clump, Chunk(14, frameList));
        Append(clump, Chunk(26, geometryList));
        Append(clump, Chunk(20, atomic));
        Append(clump, Chunk(3, Chunk(0x0BADB003u, {11, 22, 33, 44, 55})));
        fixture.bytes = Chunk(16, clump);
        return fixture;
    }

    struct TestContext
    {
        std::filesystem::path directory;
        unsigned int serial = 0;
        DffExporter exporter;
        RenderWareReader reader;

        ModelDocument Load(const Bytes& bytes)
        {
            ModelDocument document;
            document.sourcePath = directory / ("source_" + std::to_string(++serial) + ".dff");
            document.sourceBytes = bytes;
            WriteFile(document.sourcePath, bytes);
            std::string error;
            Require(reader.LoadDff(document.sourcePath, document.model, error), "Fixture import: " + error);
            DffValidationResult validation;
            Require(reader.ValidateDff(document.sourcePath, validation), "Fixture validation: " + validation.error);
            document.loaded = true;
            return document;
        }

        Bytes Export(const ModelDocument& document, DffExportReport* report = nullptr)
        {
            const auto path = directory / ("output_" + std::to_string(++serial) + ".dff");
            std::string error;
            const bool exported = exporter.ExportDocument(document, path, error, report);
            Require(exported, "Export failed: " + error);
            const Bytes result = ReadFile(path);
            DffValidationResult validation;
            Require(reader.ValidateDff(path, validation), "Export validation: " + validation.error);
            return result;
        }
    };

    void CheckSuffix(const Bytes& exported, const Bytes& suffix)
    {
        const std::size_t rootEnd = 12u + ReadU32(exported, 4);
        Require(rootEnd <= exported.size(), "Export root exceeds file size");
        Require(Bytes(exported.begin() + static_cast<std::ptrdiff_t>(rootEnd), exported.end()) == suffix,
            "Bytes following the first clump changed or were dropped");
    }

    void CheckPreservedContent(const Fixture& fixture, const Bytes& exported)
    {
        for (const Bytes* bytes : {&fixture.frameStruct, &fixture.effects, &fixture.unknownPlugin})
        {
            Require(std::search(exported.begin(), exported.end(), bytes->begin(), bytes->end()) != exported.end(),
                "Frame transform, 2DFX, or opaque plugin changed");
        }
    }

    bool SameColor(const Color4& left, const Color4& right)
    {
        return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
    }
}

int main(int argc, char** argv)
{
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::filesystem::path directory = argc > 1
        ? std::filesystem::path(argv[1]) / ("odff_export_tests_" + unique)
        : std::filesystem::temp_directory_path() / ("odff_export_tests_" + unique);
    std::filesystem::create_directories(directory);
    TestContext context{directory};
    unsigned int passed = 0;
    unsigned int failed = 0;
    auto run = [&](const std::string& name, const std::function<void()>& test)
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

    const Fixture fixture = MakeFixture();
    const Bytes marker{0xF3, 0x5A, 0x07, 0xD1, 0x34, 0x62, 0xBC};

    run("move and export vertices", [&]
    {
        auto document = context.Load(fixture.bytes);
        VertexEditorState editor;
        editor.Bind(document);
        editor.Select({0,0},true);
        editor.Select({0,1},true);
        Mat4 transform;
        transform.m[0] = 2;
        Require(editor.move.Begin(document,editor,{},1,false,0,transform), "Move failed");
        editor.move.Translate({4,0,0});
        Require(editor.move.Commit(document), "Commit failed");
        auto moved = context.Load(context.Export(document));
        const auto& vertices = moved.model.geometries[0].vertices;
        Require(vertices[0].x == 2 && vertices[1].x == 3 && vertices[2].x == 0, "Position mismatch");
        Require(editor.move.History(document,false) && document.sourceBytes == fixture.bytes, "Undo failed");
        Require(editor.move.History(document,true), "Redo failed");
        CheckPreservedContent(fixture, context.Export(document));
        document.hasCollision = true;
        document.collision = CollisionBuilder().Build(document.model, CollisionMode::MeshFaces);
        document.collisionExportMode = CollisionExportMode::AttachOrReplace;
        context.exporter.preferSamp = false;
        auto sa = context.Load(context.Export(document));
        context.exporter.preferSamp = true;
        Require(sa.model.hasNormalCollision && !sa.model.hasSampCollision, "SA collision plugin missing");
    });

    run("unchanged standalone clump", [&]
    {
        const Bytes result = context.Export(context.Load(fixture.bytes));
        Require(result == fixture.bytes, "An unedited DFF changed");
    });

    run("extension plugin ID matching a core container stays opaque", [&]
    {
        const Fixture opaque = MakeFixture(false, true);
        const Bytes result = context.Export(context.Load(opaque.bytes));
        Require(result == opaque.bytes, "Opaque extension payload changed");
    });

    const std::vector<std::pair<std::string, Bytes>> suffixes{
        {"sector padding", Bytes(2048 - fixture.bytes.size() % 2048, 0)},
        {"short opaque trailer", marker},
        {"chunk-shaped opaque trailer", Words({16, 0xFFFFFFFFu, Version, 0x12345678u})},
        {"additional top-level chunk", Chunk(0xABCDEF01u, marker)},
        {"second clump", MakeFixture(true).bytes}
    };
    for (const auto& entry : suffixes)
    {
        run(entry.first, [&]
        {
            Bytes source = fixture.bytes;
            Append(source, entry.second);
            const Bytes result = context.Export(context.Load(source));
            Require(result == source, "An unedited stream changed");
            CheckSuffix(result, entry.second);
        });
    }

    run("name shortening with trailer", [&]
    {
        const Fixture named = MakeFixture(true);
        Bytes source = named.bytes;
        Append(source, marker);
        DffExportReport report;
        const Bytes result = context.Export(context.Load(source), &report);
        Require(report.frameNamesShortened == 1 && report.textureNamesShortened == 2, "Incorrect shortened-name totals");
        CheckSuffix(result, marker);
        CheckPreservedContent(named, result);
        const ModelData model = context.Load(result).model;
        Require(model.frames.at(0).name.size() == 22, "Frame name was not reduced to 22 bytes");
        Require(model.geometries.at(0).materials.at(0).textureName.size() == 22, "Texture name was not reduced to 22 bytes");
        Require(model.geometries.at(0).materials.at(0).maskName.size() == 22, "Mask name was not reduced to 22 bytes");
    });

    run("renamed material references with trailer", [&]
    {
        Bytes source = fixture.bytes;
        Append(source, marker);
        ModelDocument document = context.Load(source);
        document.textureNameChanges = {{"test_diffuse", "renamed_diffuse"}, {"test_mask", "renamed_mask"}};
        document.materialStateModified = true;
        DffExportReport report;
        const Bytes result = context.Export(document, &report);
        CheckSuffix(result, marker);
        CheckPreservedContent(fixture, result);
        const auto material = context.Load(result).model.geometries.at(0).materials.at(0);
        Require(material.textureName == "renamed_diffuse" && material.maskName == "renamed_mask", "Material rename was lost during export");
        Require(report.frameNamesShortened == 0 && report.textureNamesShortened == 0, "Rename was incorrectly reported as shortening");
        Require(document.sourceBytes == source, "Export modified the original document bytes");
    });

    run("day and night vertex colors with trailer", [&]
    {
        Bytes source = fixture.bytes;
        Append(source, marker);
        ModelDocument document = context.Load(source);
        const Color4 day{230, 50, 75, 255};
        const Color4 night{45, 70, 120, 220};
        document.model.geometries.at(0).colors.assign(3, day);
        document.model.geometries.at(0).nightColors.assign(3, night);
        document.vertexColorStateModified = true;
        const Bytes result = context.Export(document);
        CheckSuffix(result, marker);
        CheckPreservedContent(fixture, result);
        const Geometry geometry = context.Load(result).model.geometries.at(0);
        Require(geometry.colors.size() == 3 && geometry.nightColors.size() == 3, "Color arrays missing");
        for (std::size_t index = 0; index < 3; ++index)
        {
            Require(SameColor(geometry.colors[index], day), "Day color changed");
            Require(SameColor(geometry.nightColors[index], night), "Night color changed");
        }
    });

    run("breakable enable and disable with trailer", [&]
    {
        Bytes source = fixture.bytes;
        Append(source, marker);
        ModelDocument document = context.Load(source);
        document.breakableStateInitialized = true;
        document.breakableEnabled = true;
        const Bytes enabled = context.Export(document);
        CheckSuffix(enabled, marker);
        CheckPreservedContent(fixture, enabled);
        document = context.Load(enabled);
        Require(document.model.geometries.at(0).hasBreakableModel, "Breakable plugin missing");
        document.breakableStateInitialized = true;
        document.breakableEnabled = false;
        const Bytes disabled = context.Export(document);
        CheckSuffix(disabled, marker);
        CheckPreservedContent(fixture, disabled);
        Require(!context.Load(disabled).model.geometries.at(0).hasBreakableModel, "Breakable plugin retained");
    });

    run("collision attach replace detach with trailer", [&]
    {
        Bytes source = fixture.bytes;
        Append(source, marker);
        ModelDocument document = context.Load(source);
        CollisionBuilder builder;
        document.collision = builder.Build(document.model, CollisionMode::MeshFaces);
        document.hasCollision = true;
        document.collisionExportMode = CollisionExportMode::AttachOrReplace;
        const Bytes attached = context.Export(document);
        CheckSuffix(attached, marker);
        CheckPreservedContent(fixture, attached);
        document = context.Load(attached);
        Require(document.model.sampCollisionValid, "SA-MP collision missing");
        document.collision = builder.Build(document.model, CollisionMode::Box);
        document.hasCollision = true;
        document.collisionExportMode = CollisionExportMode::AttachOrReplace;
        const Bytes replaced = context.Export(document);
        Require(replaced != attached, "Collision replacement had no effect");
        CheckSuffix(replaced, marker);
        CheckPreservedContent(fixture, replaced);
        document = context.Load(replaced);
        bool detached = false;
        std::string error;
        Require(context.exporter.DetachCollisionFromDocument(document, detached, error), "Collision detach failed: " + error);
        Require(detached, "No collision removed");
        const Bytes result = context.Export(document);
        CheckSuffix(result, marker);
        CheckPreservedContent(fixture, result);
        const ModelData model = context.Load(result).model;
        Require(!model.hasSampCollision && !model.hasNormalCollision, "Collision remains after detach");
    });

    for (const std::string damage : {"truncated root", "truncated child", "incomplete child header"})
    {
        run(damage + " preserves existing output", [&]
        {
            ModelDocument document = context.Load(fixture.bytes);
            if (damage == "truncated root")
            {
                document.sourceBytes.pop_back();
            }
            else if (damage == "truncated child")
            {
                SetU32(document.sourceBytes, 16, 0xFFFFFFFFu);
            }
            else
            {
                document.sourceBytes.push_back(0x5A);
                SetU32(document.sourceBytes, 4, static_cast<std::uint32_t>(document.sourceBytes.size() - 12));
            }
            const auto output = directory / ("protected_" + std::to_string(++context.serial) + ".dff");
            WriteFile(output, marker);
            std::string error;
            Require(!context.exporter.ExportDocument(document, output, error), "Damaged DFF accepted");
            Require(!error.empty(), "Damaged DFF rejected without explanation");
            Require(ReadFile(output) == marker, "Rejected export overwrote the existing output");
        });
    }

    std::filesystem::remove_all(directory);
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
