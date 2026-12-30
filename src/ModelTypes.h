#pragma once

#include "MathTypes.h"

#include <cstdint>
#include <string>
#include <vector>

struct Triangle
{
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t c = 0;
    std::uint16_t materialIndex = 0;
};

struct MaterialInfo
{
    Color4 color{};
    std::string textureName;
    std::string maskName;
};

struct Effect2D
{
    Vec3 position{};
    std::uint32_t type = 0;
    Color4 color{};
    float coronaFarClip = 0.0f;
    float pointLightRange = 0.0f;
    float coronaSize = 0.0f;
    float shadowSize = 0.0f;
    std::uint8_t showMode = 0;
    std::uint8_t reflectionEnabled = 0;
    std::uint8_t flareType = 0;
    std::uint8_t shadowColorMultiplier = 0;
    std::uint8_t flags1 = 0;
    std::string coronaTextureName;
    std::string shadowTextureName;
    std::uint8_t shadowZDistance = 0;
    std::uint8_t flags2 = 0;
    Vec3 lookDirection{};
    bool hasLookDirection = false;
    std::vector<std::uint8_t> rawPayload;
    bool payloadValid = false;
};

struct Geometry
{
    std::string name;
    std::uint16_t flags = 0;
    std::vector<Vec3> vertices;
    std::vector<Vec3> normals;
    std::vector<Vec2> texCoords;
    std::vector<Color4> colors;
    std::vector<Color4> nightColors;
    std::vector<Triangle> triangles;
    std::vector<MaterialInfo> materials;
    std::vector<Effect2D> effects2d;
    bool hasBreakableModel = false;
    Bounds bounds;
    std::size_t positionOffset = 0;
    std::size_t normalOffset = 0;
    std::size_t skinStart = 0;
    std::size_t skinEnd = 0;
    std::size_t colStart = 0;
    std::vector<std::size_t> colGroups;
};

struct Frame
{
    Mat4 localTransform{};
    Mat4 worldTransform{};
    std::int32_t parentIndex = -1;
    std::string name;
    int boneId = -1;
    std::vector<int> boneIds;
};

struct Atomic
{
    std::int32_t frameIndex = -1;
    std::int32_t geometryIndex = -1;
    std::uint32_t flags = 0;
};

struct ModelData
{
    std::vector<Frame> frames;
    std::vector<Geometry> geometries;
    std::vector<Atomic> atomics;
    Bounds bounds;
    std::uint32_t renderWareVersion = 0;
    bool hasNormalCollision = false;
    bool normalCollisionValid = false;
    bool hasSampCollision = false;
    bool sampCollisionValid = false;
    std::string collisionFormat;
    bool standaloneCol3 = false;
    std::size_t effect2dCount = 0;
    std::size_t omniLightCount = 0;
    std::size_t declaredRenderWareLightCount = 0;
    std::size_t renderWareLightCount = 0;
    bool trafficLightSignature = false;
};
