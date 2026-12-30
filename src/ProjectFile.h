#pragma once

#include "AtomicFile.h"
#include "EffectPreview.h"
#include "ModelDocument.h"
#include "Col3.h"
#include "RenderWareReader.h"
#include "TxdReader.h"

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

struct OdffProject
{
    std::vector<ModelDocument> documents;
    TxdData txd;
    std::size_t selectedIndex = 0;
    bool groupOpen = false;
    int viewMode = 3;
    int collisionMode = 1;
    bool showCollision = true;
    bool showEffects = true;
    bool showGrid = true;
    bool txdModified = false;
    EffectPreviewSettings effectPreview;
    Vec3 cameraTarget{};
    float cameraYaw = 35.0f;
    float cameraPitch = 20.0f;
    float cameraRoll = 0.0f;
    float cameraDistance = 10.0f;
};

namespace OdffProjectFormat
{
    constexpr std::uint32_t Version = 1;
    constexpr std::uint64_t MaximumFileBytes = 2ull * 1024ull * 1024ull * 1024ull;
    constexpr std::size_t MaximumStringBytes = 1024u * 1024u;
    constexpr std::array<std::uint8_t, 8> Magic{{'O', 'D', 'F', 'F', 'P', 'R', 'J', 0}};

    constexpr std::array<std::uint32_t, 256> ChecksumTable()
    {
        std::array<std::uint32_t, 256> table{};
        for (std::size_t index = 0; index < table.size(); ++index)
        {
            std::uint32_t value = static_cast<std::uint32_t>(index);
            for (unsigned int bit = 0; bit < 8; ++bit)
            {
                value = (value >> 1) ^ (0xEDB88320u & (0u - (value & 1u)));
            }
            table[index] = value;
        }
        return table;
    }

    inline std::uint32_t Checksum(const std::uint8_t* data, std::size_t length)
    {
        constexpr auto table = ChecksumTable();
        std::uint32_t result = 0xFFFFFFFFu;
        for (std::size_t index = 0; index < length; ++index)
        {
            result = (result >> 8) ^ table[(result ^ data[index]) & 0xFFu];
        }
        return ~result;
    }

    class Writer
    {
      public:
        std::vector<std::uint8_t> bytes;

        void U8(std::uint8_t value)
        {
            bytes.push_back(value);
        }

        void U32(std::uint32_t value)
        {
            for (unsigned int shift = 0; shift < 32; shift += 8)
            {
                U8(static_cast<std::uint8_t>(value >> shift));
            }
        }

        void U64(std::uint64_t value)
        {
            for (unsigned int shift = 0; shift < 64; shift += 8)
            {
                U8(static_cast<std::uint8_t>(value >> shift));
            }
        }

        void Boolean(bool value)
        {
            U8(value ? 1u : 0u);
        }

        void Float(float value)
        {
            if (!std::isfinite(value))
            {
                throw std::runtime_error("The project contains a non-finite numeric value.");
            }
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            U32(bits);
        }

        void Vector(const Vec3& value)
        {
            Float(value.x);
            Float(value.y);
            Float(value.z);
        }

        void Color(const Color4& color)
        {
            U8(color.r);
            U8(color.g);
            U8(color.b);
            U8(color.a);
        }

        void Count(std::size_t count)
        {
            if (count > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::runtime_error("The project contains too many entries.");
            }
            U32(static_cast<std::uint32_t>(count));
        }

        void String(const std::string& value)
        {
            if (value.size() > MaximumStringBytes)
            {
                throw std::runtime_error("A project string is too long.");
            }
            Count(value.size());
            bytes.insert(bytes.end(), value.begin(), value.end());
        }

        void Blob(const std::vector<std::uint8_t>& value)
        {
            if (value.size() > MaximumFileBytes || bytes.size() > MaximumFileBytes - value.size())
            {
                throw std::runtime_error("The project exceeds the 2 GiB file limit.");
            }
            U64(value.size());
            bytes.insert(bytes.end(), value.begin(), value.end());
        }

        void Colors(const std::vector<Color4>& colors, std::size_t vertexCount)
        {
            if (!colors.empty() && colors.size() != vertexCount)
            {
                throw std::runtime_error("A vertex-color set does not match its geometry.");
            }
            Count(colors.size());
            for (const Color4& color : colors)
            {
                Color(color);
            }
        }
    };

    class Reader
    {
      public:
        explicit Reader(const std::vector<std::uint8_t>& input) : bytes(input) {}

        std::size_t Remaining() const
        {
            return bytes.size() - position;
        }

        void Require(std::size_t size) const
        {
            if (size > Remaining())
            {
                throw std::runtime_error("The project file is truncated.");
            }
        }

        std::uint8_t U8()
        {
            Require(1);
            return bytes[position++];
        }

        std::uint32_t U32()
        {
            Require(4);
            std::uint32_t value = 0;
            for (unsigned int shift = 0; shift < 32; shift += 8)
            {
                value |= static_cast<std::uint32_t>(U8()) << shift;
            }
            return value;
        }

        std::uint64_t U64()
        {
            Require(8);
            std::uint64_t value = 0;
            for (unsigned int shift = 0; shift < 64; shift += 8)
            {
                value |= static_cast<std::uint64_t>(U8()) << shift;
            }
            return value;
        }

        bool Boolean()
        {
            const std::uint8_t value = U8();
            if (value > 1)
            {
                throw std::runtime_error("The project contains an invalid option value.");
            }
            return value != 0;
        }

        float Float()
        {
            const std::uint32_t bits = U32();
            float value = 0.0f;
            std::memcpy(&value, &bits, sizeof(value));
            if (!std::isfinite(value))
            {
                throw std::runtime_error("The project contains a non-finite numeric value.");
            }
            return value;
        }

        Vec3 Vector()
        {
            const float x = Float();
            const float y = Float();
            const float z = Float();
            return {x, y, z};
        }

        Color4 Color()
        {
            const std::uint8_t r = U8();
            const std::uint8_t g = U8();
            const std::uint8_t b = U8();
            const std::uint8_t a = U8();
            return {r, g, b, a};
        }

        std::size_t Count(std::size_t minimumEntryBytes)
        {
            const std::uint32_t count = U32();
            if (minimumEntryBytes == 0 || count > Remaining() / minimumEntryBytes)
            {
                throw std::runtime_error("A project entry count exceeds the available data.");
            }
            return count;
        }

        std::string String()
        {
            const std::size_t length = U32();
            if (length > MaximumStringBytes)
            {
                throw std::runtime_error("A project string is too long.");
            }
            Require(length);
            const std::string result(bytes.begin() + static_cast<std::ptrdiff_t>(position),
                                     bytes.begin() + static_cast<std::ptrdiff_t>(position + length));
            position += length;
            return result;
        }

        std::vector<std::uint8_t> Blob()
        {
            const std::uint64_t length = U64();
            if (length > Remaining() || length > MaximumFileBytes)
            {
                throw std::runtime_error("An embedded file exceeds the project boundary.");
            }
            const std::size_t size = static_cast<std::size_t>(length);
            std::vector<std::uint8_t> result(bytes.begin() + static_cast<std::ptrdiff_t>(position),
                                             bytes.begin() + static_cast<std::ptrdiff_t>(position + size));
            position += size;
            return result;
        }

        std::vector<Color4> Colors(std::size_t vertexCount)
        {
            const std::size_t count = Count(4);
            if (count != 0 && count != vertexCount)
            {
                throw std::runtime_error("A saved vertex-color set does not match its geometry.");
            }
            std::vector<Color4> colors;
            colors.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                colors.push_back(Color());
            }
            return colors;
        }

      private:
        const std::vector<std::uint8_t>& bytes;
        std::size_t position = 0;
    };

    inline void WriteCollision(Writer& writer, const CollisionData& collision)
    {
        writer.U8(static_cast<std::uint8_t>(collision.mode));
        writer.Boolean(collision.bounds.valid);
        writer.Vector(collision.bounds.valid ? collision.bounds.minimum : Vec3{});
        writer.Vector(collision.bounds.valid ? collision.bounds.maximum : Vec3{});
        writer.Count(collision.vertices.size());
        for (const Vec3& vertex : collision.vertices)
        {
            writer.Vector(vertex);
        }
        writer.Count(collision.faces.size());
        for (const CollisionFace& face : collision.faces)
        {
            if (face.a >= collision.vertices.size() || face.b >= collision.vertices.size() ||
                face.c >= collision.vertices.size())
            {
                throw std::runtime_error("A collision face references a missing vertex.");
            }
            writer.U32(face.a);
            writer.U32(face.b);
            writer.U32(face.c);
            writer.U8(face.material);
            writer.U8(face.light);
        }
    }

    inline CollisionData ReadCollision(Reader& reader)
    {
        CollisionData collision;
        const std::uint8_t mode = reader.U8();
        if (mode > static_cast<std::uint8_t>(CollisionMode::MeshFaces))
        {
            throw std::runtime_error("The saved collision type is invalid.");
        }
        collision.mode = static_cast<CollisionMode>(mode);
        collision.bounds.valid = reader.Boolean();
        collision.bounds.minimum = reader.Vector();
        collision.bounds.maximum = reader.Vector();
        if (collision.bounds.valid && (collision.bounds.minimum.x > collision.bounds.maximum.x ||
                                       collision.bounds.minimum.y > collision.bounds.maximum.y ||
                                       collision.bounds.minimum.z > collision.bounds.maximum.z))
        {
            throw std::runtime_error("The saved collision bounds are invalid.");
        }
        const std::size_t vertexCount = reader.Count(12);
        collision.vertices.reserve(vertexCount);
        for (std::size_t index = 0; index < vertexCount; ++index)
        {
            collision.vertices.push_back(reader.Vector());
        }
        const std::size_t faceCount = reader.Count(14);
        collision.faces.reserve(faceCount);
        for (std::size_t index = 0; index < faceCount; ++index)
        {
            const std::uint32_t a = reader.U32();
            const std::uint32_t b = reader.U32();
            const std::uint32_t c = reader.U32();
            if (a >= vertexCount || b >= vertexCount || c >= vertexCount || a > 65535 || b > 65535 ||
                c > 65535)
            {
                throw std::runtime_error("A saved collision face references a missing vertex.");
            }
            CollisionFace face{};
            face.a = static_cast<std::uint16_t>(a);
            face.b = static_cast<std::uint16_t>(b);
            face.c = static_cast<std::uint16_t>(c);
            face.material = reader.U8();
            face.light = reader.U8();
            collision.faces.push_back(face);
        }
        return collision;
    }

    inline void WriteDocument(Writer& writer, const ModelDocument& document)
    {
        writer.Boolean(document.loaded);
        if (!document.loaded)
        {
            if (!document.loadAttempted || document.validationState != ModelValidationState::Failed ||
                document.vertexColorStateModified || document.materialStateModified ||
                document.hasUnsavedChanges || document.hasCollision || document.collisionDetached ||
                !document.textureNameChanges.empty() ||
                document.collisionExportMode != CollisionExportMode::PreserveSource)
            {
                throw std::runtime_error("Load every edited DFF before saving the project.");
            }
            writer.String(document.sourcePath.u8string());
            writer.String(document.displayName);
            writer.Blob(document.sourceBytes);
            writer.String(document.validationError);
            writer.Boolean(document.clumpValid);
            writer.Boolean(document.atomicsValid);
            writer.Boolean(document.extensionsValid);
            writer.Count(document.scannedAtomicCount);
            writer.Count(document.scannedExtensionCount);
            return;
        }
        if (document.sourceBytes.empty())
        {
            throw std::runtime_error("An edited DFF is missing its source data.");
        }
        RenderWareReader modelReader;
        ModelData sourceModel;
        std::string parseError;
        if (!(document.model.standaloneCol3
                  ? Col3::Load(document.sourceBytes, sourceModel, parseError)
                  : modelReader.LoadBytes(document.sourceBytes, sourceModel, parseError)))
        {
            throw std::runtime_error(document.displayName + ": " + parseError);
        }
        if (sourceModel.geometries.size() != document.model.geometries.size())
        {
            throw std::runtime_error("The edited model no longer matches its source geometry count.");
        }
        for (std::size_t index = 0; index < sourceModel.geometries.size(); ++index)
        {
            if (sourceModel.geometries[index].vertices.size() !=
                    document.model.geometries[index].vertices.size() ||
                sourceModel.geometries[index].materials.size() !=
                    document.model.geometries[index].materials.size())
            {
                throw std::runtime_error("The edited model no longer matches its source geometry.");
            }
        }
        writer.String(document.sourcePath.u8string());
        writer.String(document.displayName);
        writer.Blob(document.sourceBytes);
        writer.Boolean(document.hasCollision);
        writer.Boolean(document.collisionDetached);
        writer.U8(static_cast<std::uint8_t>(document.collisionExportMode));
        WriteCollision(writer, document.collision);
        writer.Blob(document.importedCollisionBytes);
        writer.String(document.importedCollisionName);
        writer.String(document.importedCollisionFormat);
        writer.Boolean(document.importedCollisionFromLibrary);
        writer.Boolean(document.dynamicLighting);
        writer.Boolean(document.showNightVertexColors);
        writer.Boolean(document.vertexColorStateModified);
        writer.Boolean(document.materialStateModified);
        writer.Boolean(document.hasUnsavedChanges);
        writer.Boolean(document.vertexPaintNight);
        writer.Float(document.vertexPaintBrushRadius);
        writer.Boolean(document.vertexPaintThrough);
        writer.Color(document.dayVertexPaintColor);
        writer.Color(document.nightVertexPaintColor);
        writer.Boolean(document.breakableEnabled);
        writer.Boolean(document.breakableStateInitialized);
        writer.Count(document.textureNameChanges.size());
        for (const auto& replacement : document.textureNameChanges)
        {
            writer.String(replacement.first);
            writer.String(replacement.second);
        }
        writer.Count(document.model.geometries.size());
        for (const Geometry& geometry : document.model.geometries)
        {
            writer.U32(geometry.flags);
            writer.Colors(geometry.colors, geometry.vertices.size());
            writer.Colors(geometry.nightColors, geometry.vertices.size());
            writer.Count(geometry.materials.size());
            for (const MaterialInfo& material : geometry.materials)
            {
                writer.String(material.textureName);
                writer.String(material.maskName);
            }
        }
    }

    inline ModelDocument ReadDocument(Reader& reader)
    {
        ModelDocument document;
        const bool savedLoaded = reader.Boolean();
        document.sourcePath = std::filesystem::u8path(reader.String());
        document.displayName = reader.String();
        document.sourceBytes = reader.Blob();
        if (!savedLoaded)
        {
            document.validationError = reader.String();
            document.clumpValid = reader.Boolean();
            document.atomicsValid = reader.Boolean();
            document.extensionsValid = reader.Boolean();
            document.scannedAtomicCount = reader.U32();
            document.scannedExtensionCount = reader.U32();
            document.loadAttempted = true;
            document.validationState = ModelValidationState::Failed;
            document.residentProjectData = true;
            return document;
        }
        RenderWareReader modelReader;
        std::string error;
        DffValidationResult validation;
        if (!Col3::Signature(document.sourceBytes) &&
            !modelReader.ValidateBytes(document.sourceBytes, validation))
        {
            throw std::runtime_error(document.displayName + ": " + validation.error);
        }
        if (!(Col3::Signature(document.sourceBytes)
                  ? Col3::Load(document.sourceBytes, document.model, error)
                  : modelReader.LoadBytes(document.sourceBytes, document.model, error)))
        {
            throw std::runtime_error(document.displayName + ": " + error);
        }
        document.loaded = true;
        document.loadAttempted = true;
        document.residentProjectData = true;
        document.validationState = ModelValidationState::Passed;
        document.clumpValid = validation.clumpValid;
        document.atomicsValid = validation.atomicsValid;
        document.extensionsValid = validation.extensionsValid;
        document.scannedAtomicCount = validation.atomicCount;
        document.scannedExtensionCount = validation.extensionCount;
        document.hasCollision = reader.Boolean();
        document.collisionDetached = reader.Boolean();
        const std::uint8_t collisionExportMode = reader.U8();
        if (collisionExportMode > static_cast<std::uint8_t>(CollisionExportMode::AttachOrReplace))
        {
            throw std::runtime_error("The saved collision export mode is invalid.");
        }
        document.collisionExportMode = static_cast<CollisionExportMode>(collisionExportMode);
        document.collision = ReadCollision(reader);
        document.importedCollisionBytes = reader.Blob();
        document.importedCollisionName = reader.String();
        document.importedCollisionFormat = reader.String();
        document.importedCollisionFromLibrary = reader.Boolean();
        document.dynamicLighting = reader.Boolean();
        document.showNightVertexColors = reader.Boolean();
        document.vertexColorStateModified = reader.Boolean();
        document.materialStateModified = reader.Boolean();
        document.hasUnsavedChanges = reader.Boolean();
        document.vertexPaintNight = reader.Boolean();
        document.vertexPaintBrushRadius = reader.Float();
        if (document.vertexPaintBrushRadius < 1.0f || document.vertexPaintBrushRadius > 4096.0f)
        {
            throw std::runtime_error("The saved brush radius is invalid.");
        }
        document.vertexPaintThrough = reader.Boolean();
        document.dayVertexPaintColor = reader.Color();
        document.nightVertexPaintColor = reader.Color();
        document.breakableEnabled = reader.Boolean();
        document.breakableStateInitialized = reader.Boolean();
        const std::size_t replacementCount = reader.Count(8);
        document.textureNameChanges.reserve(replacementCount);
        for (std::size_t index = 0; index < replacementCount; ++index)
        {
            const std::string oldName = reader.String();
            const std::string newName = reader.String();
            if (oldName.empty() || newName.empty())
            {
                throw std::runtime_error("A saved texture rename contains an empty name.");
            }
            document.textureNameChanges.emplace_back(oldName, newName);
        }
        const std::size_t geometryCount = reader.Count(16);
        if (geometryCount != document.model.geometries.size())
        {
            throw std::runtime_error("The saved geometry count does not match the embedded DFF.");
        }
        for (Geometry& geometry : document.model.geometries)
        {
            const std::uint32_t flags = reader.U32();
            if (flags > 65535)
            {
                throw std::runtime_error("The saved geometry flags are invalid.");
            }
            geometry.flags = static_cast<std::uint16_t>(flags);
            geometry.colors = reader.Colors(geometry.vertices.size());
            geometry.nightColors = reader.Colors(geometry.vertices.size());
            const std::size_t materialCount = reader.Count(8);
            if (materialCount != geometry.materials.size())
            {
                throw std::runtime_error("The saved material count does not match the embedded DFF.");
            }
            for (MaterialInfo& material : geometry.materials)
            {
                material.textureName = reader.String();
                material.maskName = reader.String();
            }
        }
        return document;
    }
}

class ProjectFile
{
  public:
    static bool Save(const std::filesystem::path& path, const OdffProject& project, std::string& error)
    {
        try
        {
            if ((!project.documents.empty() && project.selectedIndex >= project.documents.size()) ||
                (project.documents.empty() && project.selectedIndex != 0) || project.viewMode < 0 ||
                project.viewMode > 3 || project.collisionMode < 0 || project.collisionMode > 2 ||
                !std::isfinite(project.effectPreview.hour) || project.effectPreview.hour < 0.0f ||
                project.effectPreview.hour > 24.0f || project.cameraDistance <= 0.0f)
            {
                error = "The project contains invalid view settings.";
                return false;
            }
            OdffProjectFormat::Writer payload;
            payload.Count(project.documents.size());
            payload.Count(project.selectedIndex);
            payload.Boolean(project.groupOpen);
            payload.U8(static_cast<std::uint8_t>(project.viewMode));
            payload.U8(static_cast<std::uint8_t>(project.collisionMode));
            payload.Boolean(project.showCollision);
            payload.Boolean(project.showEffects);
            payload.Boolean(project.showGrid);
            payload.Boolean(project.txdModified);
            payload.Boolean(project.effectPreview.useGameTime);
            payload.Float(project.effectPreview.hour);
            payload.Boolean(project.effectPreview.animate);
            payload.Vector(project.cameraTarget);
            payload.Float(project.cameraYaw);
            payload.Float(project.cameraPitch);
            payload.Float(project.cameraRoll);
            payload.Float(project.cameraDistance);
            for (const ModelDocument& document : project.documents)
            {
                OdffProjectFormat::WriteDocument(payload, document);
            }
            payload.String(project.txd.sourcePath.u8string());
            std::vector<std::uint8_t> txdBytes;
            if (!project.txd.textures.empty() || !project.txd.sourceBytes.empty())
            {
                if (!TxdReader::Encode(project.txd, txdBytes, error))
                {
                    return false;
                }
            }
            payload.Blob(txdBytes);
            if (payload.bytes.size() > OdffProjectFormat::MaximumFileBytes - 28u)
            {
                error = "The project exceeds the 2 GiB file limit.";
                return false;
            }
            OdffProjectFormat::Writer file;
            file.bytes.insert(file.bytes.end(), OdffProjectFormat::Magic.begin(),
                              OdffProjectFormat::Magic.end());
            file.U32(OdffProjectFormat::Version);
            file.U64(payload.bytes.size());
            file.U32(OdffProjectFormat::Checksum(payload.bytes.data(), payload.bytes.size()));
            file.U32(0);
            file.bytes.insert(file.bytes.end(), payload.bytes.begin(), payload.bytes.end());
            return OdffFile::WriteAtomically(path, file.bytes, error);
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            return false;
        }
    }

    static bool Load(const std::filesystem::path& path, OdffProject& project, std::string& error)
    {
        try
        {
            std::ifstream stream(path, std::ios::binary | std::ios::ate);
            if (!stream)
            {
                error = "Could not open the project file.";
                return false;
            }
            const std::streampos end = stream.tellg();
            if (end < std::streampos(28) ||
                static_cast<std::uint64_t>(end) > OdffProjectFormat::MaximumFileBytes)
            {
                error = "The project file size is invalid.";
                return false;
            }
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
            stream.seekg(0);
            stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!stream)
            {
                error = "Could not read the complete project file.";
                return false;
            }
            OdffProjectFormat::Reader reader(bytes);
            for (const std::uint8_t expected : OdffProjectFormat::Magic)
            {
                if (reader.U8() != expected)
                {
                    error = "This is not an ODFF project file.";
                    return false;
                }
            }
            if (reader.U32() != OdffProjectFormat::Version)
            {
                error = "This ODFF project version is not supported.";
                return false;
            }
            const std::uint64_t payloadLength = reader.U64();
            const std::uint32_t checksum = reader.U32();
            if (reader.U32() != 0 || payloadLength != reader.Remaining())
            {
                error = "The project header does not match the file size.";
                return false;
            }
            if (OdffProjectFormat::Checksum(bytes.data() + 28u, reader.Remaining()) != checksum)
            {
                error = "The project checksum does not match. The file may be damaged.";
                return false;
            }
            OdffProject loaded;
            const std::size_t documentCount = reader.Count(1);
            loaded.selectedIndex = reader.U32();
            loaded.groupOpen = reader.Boolean();
            loaded.viewMode = reader.U8();
            loaded.collisionMode = reader.U8();
            loaded.showCollision = reader.Boolean();
            loaded.showEffects = reader.Boolean();
            loaded.showGrid = reader.Boolean();
            loaded.txdModified = reader.Boolean();
            loaded.effectPreview.useGameTime = reader.Boolean();
            loaded.effectPreview.hour = reader.Float();
            loaded.effectPreview.animate = reader.Boolean();
            loaded.cameraTarget = reader.Vector();
            loaded.cameraYaw = reader.Float();
            loaded.cameraPitch = reader.Float();
            loaded.cameraRoll = reader.Float();
            loaded.cameraDistance = reader.Float();
            if ((documentCount != 0 && loaded.selectedIndex >= documentCount) ||
                (documentCount == 0 && loaded.selectedIndex != 0) || loaded.viewMode > 3 ||
                loaded.collisionMode > 2 || loaded.effectPreview.hour < 0.0f ||
                loaded.effectPreview.hour > 24.0f || loaded.cameraDistance <= 0.0f)
            {
                error = "The project contains invalid view settings.";
                return false;
            }
            for (std::size_t index = 0; index < documentCount; ++index)
            {
                loaded.documents.push_back(OdffProjectFormat::ReadDocument(reader));
            }
            loaded.txd.sourcePath = std::filesystem::u8path(reader.String());
            const std::vector<std::uint8_t> txdBytes = reader.Blob();
            if (!txdBytes.empty())
            {
                const std::filesystem::path texturePath = loaded.txd.sourcePath;
                if (!TxdReader::LoadBytes(txdBytes, loaded.txd, error))
                {
                    error = "Embedded TXD: " + error;
                    return false;
                }
                loaded.txd.sourcePath = texturePath;
            }
            if (reader.Remaining() != 0)
            {
                error = "The project contains unexpected trailing data.";
                return false;
            }
            project = std::move(loaded);
            error.clear();
            return true;
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            return false;
        }
    }
};
