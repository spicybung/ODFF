#pragma once

#include "CollisionBuilder.h"
#include "ModelTypes.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

enum class ModelValidationState
{
    NotScanned,
    Passed,
    Failed
};

enum class CollisionExportMode
{
    PreserveSource,
    AttachOrReplace
};

struct ModelDocument
{
    std::filesystem::path sourcePath;
    std::string displayName;
    std::vector<std::uint8_t> sourceBytes;
    ModelData model;
    std::vector<std::uint8_t> beforePose;
    CollisionData collision;
    std::vector<std::uint8_t> importedCollisionBytes;
    std::string importedCollisionName;
    std::string importedCollisionFormat;
    bool importedCollisionFromLibrary = false;
    bool loaded = false;
    bool loadAttempted = false;
    ModelValidationState validationState = ModelValidationState::NotScanned;
    bool clumpValid = false;
    bool atomicsValid = false;
    bool extensionsValid = false;
    std::size_t scannedAtomicCount = 0;
    std::size_t scannedExtensionCount = 0;
    std::string validationError;
    bool hasCollision = false;
    bool collisionDetached = false;
    CollisionExportMode collisionExportMode = CollisionExportMode::PreserveSource;
    bool dynamicLighting = false;
    bool showNightVertexColors = false;
    std::vector<std::vector<Color4>> beforeBake;
    bool bakedNight = false;
    bool vertexColorStateModified = false;
    bool materialStateModified = false;
    bool residentProjectData = false;
    std::vector<std::pair<std::string, std::string>> textureNameChanges;
    bool hasUnsavedChanges = false;
    bool vertexPaintMode = false;
    bool vertexPaintNight = false;
    float vertexPaintBrushRadius = 18.0f;
    bool vertexPaintThrough = false;
    Color4 dayVertexPaintColor{255, 255, 255, 255};
    Color4 nightVertexPaintColor{72, 82, 112, 255};
    bool breakableEnabled = false;
    bool breakableStateInitialized = false;
};
