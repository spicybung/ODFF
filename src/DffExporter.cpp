#include "DffExporter.h"
#include "Col3.h"
#include "AtomicFile.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>

namespace
{
    constexpr std::uint32_t ChunkExtension = 0x00000003;
    constexpr std::uint32_t ChunkStruct = 0x00000001;
    constexpr std::uint32_t ChunkClump = 0x00000010;
    constexpr std::uint32_t ChunkLight = 0x00000012;
    constexpr std::uint32_t ChunkGeometry = 0x0000000F;
    constexpr std::uint32_t ChunkGeometryList = 0x0000001A;
    constexpr std::uint32_t ChunkFrameList = 0x0000000E;
    constexpr std::uint32_t ChunkAtomic = 0x00000014;
    constexpr std::uint32_t ChunkMaterialList = 0x00000008;
    constexpr std::uint32_t ChunkMaterial = 0x00000007;
    constexpr std::uint32_t ChunkTexture = 0x00000006;
    constexpr std::uint32_t ChunkString = 0x00000002;
    constexpr std::uint32_t FrameNamePluginId = 0x0253F2FE;

    constexpr std::uint32_t NormalCollisionPluginId = 0x0253F2FA;
    constexpr std::uint32_t SampCollisionPluginId = 0x0253F2FF;
    constexpr std::uint32_t BreakableModelPluginId = 0x0253F2FD;
    constexpr std::uint32_t ExtraVertexColorPluginId = 0x0253F2F9;
    constexpr std::uint16_t GeometryFlagPrelit = 0x0008;

    constexpr std::size_t RenderWareChunkHeaderSize = 12;
    constexpr std::uint32_t Col3HeaderOffsetBase = 116;

    bool IsChunkContainer(std::uint32_t type)
    {
        return type == ChunkClump || type == ChunkFrameList || type == ChunkGeometryList ||
               type == ChunkGeometry || type == ChunkMaterialList || type == ChunkMaterial ||
               type == ChunkTexture || type == ChunkAtomic || type == ChunkLight || type == ChunkExtension;
    }

    std::vector<std::uint8_t> SafeNamePayload(const std::vector<std::uint8_t>& source, std::size_t begin,
                                              std::size_t length, std::size_t maximumLength, bool& shortened)
    {
        std::size_t logicalLength = 0;
        while (logicalLength < length && source[begin + logicalLength] != 0)
        {
            ++logicalLength;
        }

        shortened = logicalLength > maximumLength;

        if (!shortened)
        {
            return std::vector<std::uint8_t>(source.begin() + static_cast<std::ptrdiff_t>(begin),
                                             source.begin() + static_cast<std::ptrdiff_t>(begin + length));
        }

        std::size_t safeLength = std::min(maximumLength, logicalLength);

        while (safeLength > 0 && safeLength < logicalLength && (source[begin + safeLength] & 0xC0u) == 0x80u)
        {
            --safeLength;
        }

        std::vector<std::uint8_t> payload;
        payload.insert(payload.end(), source.begin() + static_cast<std::ptrdiff_t>(begin),
                       source.begin() + static_cast<std::ptrdiff_t>(begin + safeLength));
        payload.push_back(0);

        while ((payload.size() & 3u) != 0u)
        {
            payload.push_back(0);
        }

        return payload;
    }

    bool IsCollisionPlugin(std::uint32_t type)
    {
        return type == NormalCollisionPluginId || type == SampCollisionPluginId;
    }
}

bool DffExporter::ExportDocument(const ModelDocument& document, const std::filesystem::path& outputPath,
                                 std::string& error, DffExportReport* report) const
{
    error.clear();
    std::vector<std::uint8_t> output;
    DffExportReport localReport{};

    if (!BuildExportBytes(document, output, error, localReport))
    {
        return false;
    }

    if (!OdffFile::WriteAtomically(outputPath, output, error))
    {
        return false;
    }

    if (report != nullptr)
    {
        *report = localReport;
    }

    return true;
}

bool DffExporter::DetachCollisionFromDocument(ModelDocument& document, bool& detached,
                                              std::string& error) const
{
    detached = false;

    if (document.sourceBytes.empty())
    {
        error = "The DFF data is missing.";
        return false;
    }

    const bool hadGeneratedCollision =
        document.hasCollision || document.collisionExportMode == CollisionExportMode::AttachOrReplace;

    const bool readerReportedCollision = document.model.hasNormalCollision || document.model.hasSampCollision;

    std::vector<std::uint8_t> detachedBytes = document.sourceBytes;
    bool removedEmbeddedCollision = false;

    if (!RemoveEmbeddedCollision(detachedBytes, removedEmbeddedCollision, error))
    {
        return false;
    }

    if (readerReportedCollision && !removedEmbeddedCollision)
    {
        error = "ODFF found collision but could not remove it.";
        return false;
    }

    detached = removedEmbeddedCollision || hadGeneratedCollision || readerReportedCollision;

    if (!detached)
    {
        return true;
    }

    document.sourceBytes = std::move(detachedBytes);
    document.collision = {};
    document.importedCollisionBytes.clear();
    document.importedCollisionName.clear();
    document.importedCollisionFormat.clear();
    document.importedCollisionFromLibrary = false;
    document.hasCollision = false;
    document.collisionDetached = true;
    document.collisionExportMode = CollisionExportMode::PreserveSource;

    document.model.hasNormalCollision = false;
    document.model.normalCollisionValid = false;
    document.model.hasSampCollision = false;
    document.model.sampCollisionValid = false;
    document.model.collisionFormat.clear();

    return true;
}

bool DffExporter::BuildExportBytes(const ModelDocument& document, std::vector<std::uint8_t>& output,
                                   std::string& error, DffExportReport& report) const
{
    if (document.sourceBytes.empty())
    {
        error = "The DFF data is missing.";
        return false;
    }

    // Keep 2DFX lights on their original mesh.
    output = document.sourceBytes;

    if (!SanitizeExportNames(output, document.textureNameChanges, error, report))
    {
        return false;
    }

    if (document.vertexColorStateModified)
    {
        if (!ApplyVertexColorState(output, document.model, error))
        {
            return false;
        }
    }

    const bool sourceBreakable =
        std::any_of(document.model.geometries.begin(), document.model.geometries.end(),
                    [](const Geometry& geometry) { return geometry.hasBreakableModel; });
    if (document.breakableStateInitialized && document.breakableEnabled != sourceBreakable)
    {
        if (!ApplyBreakableModelState(output, document.model, document.breakableEnabled, error))
        {
            return false;
        }
    }

    if (document.collisionExportMode == CollisionExportMode::PreserveSource)
    {
        return true;
    }

    if (!document.hasCollision)
    {
        error = "No collision was made.";
        return false;
    }

    std::vector<std::uint8_t> collision = BuildCol3(document.collision);

    if (!preferSamp)
    {
        Col3::SetName(collision, 0, document.sourcePath.stem().u8string(), false);
    }
    return EmbedCollision(output, collision, error);
}

bool DffExporter::SanitizeExportNames(
    std::vector<std::uint8_t>& dffBytes,
    const std::vector<std::pair<std::string, std::string>>& textureNameChanges, std::string& error,
    DffExportReport& report) const
{
    ChunkLocation root{};
    if (!ReadChunk(dffBytes, 0, dffBytes.size(), root) || root.type != ChunkClump)
    {
        error = "The source file does not begin with a complete RenderWare clump.";
        return false;
    }

    std::vector<std::uint8_t> rebuilt;
    if (!RebuildChunkWithSafeNames(dffBytes, root, 0, 0, textureNameChanges, rebuilt, error, report))
    {
        return false;
    }

    // Keep everything after the first clump.
    rebuilt.insert(rebuilt.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(root.endOffset),
                   dffBytes.end());
    dffBytes = std::move(rebuilt);
    return true;
}

bool DffExporter::RebuildChunkWithSafeNames(
    const std::vector<std::uint8_t>& source, const ChunkLocation& chunk, std::uint32_t parentType,
    std::uint32_t grandparentType, const std::vector<std::pair<std::string, std::string>>& textureNameChanges,
    std::vector<std::uint8_t>& rebuilt, std::string& error, DffExportReport& report) const
{
    const bool isFrameName =
        parentType == ChunkExtension && grandparentType == ChunkFrameList && chunk.type == FrameNamePluginId;
    const bool isTextureName = parentType == ChunkTexture && chunk.type == ChunkString;

    if (isFrameName || isTextureName)
    {
        bool shortened = false;
        constexpr std::size_t maximumNameLength = 22;

        const std::vector<std::uint8_t>* nameBytes = &source;
        std::size_t nameOffset = chunk.dataOffset;
        std::size_t nameLength = chunk.length;
        std::vector<std::uint8_t> replacement;
        if (isTextureName && !textureNameChanges.empty())
        {
            std::string original;
            for (std::size_t index = chunk.dataOffset; index < chunk.endOffset && source[index] != 0; ++index)
            {
                original.push_back(static_cast<char>(source[index]));
            }
            auto sameName = [](const std::string& first, const std::string& second) {
                return first.size() == second.size() &&
                       std::equal(first.begin(), first.end(), second.begin(),
                                  [](unsigned char left, unsigned char right) {
                                      return std::tolower(left) == std::tolower(right);
                                  });
            };
            for (const auto& change : textureNameChanges)
            {
                if (sameName(original, change.first))
                {
                    replacement.assign(change.second.begin(), change.second.end());
                    replacement.push_back(0);
                    while ((replacement.size() & 3u) != 0u)
                    {
                        replacement.push_back(0);
                    }
                    nameBytes = &replacement;
                    nameOffset = 0;
                    nameLength = replacement.size();
                    break;
                }
            }
        }

        const std::vector<std::uint8_t> payload =
            SafeNamePayload(*nameBytes, nameOffset, nameLength, maximumNameLength, shortened);

        if (shortened)
        {
            if (isFrameName)
            {
                ++report.frameNamesShortened;
            }
            else
            {
                ++report.textureNamesShortened;
            }
        }

        rebuilt = BuildChunk(chunk.type, chunk.version, payload);
        return true;
    }

    // Leave unknown plugins intact.
    if (parentType == ChunkExtension || !IsChunkContainer(chunk.type))
    {
        rebuilt.assign(source.begin() + static_cast<std::ptrdiff_t>(chunk.headerOffset),
                       source.begin() + static_cast<std::ptrdiff_t>(chunk.endOffset));
        return true;
    }

    std::vector<std::uint8_t> payload;
    payload.reserve(chunk.length);
    std::size_t cursor = chunk.dataOffset;

    while (cursor < chunk.endOffset)
    {
        if (cursor + RenderWareChunkHeaderSize > chunk.endOffset)
        {
            error = "A RenderWare container has trailing data that cannot be safely rebuilt.";
            return false;
        }

        ChunkLocation child{};
        if (!ReadChunk(source, cursor, chunk.endOffset, child))
        {
            error = "A RenderWare child chunk is truncated while sanitizing export names.";
            return false;
        }

        std::vector<std::uint8_t> rebuiltChild;
        if (!RebuildChunkWithSafeNames(source, child, chunk.type, parentType, textureNameChanges,
                                       rebuiltChild, error, report))
        {
            return false;
        }

        payload.insert(payload.end(), rebuiltChild.begin(), rebuiltChild.end());
        cursor = child.endOffset;
    }

    rebuilt = BuildChunk(chunk.type, chunk.version, payload);
    return true;
}

bool DffExporter::ApplyVertexColorState(std::vector<std::uint8_t>& dffBytes, const ModelData& model,
                                        std::string& error) const
{
    ChunkLocation clump{};
    if (!ReadChunk(dffBytes, 0, dffBytes.size(), clump) || clump.type != ChunkClump)
    {
        error = "The source file does not contain a valid root clump.";
        return false;
    }

    std::vector<std::uint8_t> rebuiltClumpPayload;
    rebuiltClumpPayload.reserve(clump.length + 65536);
    std::size_t cursor = clump.dataOffset;
    std::size_t geometryIndex = 0;
    bool foundGeometryList = false;

    while (cursor + RenderWareChunkHeaderSize <= clump.endOffset)
    {
        ChunkLocation child{};
        if (!ReadChunk(dffBytes, cursor, clump.endOffset, child))
        {
            error = "The source DFF contains a damaged clump section.";
            return false;
        }

        if (child.type != ChunkGeometryList)
        {
            rebuiltClumpPayload.insert(rebuiltClumpPayload.end(),
                                       dffBytes.begin() + static_cast<std::ptrdiff_t>(child.headerOffset),
                                       dffBytes.begin() + static_cast<std::ptrdiff_t>(child.endOffset));
            cursor = child.endOffset;
            continue;
        }

        foundGeometryList = true;
        std::vector<std::uint8_t> rebuiltGeometryListPayload;
        rebuiltGeometryListPayload.reserve(child.length + 65536);
        std::size_t geometryCursor = child.dataOffset;

        while (geometryCursor + RenderWareChunkHeaderSize <= child.endOffset)
        {
            ChunkLocation geometryChild{};
            if (!ReadChunk(dffBytes, geometryCursor, child.endOffset, geometryChild))
            {
                error = "The source DFF contains a damaged geometry list.";
                return false;
            }

            if (geometryChild.type != ChunkGeometry)
            {
                rebuiltGeometryListPayload.insert(
                    rebuiltGeometryListPayload.end(),
                    dffBytes.begin() + static_cast<std::ptrdiff_t>(geometryChild.headerOffset),
                    dffBytes.begin() + static_cast<std::ptrdiff_t>(geometryChild.endOffset));
                geometryCursor = geometryChild.endOffset;
                continue;
            }

            if (geometryIndex >= model.geometries.size())
            {
                error = "The parsed geometry count does not match the source DFF.";
                return false;
            }

            const Geometry& geometry = model.geometries[geometryIndex++];
            const bool hasDayColors =
                geometry.colors.size() == geometry.vertices.size() && !geometry.vertices.empty();
            const bool hasNightColors =
                geometry.nightColors.size() == geometry.vertices.size() && !geometry.vertices.empty();

            std::vector<std::uint8_t> rebuiltGeometryPayload;
            rebuiltGeometryPayload.reserve(geometryChild.length + 65536);
            std::size_t itemCursor = geometryChild.dataOffset;
            bool foundStruct = false;
            bool foundExtension = false;

            while (itemCursor + RenderWareChunkHeaderSize <= geometryChild.endOffset)
            {
                ChunkLocation item{};
                if (!ReadChunk(dffBytes, itemCursor, geometryChild.endOffset, item))
                {
                    error = "The source DFF contains a damaged geometry section.";
                    return false;
                }

                if (item.type == ChunkStruct && !foundStruct)
                {
                    foundStruct = true;
                    if (item.length < 16)
                    {
                        error = "The geometry struct is too small to contain vertex-color data.";
                        return false;
                    }

                    const std::uint16_t oldFlags =
                        static_cast<std::uint16_t>(dffBytes[item.dataOffset]) |
                        (static_cast<std::uint16_t>(dffBytes[item.dataOffset + 1]) << 8);
                    const bool oldHasDayColors = (oldFlags & GeometryFlagPrelit) != 0;
                    const std::size_t oldColorBytes = oldHasDayColors ? geometry.vertices.size() * 4u : 0u;
                    const std::size_t oldRemainderOffset = item.dataOffset + 16u + oldColorBytes;

                    if (oldRemainderOffset > item.endOffset)
                    {
                        error = "The source DFF has truncated day vertex colors.";
                        return false;
                    }

                    std::vector<std::uint8_t> structPayload;
                    structPayload.reserve(item.length + geometry.vertices.size() * 4u);
                    structPayload.insert(
                        structPayload.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(item.dataOffset),
                        dffBytes.begin() + static_cast<std::ptrdiff_t>(item.dataOffset + 16u));

                    std::uint16_t newFlags = oldFlags;
                    if (hasDayColors)
                    {
                        newFlags |= GeometryFlagPrelit;
                    }
                    else
                    {
                        newFlags &= static_cast<std::uint16_t>(~GeometryFlagPrelit);
                    }
                    structPayload[0] = static_cast<std::uint8_t>(newFlags & 0xFFu);
                    structPayload[1] = static_cast<std::uint8_t>((newFlags >> 8) & 0xFFu);

                    if (hasDayColors)
                    {
                        for (const Color4& color : geometry.colors)
                        {
                            AppendU8(structPayload, color.r);
                            AppendU8(structPayload, color.g);
                            AppendU8(structPayload, color.b);
                            AppendU8(structPayload, color.a);
                        }
                    }

                    structPayload.insert(structPayload.end(),
                                         dffBytes.begin() + static_cast<std::ptrdiff_t>(oldRemainderOffset),
                                         dffBytes.begin() + static_cast<std::ptrdiff_t>(item.endOffset));

                    const std::vector<std::uint8_t> rebuiltStruct =
                        BuildChunk(ChunkStruct, item.version, structPayload);
                    rebuiltGeometryPayload.insert(rebuiltGeometryPayload.end(), rebuiltStruct.begin(),
                                                  rebuiltStruct.end());
                }
                else if (item.type == ChunkExtension)
                {
                    foundExtension = true;
                    std::vector<std::uint8_t> extensionPayload;
                    extensionPayload.reserve(item.length + geometry.vertices.size() * 4u + 32u);
                    std::size_t pluginCursor = item.dataOffset;

                    while (pluginCursor + RenderWareChunkHeaderSize <= item.endOffset)
                    {
                        ChunkLocation plugin{};
                        if (!ReadChunk(dffBytes, pluginCursor, item.endOffset, plugin))
                        {
                            error = "The source DFF contains a damaged geometry extension.";
                            return false;
                        }

                        if (plugin.type != ExtraVertexColorPluginId)
                        {
                            extensionPayload.insert(
                                extensionPayload.end(),
                                dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.headerOffset),
                                dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.endOffset));
                        }
                        pluginCursor = plugin.endOffset;
                    }

                    if (hasNightColors)
                    {
                        std::vector<std::uint8_t> nightPayload;
                        nightPayload.reserve(4u + geometry.nightColors.size() * 4u);
                        AppendU32(nightPayload, 1u);
                        for (const Color4& color : geometry.nightColors)
                        {
                            AppendU8(nightPayload, color.r);
                            AppendU8(nightPayload, color.g);
                            AppendU8(nightPayload, color.b);
                            AppendU8(nightPayload, color.a);
                        }
                        const std::vector<std::uint8_t> nightPlugin =
                            BuildChunk(ExtraVertexColorPluginId, item.version, nightPayload);
                        extensionPayload.insert(extensionPayload.end(), nightPlugin.begin(),
                                                nightPlugin.end());
                    }

                    const std::vector<std::uint8_t> rebuiltExtension =
                        BuildChunk(ChunkExtension, item.version, extensionPayload);
                    rebuiltGeometryPayload.insert(rebuiltGeometryPayload.end(), rebuiltExtension.begin(),
                                                  rebuiltExtension.end());
                }
                else
                {
                    rebuiltGeometryPayload.insert(
                        rebuiltGeometryPayload.end(),
                        dffBytes.begin() + static_cast<std::ptrdiff_t>(item.headerOffset),
                        dffBytes.begin() + static_cast<std::ptrdiff_t>(item.endOffset));
                }

                itemCursor = item.endOffset;
            }

            if (!foundStruct)
            {
                error = "The source DFF geometry struct is missing.";
                return false;
            }

            if (!foundExtension && hasNightColors)
            {
                std::vector<std::uint8_t> nightPayload;
                nightPayload.reserve(4u + geometry.nightColors.size() * 4u);
                AppendU32(nightPayload, 1u);
                for (const Color4& color : geometry.nightColors)
                {
                    AppendU8(nightPayload, color.r);
                    AppendU8(nightPayload, color.g);
                    AppendU8(nightPayload, color.b);
                    AppendU8(nightPayload, color.a);
                }
                const std::vector<std::uint8_t> nightPlugin =
                    BuildChunk(ExtraVertexColorPluginId, geometryChild.version, nightPayload);
                const std::vector<std::uint8_t> extension =
                    BuildChunk(ChunkExtension, geometryChild.version, nightPlugin);
                rebuiltGeometryPayload.insert(rebuiltGeometryPayload.end(), extension.begin(),
                                              extension.end());
            }

            const std::vector<std::uint8_t> rebuiltGeometry =
                BuildChunk(ChunkGeometry, geometryChild.version, rebuiltGeometryPayload);
            rebuiltGeometryListPayload.insert(rebuiltGeometryListPayload.end(), rebuiltGeometry.begin(),
                                              rebuiltGeometry.end());
            geometryCursor = geometryChild.endOffset;
        }

        const std::vector<std::uint8_t> rebuiltGeometryList =
            BuildChunk(ChunkGeometryList, child.version, rebuiltGeometryListPayload);
        rebuiltClumpPayload.insert(rebuiltClumpPayload.end(), rebuiltGeometryList.begin(),
                                   rebuiltGeometryList.end());
        cursor = child.endOffset;
    }

    if (!foundGeometryList || geometryIndex != model.geometries.size())
    {
        error = "The parsed geometry count does not match the source DFF.";
        return false;
    }

    std::vector<std::uint8_t> rebuiltClump = BuildChunk(ChunkClump, clump.version, rebuiltClumpPayload);
    rebuiltClump.insert(rebuiltClump.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(clump.endOffset),
                        dffBytes.end());
    dffBytes = std::move(rebuiltClump);
    return true;
}

bool DffExporter::ApplyBreakableModelState(std::vector<std::uint8_t>& dffBytes, const ModelData& model,
                                           bool enabled, std::string& error) const
{
    ChunkLocation clump{};
    if (!ReadChunk(dffBytes, 0, dffBytes.size(), clump) || clump.type != ChunkClump)
    {
        error = "The source file does not contain a valid root clump.";
        return false;
    }

    std::vector<std::uint8_t> rebuiltClumpPayload;
    rebuiltClumpPayload.reserve(clump.length + 4096);
    std::size_t cursor = clump.dataOffset;
    std::size_t geometryIndex = 0;
    bool foundGeometryList = false;

    while (cursor + RenderWareChunkHeaderSize <= clump.endOffset)
    {
        ChunkLocation child{};
        if (!ReadChunk(dffBytes, cursor, clump.endOffset, child))
        {
            error = "The source DFF contains a damaged clump section.";
            return false;
        }

        if (child.type != ChunkGeometryList)
        {
            rebuiltClumpPayload.insert(rebuiltClumpPayload.end(),
                                       dffBytes.begin() + static_cast<std::ptrdiff_t>(child.headerOffset),
                                       dffBytes.begin() + static_cast<std::ptrdiff_t>(child.endOffset));
            cursor = child.endOffset;
            continue;
        }

        foundGeometryList = true;
        std::vector<std::uint8_t> rebuiltGeometryListPayload;
        rebuiltGeometryListPayload.reserve(child.length + 4096);
        std::size_t geometryCursor = child.dataOffset;

        while (geometryCursor + RenderWareChunkHeaderSize <= child.endOffset)
        {
            ChunkLocation geometryChild{};
            if (!ReadChunk(dffBytes, geometryCursor, child.endOffset, geometryChild))
            {
                error = "The source DFF contains a damaged geometry list.";
                return false;
            }

            if (geometryChild.type != ChunkGeometry)
            {
                rebuiltGeometryListPayload.insert(
                    rebuiltGeometryListPayload.end(),
                    dffBytes.begin() + static_cast<std::ptrdiff_t>(geometryChild.headerOffset),
                    dffBytes.begin() + static_cast<std::ptrdiff_t>(geometryChild.endOffset));
                geometryCursor = geometryChild.endOffset;
                continue;
            }

            if (geometryIndex >= model.geometries.size())
            {
                error = "The parsed geometry count does not match the source DFF.";
                return false;
            }

            const Geometry& geometry = model.geometries[geometryIndex++];
            std::vector<std::uint8_t> rebuiltGeometryPayload;
            rebuiltGeometryPayload.reserve(geometryChild.length + 4096);
            std::size_t itemCursor = geometryChild.dataOffset;
            bool foundExtension = false;

            while (itemCursor + RenderWareChunkHeaderSize <= geometryChild.endOffset)
            {
                ChunkLocation item{};
                if (!ReadChunk(dffBytes, itemCursor, geometryChild.endOffset, item))
                {
                    error = "The source DFF contains a damaged geometry section.";
                    return false;
                }

                if (item.type != ChunkExtension)
                {
                    rebuiltGeometryPayload.insert(
                        rebuiltGeometryPayload.end(),
                        dffBytes.begin() + static_cast<std::ptrdiff_t>(item.headerOffset),
                        dffBytes.begin() + static_cast<std::ptrdiff_t>(item.endOffset));
                    itemCursor = item.endOffset;
                    continue;
                }

                foundExtension = true;
                std::vector<std::uint8_t> extensionPayload;
                extensionPayload.reserve(item.length + 4096);
                std::size_t pluginCursor = item.dataOffset;

                while (pluginCursor + RenderWareChunkHeaderSize <= item.endOffset)
                {
                    ChunkLocation plugin{};
                    if (!ReadChunk(dffBytes, pluginCursor, item.endOffset, plugin))
                    {
                        error = "The source DFF contains a damaged geometry extension.";
                        return false;
                    }

                    if (plugin.type != BreakableModelPluginId)
                    {
                        extensionPayload.insert(
                            extensionPayload.end(),
                            dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.headerOffset),
                            dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.endOffset));
                    }
                    pluginCursor = plugin.endOffset;
                }

                if (enabled)
                {
                    const std::vector<std::uint8_t> breakable = BuildBreakablePlugin(geometry, item.version);
                    extensionPayload.insert(extensionPayload.end(), breakable.begin(), breakable.end());
                }

                const std::vector<std::uint8_t> rebuiltExtension =
                    BuildChunk(ChunkExtension, item.version, extensionPayload);
                rebuiltGeometryPayload.insert(rebuiltGeometryPayload.end(), rebuiltExtension.begin(),
                                              rebuiltExtension.end());

                itemCursor = item.endOffset;
            }

            if (!foundExtension && enabled)
            {
                const std::vector<std::uint8_t> breakable =
                    BuildBreakablePlugin(geometry, geometryChild.version);
                const std::vector<std::uint8_t> extension =
                    BuildChunk(ChunkExtension, geometryChild.version, breakable);
                rebuiltGeometryPayload.insert(rebuiltGeometryPayload.end(), extension.begin(),
                                              extension.end());
            }

            const std::vector<std::uint8_t> rebuiltGeometry =
                BuildChunk(ChunkGeometry, geometryChild.version, rebuiltGeometryPayload);
            rebuiltGeometryListPayload.insert(rebuiltGeometryListPayload.end(), rebuiltGeometry.begin(),
                                              rebuiltGeometry.end());

            geometryCursor = geometryChild.endOffset;
        }

        const std::vector<std::uint8_t> rebuiltGeometryList =
            BuildChunk(ChunkGeometryList, child.version, rebuiltGeometryListPayload);
        rebuiltClumpPayload.insert(rebuiltClumpPayload.end(), rebuiltGeometryList.begin(),
                                   rebuiltGeometryList.end());
        cursor = child.endOffset;
    }

    if (!foundGeometryList)
    {
        error = "The source DFF does not contain a geometry list.";
        return false;
    }

    if (geometryIndex != model.geometries.size())
    {
        error = "The parsed geometry count does not match the source DFF.";
        return false;
    }

    std::vector<std::uint8_t> rebuilt = BuildChunk(ChunkClump, clump.version, rebuiltClumpPayload);
    rebuilt.insert(rebuilt.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(clump.endOffset),
                   dffBytes.end());
    dffBytes = std::move(rebuilt);
    return true;
}

std::vector<std::uint8_t> DffExporter::BuildBreakablePlugin(const Geometry& geometry,
                                                            std::uint32_t version) const
{
    std::vector<std::uint8_t> payload;

    const std::size_t vertexCount =
        std::min<std::size_t>(geometry.vertices.size(), std::numeric_limits<std::uint16_t>::max());
    const std::size_t triangleCount =
        std::min<std::size_t>(geometry.triangles.size(), std::numeric_limits<std::uint16_t>::max());
    const std::size_t materialCount =
        std::min<std::size_t>(geometry.materials.size(), std::numeric_limits<std::uint16_t>::max());

    // DragonFF writes 0x64646464 for breakable meshes.
    AppendU32(payload, 0x64646464u);
    AppendU32(payload, 1u);

    AppendU16(payload, static_cast<std::uint16_t>(vertexCount));
    AppendU16(payload, 0u);
    AppendU32(payload, 0u); // position offset
    AppendU32(payload, 0u); // uv offset
    AppendU32(payload, 0u); // prelight offset

    AppendU16(payload, static_cast<std::uint16_t>(triangleCount));
    AppendU16(payload, 0u);
    AppendU32(payload, 0u); // vertex index offset
    AppendU32(payload, 0u); // material index offset

    AppendU16(payload, static_cast<std::uint16_t>(materialCount));
    AppendU16(payload, 0u);
    AppendU32(payload, 0u); // texture block offset
    AppendU32(payload, 0u); // texture name offset
    AppendU32(payload, 0u); // texture mask offset
    AppendU32(payload, 0u); // ambient colour offset

    for (std::size_t index = 0; index < vertexCount; ++index)
    {
        const Vec3& position = geometry.vertices[index];
        AppendF32(payload, position.x);
        AppendF32(payload, position.y);
        AppendF32(payload, position.z);
    }

    for (std::size_t index = 0; index < vertexCount; ++index)
    {
        Vec2 uv{};
        if (index < geometry.texCoords.size())
        {
            uv = geometry.texCoords[index];
        }
        AppendF32(payload, uv.x);
        AppendF32(payload, uv.y);
    }

    for (std::size_t index = 0; index < vertexCount; ++index)
    {
        Color4 color{255, 255, 255, 255};
        if (index < geometry.colors.size())
        {
            color = geometry.colors[index];
        }
        AppendU8(payload, color.r);
        AppendU8(payload, color.g);
        AppendU8(payload, color.b);
        AppendU8(payload, color.a);
    }

    for (std::size_t index = 0; index < triangleCount; ++index)
    {
        const Triangle& triangle = geometry.triangles[index];
        AppendU16(payload, static_cast<std::uint16_t>(triangle.a));
        AppendU16(payload, static_cast<std::uint16_t>(triangle.b));
        AppendU16(payload, static_cast<std::uint16_t>(triangle.c));
    }

    for (std::size_t index = 0; index < triangleCount; ++index)
    {
        const Triangle& triangle = geometry.triangles[index];
        const std::uint16_t material = materialCount == 0 ? 0u
                                                          : static_cast<std::uint16_t>(std::min<std::size_t>(
                                                                triangle.materialIndex, materialCount - 1));
        AppendU16(payload, material);
    }

    auto appendFixed32 = [&](const std::string& text) {
        char bytes[32]{};
        const std::size_t count = std::min<std::size_t>(text.size(), 31u);
        if (count != 0)
        {
            std::memcpy(bytes, text.data(), count);
        }
        payload.insert(payload.end(), reinterpret_cast<const std::uint8_t*>(bytes),
                       reinterpret_cast<const std::uint8_t*>(bytes) + sizeof(bytes));
    };

    for (std::size_t index = 0; index < materialCount; ++index)
    {
        appendFixed32(geometry.materials[index].textureName);
    }
    for (std::size_t index = 0; index < materialCount; ++index)
    {
        appendFixed32(geometry.materials[index].maskName);
    }
    for (std::size_t index = 0; index < materialCount; ++index)
    {
        const Color4& color = geometry.materials[index].color;
        AppendF32(payload, static_cast<float>(color.r) / 255.0f);
        AppendF32(payload, static_cast<float>(color.g) / 255.0f);
        AppendF32(payload, static_cast<float>(color.b) / 255.0f);
    }

    return BuildChunk(BreakableModelPluginId, version, payload);
}

bool DffExporter::EnsureRenderWareLights(std::vector<std::uint8_t>& dffBytes, const ModelData& model,
                                         std::string& error) const
{
    if (model.omniLightCount == 0)
    {
        return true;
    }

    ChunkLocation clump{};
    if (!ReadChunk(dffBytes, 0, dffBytes.size(), clump) || clump.type != ChunkClump)
    {
        error = "The source file does not contain a valid root clump.";
        return false;
    }

    ChunkLocation clumpStruct{};
    ChunkLocation firstClumpExtension{};
    bool foundStruct = false;
    bool foundExtension = false;

    struct ExistingLight
    {
        ChunkLocation frameSection{};
        ChunkLocation lightSection{};
    };

    std::vector<ExistingLight> existingLights;
    std::size_t actualLightChunkCount = 0;
    std::size_t unpairedLightChunkCount = 0;
    ChunkLocation pendingFrameSection{};
    bool hasPendingFrameSection = false;
    std::size_t cursor = clump.dataOffset;

    while (cursor + RenderWareChunkHeaderSize <= clump.endOffset)
    {
        ChunkLocation child{};
        if (!ReadChunk(dffBytes, cursor, clump.endOffset, child))
        {
            error = "The source DFF contains a damaged clump section.";
            return false;
        }

        if (!foundStruct && child.type == ChunkStruct)
        {
            clumpStruct = child;
            foundStruct = true;
        }

        if (!foundExtension && child.type == ChunkExtension)
        {
            firstClumpExtension = child;
            foundExtension = true;
        }

        if (child.type == ChunkStruct && child.length == 4)
        {
            pendingFrameSection = child;
            hasPendingFrameSection = true;
        }
        else if (child.type == ChunkLight)
        {
            ++actualLightChunkCount;
            if (hasPendingFrameSection)
            {
                existingLights.push_back({pendingFrameSection, child});
            }
            else
            {
                ++unpairedLightChunkCount;
            }
            hasPendingFrameSection = false;
        }
        else
        {
            hasPendingFrameSection = false;
        }

        cursor = child.endOffset;
    }

    if (!foundStruct || clumpStruct.length < 12)
    {
        error = "The clump does not have room for its Light section count.";
        return false;
    }

    struct PendingLight
    {
        std::uint32_t frameIndex = 0;
        const Effect2D* effect = nullptr;
    };

    std::vector<PendingLight> pendingLights;
    std::vector<bool> usedFrames(model.frames.size(), false);

    auto addGeometryLights = [&](const Geometry& geometry, const Mat4& transform) {
        for (const Effect2D& effect : geometry.effects2d)
        {
            if (effect.type != 0)
            {
                continue;
            }

            const Vec3 position = TransformPoint(transform, effect.position);
            std::size_t bestFrame = model.frames.size();
            float bestDistanceSquared = std::numeric_limits<float>::max();

            for (std::size_t frameIndex = 0; frameIndex < model.frames.size(); ++frameIndex)
            {
                if (usedFrames[frameIndex])
                {
                    continue;
                }

                const Mat4& world = model.frames[frameIndex].worldTransform;
                const Vec3 framePosition{world.m[12], world.m[13], world.m[14]};
                const Vec3 difference = framePosition - position;
                const float distanceSquared = Dot(difference, difference);

                if (distanceSquared < bestDistanceSquared)
                {
                    bestDistanceSquared = distanceSquared;
                    bestFrame = frameIndex;
                }
            }

            if (bestFrame < model.frames.size() && bestDistanceSquared <= 0.01f)
            {
                usedFrames[bestFrame] = true;
                pendingLights.push_back({static_cast<std::uint32_t>(bestFrame), &effect});
            }
        }
    };

    if (!model.atomics.empty())
    {
        for (const Atomic& atomic : model.atomics)
        {
            if (atomic.geometryIndex < 0 ||
                static_cast<std::size_t>(atomic.geometryIndex) >= model.geometries.size())
            {
                continue;
            }

            Mat4 transform{};
            if (atomic.frameIndex >= 0 && static_cast<std::size_t>(atomic.frameIndex) < model.frames.size())
            {
                transform = model.frames[static_cast<std::size_t>(atomic.frameIndex)].worldTransform;
            }

            addGeometryLights(model.geometries[static_cast<std::size_t>(atomic.geometryIndex)], transform);
        }
    }
    else
    {
        for (const Geometry& geometry : model.geometries)
        {
            addGeometryLights(geometry, Mat4{});
        }
    }

    if (pendingLights.size() != model.omniLightCount)
    {
        error = "A 2DFX light does not have a matching Light frame.";
        return false;
    }

    std::sort(pendingLights.begin(), pendingLights.end(),
              [](const PendingLight& left, const PendingLight& right) {
                  return left.frameIndex < right.frameIndex;
              });

    if (actualLightChunkCount != 0)
    {
        if (unpairedLightChunkCount != 0 || existingLights.size() != actualLightChunkCount)
        {
            error = "The source DFF contains an unpaired or damaged Light section.";
            return false;
        }

        if (existingLights.size() != pendingLights.size())
        {
            error = "The actual RenderWare Light chunks do not match the 2DFX omni lights.";
            return false;
        }

        for (std::size_t index = 0; index < pendingLights.size(); ++index)
        {
            const PendingLight& expected = pendingLights[index];
            const ExistingLight& existing = existingLights[index];

            ChunkLocation lightStruct{};
            if (!ReadChunk(dffBytes, existing.lightSection.dataOffset, existing.lightSection.endOffset,
                           lightStruct) ||
                lightStruct.type != ChunkStruct || lightStruct.length < 24)
            {
                error = "The source DFF contains a damaged Light value section.";
                return false;
            }

            WriteU32(dffBytes, existing.frameSection.dataOffset, expected.frameIndex);

            const std::size_t valueOffset = lightStruct.dataOffset;

            // Keep the original light radius.
            WriteF32(dffBytes, valueOffset + 4, static_cast<float>(expected.effect->color.r) / 255.0f);
            WriteF32(dffBytes, valueOffset + 8, static_cast<float>(expected.effect->color.g) / 255.0f);
            WriteF32(dffBytes, valueOffset + 12, static_cast<float>(expected.effect->color.b) / 255.0f);
            WriteF32(dffBytes, valueOffset + 16, 0.0f);
            WriteU16(dffBytes, valueOffset + 20, 3);
            WriteU16(dffBytes, valueOffset + 22, 0x80);
        }

        // Some DFFs declare zero lights but contain light records.
        return true;
    }

    std::vector<std::uint8_t> lightSections;
    const float newLightRadius = model.trafficLightSignature ? 1.0f : 200.0f;

    for (const PendingLight& light : pendingLights)
    {
        std::vector<std::uint8_t> framePayload;
        AppendU32(framePayload, light.frameIndex);
        const std::vector<std::uint8_t> frameSection = BuildChunk(ChunkStruct, clump.version, framePayload);

        std::vector<std::uint8_t> lightStructPayload;
        AppendF32(lightStructPayload, newLightRadius);
        AppendF32(lightStructPayload, static_cast<float>(light.effect->color.r) / 255.0f);
        AppendF32(lightStructPayload, static_cast<float>(light.effect->color.g) / 255.0f);
        AppendF32(lightStructPayload, static_cast<float>(light.effect->color.b) / 255.0f);
        AppendF32(lightStructPayload, 0.0f);
        AppendU16(lightStructPayload, 3);
        AppendU16(lightStructPayload, 0x80);

        const std::vector<std::uint8_t> lightStruct =
            BuildChunk(ChunkStruct, clump.version, lightStructPayload);
        const std::vector<std::uint8_t> lightExtension = BuildChunk(ChunkExtension, clump.version, {});

        std::vector<std::uint8_t> lightPayload;
        lightPayload.insert(lightPayload.end(), lightStruct.begin(), lightStruct.end());
        lightPayload.insert(lightPayload.end(), lightExtension.begin(), lightExtension.end());
        const std::vector<std::uint8_t> lightSection = BuildChunk(ChunkLight, clump.version, lightPayload);

        lightSections.insert(lightSections.end(), frameSection.begin(), frameSection.end());
        lightSections.insert(lightSections.end(), lightSection.begin(), lightSection.end());
    }

    const std::size_t insertOffset = foundExtension ? firstClumpExtension.headerOffset : clump.endOffset;

    dffBytes.insert(dffBytes.begin() + static_cast<std::ptrdiff_t>(insertOffset), lightSections.begin(),
                    lightSections.end());

    const std::uint32_t declaredCount =
        model.trafficLightSignature ? static_cast<std::uint32_t>(pendingLights.size()) : 0;
    WriteU32(dffBytes, clumpStruct.dataOffset + 4, declaredCount);

    const std::uint64_t newClumpLength = static_cast<std::uint64_t>(clump.length) + lightSections.size();
    if (newClumpLength > std::numeric_limits<std::uint32_t>::max())
    {
        error = "The rebuilt DFF is too large.";
        return false;
    }

    WriteU32(dffBytes, 4, static_cast<std::uint32_t>(newClumpLength));
    return true;
}
bool DffExporter::RemoveEmbeddedCollision(std::vector<std::uint8_t>& dffBytes, bool& removedCollision,
                                          std::string& error) const
{
    removedCollision = false;
    ChunkLocation clump{};

    if (!ReadChunk(dffBytes, 0, dffBytes.size(), clump) || clump.type != ChunkClump)
    {
        error = "The source file does not contain a valid root RenderWare clump.";
        return false;
    }

    std::vector<std::uint8_t> clumpPayload;
    clumpPayload.reserve(clump.length);

    bool removedAnyCollision = false;
    std::size_t cursor = clump.dataOffset;

    while (cursor + RenderWareChunkHeaderSize <= clump.endOffset)
    {
        ChunkLocation child{};

        if (!ReadChunk(dffBytes, cursor, clump.endOffset, child))
        {
            error = "The source DFF contains a malformed top-level clump child.";
            return false;
        }

        if (child.type != ChunkExtension)
        {
            clumpPayload.insert(clumpPayload.end(),
                                dffBytes.begin() + static_cast<std::ptrdiff_t>(child.headerOffset),
                                dffBytes.begin() + static_cast<std::ptrdiff_t>(child.endOffset));

            cursor = child.endOffset;
            continue;
        }

        std::vector<std::uint8_t> extensionPayload;
        extensionPayload.reserve(child.length);
        bool removedCollisionFromExtension = false;
        std::size_t pluginCursor = child.dataOffset;

        while (pluginCursor + RenderWareChunkHeaderSize <= child.endOffset)
        {
            ChunkLocation plugin{};

            if (!ReadChunk(dffBytes, pluginCursor, child.endOffset, plugin))
            {
                extensionPayload.insert(extensionPayload.end(),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(pluginCursor),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(child.endOffset));

                pluginCursor = child.endOffset;
                break;
            }

            if (IsCollisionPlugin(plugin.type))
            {
                removedAnyCollision = true;
                removedCollisionFromExtension = true;
            }
            else
            {
                extensionPayload.insert(extensionPayload.end(),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.headerOffset),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.endOffset));
            }

            pluginCursor = plugin.endOffset;
        }

        if (pluginCursor < child.endOffset)
        {
            extensionPayload.insert(extensionPayload.end(),
                                    dffBytes.begin() + static_cast<std::ptrdiff_t>(pluginCursor),
                                    dffBytes.begin() + static_cast<std::ptrdiff_t>(child.endOffset));
        }

        if (!extensionPayload.empty() || !removedCollisionFromExtension)
        {
            const std::vector<std::uint8_t> rebuiltExtension =
                BuildChunk(ChunkExtension, child.version, extensionPayload);

            clumpPayload.insert(clumpPayload.end(), rebuiltExtension.begin(), rebuiltExtension.end());
        }

        cursor = child.endOffset;
    }

    if (cursor < clump.endOffset)
    {
        clumpPayload.insert(clumpPayload.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(cursor),
                            dffBytes.begin() + static_cast<std::ptrdiff_t>(clump.endOffset));
    }

    if (!removedAnyCollision)
    {
        return true;
    }

    removedCollision = true;

    const std::vector<std::uint8_t> rebuiltClump = BuildChunk(ChunkClump, clump.version, clumpPayload);

    std::vector<std::uint8_t> rebuilt;
    rebuilt.reserve(dffBytes.size() - (clump.endOffset - clump.headerOffset) + rebuiltClump.size());

    rebuilt.insert(rebuilt.end(), dffBytes.begin(),
                   dffBytes.begin() + static_cast<std::ptrdiff_t>(clump.headerOffset));

    rebuilt.insert(rebuilt.end(), rebuiltClump.begin(), rebuiltClump.end());

    rebuilt.insert(rebuilt.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(clump.endOffset),
                   dffBytes.end());

    dffBytes = std::move(rebuilt);
    return true;
}

bool DffExporter::EmbedCollision(std::vector<std::uint8_t>& dffBytes,
                                 const std::vector<std::uint8_t>& col3Bytes, std::string& error) const
{
    bool removedExistingCollision = false;
    if (!RemoveEmbeddedCollision(dffBytes, removedExistingCollision, error))
    {
        return false;
    }

    ChunkLocation clump{};

    if (!ReadChunk(dffBytes, 0, dffBytes.size(), clump) || clump.type != ChunkClump)
    {
        error = "The source file does not contain a valid root RenderWare clump.";
        return false;
    }

    ChunkLocation clumpExtension{};
    bool foundClumpExtension = false;

    std::size_t cursor = clump.dataOffset;

    while (cursor + RenderWareChunkHeaderSize <= clump.endOffset)
    {
        ChunkLocation child{};

        if (!ReadChunk(dffBytes, cursor, clump.endOffset, child))
        {
            error = "The source DFF contains a malformed top-level clump child.";
            return false;
        }

        if (child.type == ChunkExtension)
        {
            clumpExtension = child;
            foundClumpExtension = true;
        }

        cursor = child.endOffset;
    }

    const std::vector<std::uint8_t> collisionPlugin =
        BuildChunk(preferSamp ? SampCollisionPluginId : NormalCollisionPluginId, clump.version, col3Bytes);

    std::vector<std::uint8_t> replacementExtension;

    if (foundClumpExtension)
    {
        std::vector<std::uint8_t> extensionPayload;
        std::size_t pluginCursor = clumpExtension.dataOffset;

        while (pluginCursor + RenderWareChunkHeaderSize <= clumpExtension.endOffset)
        {
            ChunkLocation plugin{};

            if (!ReadChunk(dffBytes, pluginCursor, clumpExtension.endOffset, plugin))
            {
                extensionPayload.insert(
                    extensionPayload.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(pluginCursor),
                    dffBytes.begin() + static_cast<std::ptrdiff_t>(clumpExtension.endOffset));

                pluginCursor = clumpExtension.endOffset;
                break;
            }

            if (!IsCollisionPlugin(plugin.type))
            {
                extensionPayload.insert(extensionPayload.end(),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.headerOffset),
                                        dffBytes.begin() + static_cast<std::ptrdiff_t>(plugin.endOffset));
            }

            pluginCursor = plugin.endOffset;
        }

        if (pluginCursor < clumpExtension.endOffset)
        {
            extensionPayload.insert(extensionPayload.end(),
                                    dffBytes.begin() + static_cast<std::ptrdiff_t>(pluginCursor),
                                    dffBytes.begin() + static_cast<std::ptrdiff_t>(clumpExtension.endOffset));
        }

        extensionPayload.insert(extensionPayload.end(), collisionPlugin.begin(), collisionPlugin.end());

        replacementExtension = BuildChunk(ChunkExtension, clumpExtension.version, extensionPayload);
    }
    else
    {
        replacementExtension = BuildChunk(ChunkExtension, clump.version, collisionPlugin);
    }

    std::vector<std::uint8_t> rebuilt;
    rebuilt.reserve(dffBytes.size() + replacementExtension.size() + collisionPlugin.size());

    std::size_t replacedStart = clump.endOffset;
    std::size_t replacedEnd = clump.endOffset;

    if (foundClumpExtension)
    {
        replacedStart = clumpExtension.headerOffset;
        replacedEnd = clumpExtension.endOffset;
    }

    rebuilt.insert(rebuilt.end(), dffBytes.begin(),
                   dffBytes.begin() + static_cast<std::ptrdiff_t>(replacedStart));

    rebuilt.insert(rebuilt.end(), replacementExtension.begin(), replacementExtension.end());

    rebuilt.insert(rebuilt.end(), dffBytes.begin() + static_cast<std::ptrdiff_t>(replacedEnd),
                   dffBytes.end());

    const std::ptrdiff_t delta = static_cast<std::ptrdiff_t>(replacementExtension.size()) -
                                 static_cast<std::ptrdiff_t>(replacedEnd - replacedStart);

    const std::int64_t newClumpLength =
        static_cast<std::int64_t>(clump.length) + static_cast<std::int64_t>(delta);

    if (newClumpLength < 0 || newClumpLength > std::numeric_limits<std::uint32_t>::max())
    {
        error = "The rebuilt clump length is outside the RenderWare limit.";
        return false;
    }

    WriteU32(rebuilt, 4, static_cast<std::uint32_t>(newClumpLength));

    dffBytes = std::move(rebuilt);
    return true;
}

std::vector<std::uint8_t> DffExporter::BuildCol3(const CollisionData& collision) const
{
    std::vector<std::uint8_t> sectionData;

    const bool writeBox = collision.mode == CollisionMode::Box && collision.bounds.valid;

    const bool writeMesh =
        collision.mode == CollisionMode::MeshFaces && !collision.vertices.empty() && !collision.faces.empty();

    const std::uint16_t sphereCount = 0;
    const std::uint16_t boxCount = writeBox ? 1 : 0;

    const std::size_t limitedFaceCount =
        std::min<std::size_t>(collision.faces.size(), std::numeric_limits<std::uint16_t>::max());

    const std::uint16_t faceCount = writeMesh ? static_cast<std::uint16_t>(limitedFaceCount) : 0;

    std::uint32_t flags = 0;

    if (writeBox || writeMesh)
    {
        flags |= 2;
    }

    const std::uint32_t spheresOffset = Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    const std::uint32_t boxesOffset = Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    if (writeBox)
    {
        AppendF32(sectionData, collision.bounds.minimum.x);
        AppendF32(sectionData, collision.bounds.minimum.y);
        AppendF32(sectionData, collision.bounds.minimum.z);

        AppendF32(sectionData, collision.bounds.maximum.x);
        AppendF32(sectionData, collision.bounds.maximum.y);
        AppendF32(sectionData, collision.bounds.maximum.z);

        AppendU8(sectionData, 0);
        AppendU8(sectionData, 0);
        AppendU8(sectionData, 255);
        AppendU8(sectionData, 255);
    }

    const std::uint32_t linesOffset = 0;

    const std::uint32_t verticesOffset =
        Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    if (writeMesh)
    {
        for (const Vec3& vertex : collision.vertices)
        {
            AppendI16(sectionData, CompressCoordinate(vertex.x));
            AppendI16(sectionData, CompressCoordinate(vertex.y));
            AppendI16(sectionData, CompressCoordinate(vertex.z));
        }
    }

    const std::uint32_t facesOffset = Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    if (writeMesh)
    {
        for (std::size_t index = 0; index < limitedFaceCount; ++index)
        {
            const CollisionFace& face = collision.faces[index];

            AppendU16(sectionData, face.a);
            AppendU16(sectionData, face.b);
            AppendU16(sectionData, face.c);
            AppendU8(sectionData, face.material);
            AppendU8(sectionData, face.light);
        }
    }

    const std::uint32_t trianglePlanesOffset = 0;

    const std::uint32_t shadowFaceCount = 0;
    const std::uint32_t shadowVerticesOffset =
        Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    const std::uint32_t shadowFacesOffset =
        Col3HeaderOffsetBase + static_cast<std::uint32_t>(sectionData.size());

    Bounds bounds = collision.bounds;

    if (!bounds.valid)
    {
        bounds.minimum = {};
        bounds.maximum = {};
        bounds.valid = true;
    }

    const Vec3 center = bounds.Center();
    const float radius = bounds.Radius();

    std::vector<std::uint8_t> body;
    body.reserve(112 + sectionData.size());

    AppendF32(body, bounds.minimum.x);
    AppendF32(body, bounds.minimum.y);
    AppendF32(body, bounds.minimum.z);

    AppendF32(body, bounds.maximum.x);
    AppendF32(body, bounds.maximum.y);
    AppendF32(body, bounds.maximum.z);

    AppendF32(body, center.x);
    AppendF32(body, center.y);
    AppendF32(body, center.z);
    AppendF32(body, radius);

    AppendU16(body, sphereCount);
    AppendU16(body, boxCount);
    AppendU16(body, faceCount);
    AppendU8(body, 0);
    AppendU8(body, 0);

    AppendU32(body, flags);
    AppendU32(body, spheresOffset);
    AppendU32(body, boxesOffset);
    AppendU32(body, linesOffset);
    AppendU32(body, verticesOffset);
    AppendU32(body, facesOffset);
    AppendU32(body, trianglePlanesOffset);

    AppendU32(body, shadowFaceCount);
    AppendU32(body, shadowVerticesOffset);
    AppendU32(body, shadowFacesOffset);

    body.insert(body.end(), sectionData.begin(), sectionData.end());

    std::vector<std::uint8_t> file;
    file.reserve(32 + body.size());

    AppendU8(file, static_cast<std::uint8_t>('C'));
    AppendU8(file, static_cast<std::uint8_t>('O'));
    AppendU8(file, static_cast<std::uint8_t>('L'));
    AppendU8(file, static_cast<std::uint8_t>('3'));

    AppendU32(file, static_cast<std::uint32_t>(24 + body.size()));

    const char sampName[] = "samp";

    for (std::size_t index = 0; index < 22; ++index)
    {
        const std::uint8_t value =
            index < sizeof(sampName) - 1 ? static_cast<std::uint8_t>(sampName[index]) : 0;

        AppendU8(file, value);
    }

    AppendU16(file, 0);
    file.insert(file.end(), body.begin(), body.end());

    return file;
}

bool DffExporter::ReadChunk(const std::vector<std::uint8_t>& bytes, std::size_t headerOffset,
                            std::size_t containerEnd, ChunkLocation& chunk) const
{
    if (headerOffset > containerEnd || containerEnd > bytes.size() ||
        containerEnd - headerOffset < RenderWareChunkHeaderSize)
    {
        return false;
    }

    chunk.type = ReadU32(bytes, headerOffset);
    chunk.length = ReadU32(bytes, headerOffset + 4);
    chunk.version = ReadU32(bytes, headerOffset + 8);
    chunk.headerOffset = headerOffset;
    chunk.dataOffset = headerOffset + RenderWareChunkHeaderSize;

    if (chunk.length > containerEnd - chunk.dataOffset)
    {
        return false;
    }

    chunk.endOffset = chunk.dataOffset + chunk.length;
    return true;
}

std::vector<std::uint8_t> DffExporter::BuildChunk(std::uint32_t type, std::uint32_t version,
                                                  const std::vector<std::uint8_t>& payload) const
{
    std::vector<std::uint8_t> chunk;
    chunk.reserve(RenderWareChunkHeaderSize + payload.size());

    AppendU32(chunk, type);
    AppendU32(chunk, static_cast<std::uint32_t>(payload.size()));
    AppendU32(chunk, version);
    chunk.insert(chunk.end(), payload.begin(), payload.end());

    return chunk;
}

std::uint32_t DffExporter::ReadU32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
    return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

void DffExporter::WriteU32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value)
{
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
}

void DffExporter::WriteU16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value)
{
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

void DffExporter::WriteF32(std::vector<std::uint8_t>& bytes, std::size_t offset, float value)
{
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    WriteU32(bytes, offset, bits);
}

void DffExporter::AppendU8(std::vector<std::uint8_t>& bytes, std::uint8_t value)
{
    bytes.push_back(value);
}

void DffExporter::AppendU16(std::vector<std::uint8_t>& bytes, std::uint16_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

void DffExporter::AppendI16(std::vector<std::uint8_t>& bytes, std::int16_t value)
{
    AppendU16(bytes, static_cast<std::uint16_t>(value));
}

void DffExporter::AppendU32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

void DffExporter::AppendF32(std::vector<std::uint8_t>& bytes, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    AppendU32(bytes, bits);
}

std::int16_t DffExporter::CompressCoordinate(float value)
{
    if (!std::isfinite(value))
    {
        return 0;
    }

    const float scaled = std::round(value * 128.0f);
    const float clamped = std::clamp(scaled, static_cast<float>(std::numeric_limits<std::int16_t>::min()),
                                     static_cast<float>(std::numeric_limits<std::int16_t>::max()));

    return static_cast<std::int16_t>(clamped);
}
