#include "OpenGLRenderer.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <GL/gl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace Scene;

namespace
{
    constexpr GLint CoronaClampToEdge = 0x812F;
    GLint TextureWrapMode(std::uint32_t addressing)
    {
        constexpr GLint GlClampToEdge = 0x812F;
        constexpr GLint GlMirroredRepeat = 0x8370;

        switch (addressing)
        {
        case 2:
            return GlMirroredRepeat;

        case 3:
        case 4:
            return GlClampToEdge;

        default:
            return GL_REPEAT;
        }
    }

    void Perspective(float fovY, float aspect, float nearPlane, float farPlane)
    {
        const float radians = fovY * 3.1415926535f / 180.0f;

        const float top = nearPlane * std::tan(radians * 0.5f);

        const float right = top * aspect;

        glFrustum(-right, right, -top, top, nearPlane, farPlane);
    }
}

void OpenGLRenderer::Render(const ModelDocument* document, const Camera& camera, int viewportX, int viewportY,
                            int viewportWidth, int viewportHeight, ViewMode viewMode, bool showCollision,
                            bool showEffects2D, bool showGrid, const TxdData* textureDictionary,
                            const EffectPreviewSettings& effectPreview, bool backfaceCulling) const
{
    (void)showCollision;

    if (viewportWidth <= 0 || viewportHeight <= 0)
    {
        return;
    }

    glViewport(viewportX, viewportY, viewportWidth, viewportHeight);

    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_LINE_SMOOTH);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glDepthRange(0.0, 1.0);
    glShadeModel(GL_SMOOTH);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();

    float sceneRadius = 10.0f;

    if (document != nullptr && document->model.bounds.valid)
    {
        sceneRadius = std::max(document->model.bounds.Radius(), 0.01f);
    }

    const float nearPlane = std::max({0.001f, camera.distance * 0.001f, sceneRadius * 0.0005f});

    const float farPlane =
        std::max({nearPlane + 1.0f, camera.distance + sceneRadius * 8.0f, nearPlane * 1000.0f});

    Perspective(55.0f, static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight), nearPlane,
                farPlane);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    camera.ApplyView();

    if (showGrid)
    {
        const float extent = document != nullptr && document->model.bounds.valid
                                 ? std::max(document->model.bounds.Radius() * 4.0f, 20.0f)
                                 : 20.0f;

        DrawGrid(extent, std::max(extent / 20.0f, 1.0f));
    }

    if (document != nullptr)
    {
        if (backfaceCulling)
        {
            glPushAttrib(GL_POLYGON_BIT);
            glFrontFace(GL_CCW);
            glCullFace(GL_BACK);
            glEnable(GL_CULL_FACE);
        }

        DrawModel(document->model, viewMode, textureDictionary, NightWeight(*document, effectPreview));

        if (effectPreview.placedRange > 0)
        {
            glPushAttrib(GL_ALL_ATTRIB_BITS);
            DrawPointLightPass(document->model, {Scene::PlacedLight(effectPreview)});
            glPopAttrib();
        }
        if (showEffects2D || document->dynamicLighting)
        {
            DrawEffects2D(document->model, document->dynamicLighting, showEffects2D, effectPreview,
                          camera.Position());
        }

        if (backfaceCulling)
        {
            glPopAttrib();
        }
    }

    glDepthRange(0.0, 1.0);
    glDepthMask(GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glLineWidth(1.0f);
    glDisable(GL_DEPTH_TEST);
}

void OpenGLRenderer::DrawEffects2D(const ModelData& model, bool dynamicLighting, bool showCoronas,
                                   const EffectPreviewSettings& effectPreview,
                                   const Vec3& cameraPosition) const
{
    const auto lights = CollectLights(model, effectPreview);
    if (lights.empty())
    {
        return;
    }

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);

    if (dynamicLighting)
    {
        DrawPointLightPass(model, lights);
    }

    if (showCoronas)
    {
        DrawLightGlows(lights, cameraPosition);
    }
    glPopClientAttrib();
    glPopAttrib();
}

void OpenGLRenderer::DrawPointLightPass(const ModelData& model, const std::vector<WorldLight>& lights) const
{
    ForEachGeometry(model, [&](const Geometry& geometry, const Mat4& transform, bool) {
        DrawGeometryPointLightPass(geometry, transform, lights);
    });
}

void OpenGLRenderer::DrawGeometryPointLightPass(const Geometry& geometry, const Mat4& transform,
                                                const std::vector<WorldLight>& lights) const
{
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_EQUAL);

    glPushMatrix();
    glMultMatrixf(transform.m);
    glBegin(GL_TRIANGLES);

    for (const Triangle& triangle : geometry.triangles)
    {
        const std::uint32_t indices[3] = {triangle.a, triangle.b, triangle.c};
        if (indices[0] >= geometry.vertices.size() || indices[1] >= geometry.vertices.size() ||
            indices[2] >= geometry.vertices.size())
        {
            continue;
        }

        const Vec3 faceNormal =
            Normalize(Cross(TransformPoint(transform, geometry.vertices[indices[1]]) -
                                TransformPoint(transform, geometry.vertices[indices[0]]),
                            TransformPoint(transform, geometry.vertices[indices[2]]) -
                                TransformPoint(transform, geometry.vertices[indices[0]])));
        for (const std::uint32_t index : indices)
        {
            const Vec3 worldPosition = TransformPoint(transform, geometry.vertices[index]);
            const Vec3 normal = index < geometry.normals.size()
                                    ? TransformSurfaceNormal(transform, geometry.normals[index])
                                    : faceNormal;
            float red = 0.0f;
            float green = 0.0f;
            float blue = 0.0f;

            for (const WorldLight& light : lights)
            {
                if (light.intensity <= 0.0f)
                {
                    continue;
                }

                const Vec3 toLight = light.position - worldPosition;
                const float distance = Length(toLight);
                const float attenuation = EffectPreview::PointLightAttenuation(light.effect, distance);
                if (attenuation <= 0.0f)
                {
                    continue;
                }

                const float facing =
                    distance > 0.000001f ? std::max(0.0f, Dot(normal, toLight * (1.0f / distance))) : 1.0f;
                const float falloff = attenuation * facing * light.intensity;
                red += falloff * static_cast<float>(light.effect.color.r) / 255.0f;
                green += falloff * static_cast<float>(light.effect.color.g) / 255.0f;
                blue += falloff * static_cast<float>(light.effect.color.b) / 255.0f;
            }

            glColor3f(std::min(red, 1.0f), std::min(green, 1.0f), std::min(blue, 1.0f));
            const Vec3& vertex = geometry.vertices[index];
            glVertex3f(vertex.x, vertex.y, vertex.z);
        }
    }

    glEnd();
    glPopMatrix();
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void OpenGLRenderer::DrawLightGlows(const std::vector<WorldLight>& lights, const Vec3& cameraPosition) const
{
    float modelView[16]{};
    float projection[16]{};
    GLint viewport[4]{};
    glGetFloatv(GL_MODELVIEW_MATRIX, modelView);
    glGetFloatv(GL_PROJECTION_MATRIX, projection);
    glGetIntegerv(GL_VIEWPORT, viewport);
    const Vec3 right{modelView[0], modelView[4], modelView[8]};
    const Vec3 up{modelView[1], modelView[5], modelView[9]};

    const bool checkObstacles = std::any_of(lights.begin(), lights.end(), [](const WorldLight& light) {
        return light.intensity > 0.0f && (light.effect.flags1 & 1u) != 0;
    });
    std::vector<float> sceneDepth;
    if (checkObstacles && viewport[2] > 0 && viewport[3] > 0)
    {
        sceneDepth.resize(static_cast<std::size_t>(viewport[2]) * viewport[3]);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(viewport[0], viewport[1], viewport[2], viewport[3], GL_DEPTH_COMPONENT, GL_FLOAT,
                     sceneDepth.data());
        glPopClientAttrib();
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    for (const WorldLight& light : lights)
    {
        const float alpha =
            light.intensity *
            EffectPreview::CoronaVisibility(light.effect, light.position, light.direction, cameraPosition);
        if (alpha <= 0.0f)
        {
            continue;
        }
        const float viewX = modelView[0] * light.position.x + modelView[4] * light.position.y +
                            modelView[8] * light.position.z + modelView[12];
        const float viewY = modelView[1] * light.position.x + modelView[5] * light.position.y +
                            modelView[9] * light.position.z + modelView[13];
        const float viewZ = modelView[2] * light.position.x + modelView[6] * light.position.y +
                            modelView[10] * light.position.z + modelView[14];
        const float clipW =
            projection[3] * viewX + projection[7] * viewY + projection[11] * viewZ + projection[15];
        if (clipW <= 0.0f || !std::isfinite(clipW))
        {
            continue;
        }
        const float clipZ =
            projection[2] * viewX + projection[6] * viewY + projection[10] * viewZ + projection[14];
        if (clipZ < -clipW || clipZ > clipW)
        {
            continue;
        }
        if (!sceneDepth.empty() && (light.effect.flags1 & 1u) != 0)
        {
            const float normalizedX =
                (projection[0] * viewX + projection[4] * viewY + projection[8] * viewZ + projection[12]) /
                clipW;
            const float normalizedY =
                (projection[1] * viewX + projection[5] * viewY + projection[9] * viewZ + projection[13]) /
                clipW;
            if (normalizedX >= -1.0f && normalizedX < 1.0f && normalizedY >= -1.0f && normalizedY < 1.0f)
            {
                const int x = static_cast<int>((normalizedX * 0.5f + 0.5f) * viewport[2]);
                const int y = static_cast<int>((normalizedY * 0.5f + 0.5f) * viewport[3]);
                const float depth = clipZ / clipW * 0.5f + 0.5f;
                const float obstacle = sceneDepth[static_cast<std::size_t>(y) * viewport[2] + x];
                if (depth > obstacle + 0.000001f)
                {
                    continue;
                }
            }
        }

        const TxdTextureInfo* source = sprites.Find(light.effect.coronaTextureName);
        const UploadedTexture* texture = source != nullptr ? UploadTexture(*source, true) : nullptr;
        if (texture == nullptr)
        {
            texture = CoronaFallbackTexture();
        }
        if (texture == nullptr || texture->id == 0)
        {
            continue;
        }
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texture->id);
        glColor4f(light.effect.color.r / 255.0f, light.effect.color.g / 255.0f, light.effect.color.b / 255.0f,
                  alpha);

        const Vec3 horizontal = right * light.effect.coronaSize;
        const Vec3 vertical = up * light.effect.coronaSize;
        const Vec3 bottomLeft = light.position - horizontal - vertical;
        const Vec3 bottomRight = light.position + horizontal - vertical;
        const Vec3 topRight = light.position + horizontal + vertical;
        const Vec3 topLeft = light.position - horizontal + vertical;
        glBegin(GL_QUADS);
        glTexCoord2f(0.0f, 1.0f);
        glVertex3f(bottomLeft.x, bottomLeft.y, bottomLeft.z);
        glTexCoord2f(1.0f, 1.0f);
        glVertex3f(bottomRight.x, bottomRight.y, bottomRight.z);
        glTexCoord2f(1.0f, 0.0f);
        glVertex3f(topRight.x, topRight.y, topRight.z);
        glTexCoord2f(0.0f, 0.0f);
        glVertex3f(topLeft.x, topLeft.y, topLeft.z);
        glEnd();
    }
}

const OpenGLRenderer::UploadedTexture* OpenGLRenderer::CoronaFallbackTexture() const
{
    if (coronaFallbackTexture.id != 0)
    {
        return &coronaFallbackTexture;
    }
    constexpr int size = 64;
    std::vector<std::uint8_t> pixels(size * size * 4);
    const float edge = std::exp(-5.0f);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) / size * 2.0f - 1.0f;
            const float dy = (static_cast<float>(y) + 0.5f) / size * 2.0f - 1.0f;
            const float radiusSquared = dx * dx + dy * dy;
            const float alpha =
                radiusSquared >= 1.0f ? 0.0f : (std::exp(-5.0f * radiusSquared) - edge) / (1.0f - edge);
            const std::size_t offset = static_cast<std::size_t>(y * size + x) * 4;
            pixels[offset] = 255;
            pixels[offset + 1] = 255;
            pixels[offset + 2] = 255;
            pixels[offset + 3] = static_cast<std::uint8_t>(std::clamp(std::lround(alpha * 255.0f), 0l, 255l));
        }
    }
    glGenTextures(1, &coronaFallbackTexture.id);
    if (coronaFallbackTexture.id == 0)
    {
        return nullptr;
    }
    coronaFallbackTexture.hasAlpha = true;
    glBindTexture(GL_TEXTURE_2D, coronaFallbackTexture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, CoronaClampToEdge);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, CoronaClampToEdge);
    return &coronaFallbackTexture;
}

void OpenGLRenderer::DrawModel(const ModelData& model, ViewMode viewMode, const TxdData* textureDictionary,
                               float nightWeight) const
{
    glPolygonMode(GL_FRONT_AND_BACK, viewMode == ViewMode::Wireframe ? GL_LINE : GL_FILL);

    ForEachGeometry(model, [&](const Geometry& geometry, const Mat4& transform, bool flash) {
        if (ShowGeometry(geometry, flash, viewMode, textureDictionary))
        {
            DrawGeometry(geometry, transform, textureDictionary, nightWeight, viewMode);
        }
    });
}

void OpenGLRenderer::DrawGeometry(const Geometry& geometry, const Mat4& transform,
                                  const TxdData* textureDictionary, float nightWeight,
                                  ViewMode viewMode) const
{
    glPushMatrix();
    glMultMatrixf(transform.m);

    if (geometry.materials.empty())
    {
        DrawMaterialTriangles(geometry, transform, nullptr, std::numeric_limits<std::uint16_t>::max(), nullptr,
                              nightWeight, viewMode);
    }
    else
    {
        for (std::size_t materialIndex = 0; materialIndex < geometry.materials.size(); ++materialIndex)
        {
            const MaterialInfo& material = geometry.materials[materialIndex];
            const TxdTextureInfo* sourceTexture = FindTexture(textureDictionary, material.textureName);

            const UploadedTexture* uploadedTexture =
                sourceTexture != nullptr ? UploadTexture(*sourceTexture) : nullptr;

            DrawMaterialTriangles(geometry, transform, &material, static_cast<std::uint16_t>(materialIndex),
                                  uploadedTexture, nightWeight, viewMode);
        }

        DrawMaterialTriangles(geometry, transform, nullptr, std::numeric_limits<std::uint16_t>::max(), nullptr,
                              nightWeight, viewMode);
    }

    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glPopMatrix();
}

const OpenGLRenderer::UploadedTexture* OpenGLRenderer::UploadTexture(const TxdTextureInfo& texture,
                                                                     bool preserveAlpha) const
{
    if (texture.mipLevels.empty() || !texture.decodeError.empty())
    {
        return nullptr;
    }

    const std::string key = (preserveAlpha ? "corona:" : "material:") + NormalizeTextureName(texture.name);
    const auto existing = uploadedTextures.find(key);
    if (existing != uploadedTextures.end())
    {
        return &existing->second;
    }

    UploadedTexture uploaded{};
    uploaded.hasAlpha = preserveAlpha ? texture.hasAlpha : texture.sampPreviewUsesAlpha;
    glGenTextures(1, &uploaded.id);
    if (uploaded.id == 0)
    {
        return nullptr;
    }

    glBindTexture(GL_TEXTURE_2D, uploaded.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    for (std::size_t levelIndex = 0; levelIndex < texture.mipLevels.size(); ++levelIndex)
    {
        const TxdMipLevel& mip = texture.mipLevels[levelIndex];
        const std::uint8_t* pixelData = mip.rgbaPixels.data();
        std::vector<std::uint8_t> forcedOpaquePixels;

        if (!preserveAlpha && texture.hasAlpha && !texture.sampPreviewUsesAlpha)
        {
            forcedOpaquePixels = mip.rgbaPixels;
            for (std::size_t alphaOffset = 3; alphaOffset < forcedOpaquePixels.size(); alphaOffset += 4)
            {
                forcedOpaquePixels[alphaOffset] = 255;
            }
            pixelData = forcedOpaquePixels.data();
        }

        glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(levelIndex), GL_RGBA, mip.width, mip.height, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, pixelData);
    }

    const std::uint32_t filterMode = texture.filterAddressing & 0xFF;
    const bool hasMipmaps = texture.mipLevels.size() > 1;
    GLint minimumFilter = GL_LINEAR;
    GLint magnificationFilter = GL_LINEAR;

    if (filterMode == 1)
    {
        minimumFilter = hasMipmaps ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
        magnificationFilter = GL_NEAREST;
    }
    else if (hasMipmaps)
    {
        minimumFilter =
            filterMode == 3 || filterMode == 5 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minimumFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magnificationFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                    preserveAlpha ? CoronaClampToEdge
                                  : TextureWrapMode((texture.filterAddressing >> 8) & 0x0F));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                    preserveAlpha ? CoronaClampToEdge
                                  : TextureWrapMode((texture.filterAddressing >> 12) & 0x0F));

    const auto inserted = uploadedTextures.emplace(key, uploaded);
    return &inserted.first->second;
}

const OpenGLRenderer::UploadedTexture* OpenGLRenderer::MissingMaterialTexture() const
{
    if (missingMaterialTexture.id != 0)
    {
        return &missingMaterialTexture;
    }

    static constexpr std::uint8_t pixels[] = {160, 64, 255, 255, 0,   0,  0,   255,
                                              0,   0,  0,   255, 160, 64, 255, 255};

    glGenTextures(1, &missingMaterialTexture.id);
    if (missingMaterialTexture.id == 0)
    {
        return nullptr;
    }

    missingMaterialTexture.hasAlpha = false;
    glBindTexture(GL_TEXTURE_2D, missingMaterialTexture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    return &missingMaterialTexture;
}

void OpenGLRenderer::DrawMaterialTriangles(const Geometry& geometry, const Mat4& transform, const MaterialInfo* material,
                                           std::uint16_t materialIndex, const UploadedTexture* texture,
                                           float nightWeight, ViewMode viewMode) const
{
    const bool useTexture = viewMode == ViewMode::Material || viewMode == ViewMode::Render;
    const bool useMaterialColor = viewMode == ViewMode::Material || viewMode == ViewMode::Render;
    const bool useVertexColor =
        viewMode == ViewMode::Solid || viewMode == ViewMode::Material || viewMode == ViewMode::Render;
    const bool hasTexture = useTexture && texture != nullptr && texture->id != 0;
    const bool useMissingTextureFallback = (viewMode == ViewMode::Material || viewMode == ViewMode::Render) &&
                                           material != nullptr && !material->textureName.empty() &&
                                           !hasTexture;
    const UploadedTexture* missingTexture = useMissingTextureFallback ? MissingMaterialTexture() : nullptr;
    const bool hasMissingTexture = missingTexture != nullptr && missingTexture->id != 0;

    auto triangleUsesRequestedMaterial = [&](const Triangle& triangle) {
        const bool unassignedMaterial = triangle.materialIndex >= geometry.materials.size();

        if (materialIndex == std::numeric_limits<std::uint16_t>::max())
        {
            return unassignedMaterial;
        }

        return triangle.materialIndex == materialIndex;
    };

    std::vector<Color4> mixed;
    const auto& vertexColors = Prelight(geometry, nightWeight, mixed);

    bool hasVertexAlpha = false;
    for (const Triangle& triangle : geometry.triangles)
    {
        if (!triangleUsesRequestedMaterial(triangle))
        {
            continue;
        }

        const std::uint32_t indices[3] = {triangle.a, triangle.b, triangle.c};

        for (const std::uint32_t index : indices)
        {
            if (index < vertexColors.size() && vertexColors[index].a < 255)
            {
                hasVertexAlpha = true;
                break;
            }
        }

        if (hasVertexAlpha)
        {
            break;
        }
    }

    const bool transparent = (hasTexture && texture->hasAlpha) ||
                             (useMaterialColor && material != nullptr && material->color.a < 255) ||
                             (useVertexColor && hasVertexAlpha);

    if (hasTexture)
    {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texture->id);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }
    else if (hasMissingTexture)
    {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, missingTexture->id);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    }
    else
    {
        glDisable(GL_TEXTURE_2D);
    }

    if (hasTexture && texture->hasAlpha)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 1.0f / 255.0f);
    }
    else
    {
        glDisable(GL_ALPHA_TEST);
    }

    if (transparent)
    {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }
    else
    {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }

    glBegin(GL_TRIANGLES);

    for (const Triangle& triangle : geometry.triangles)
    {
        if (!triangleUsesRequestedMaterial(triangle))
        {
            continue;
        }

        if (triangle.a >= geometry.vertices.size() || triangle.b >= geometry.vertices.size() ||
            triangle.c >= geometry.vertices.size())
        {
            continue;
        }

        const std::uint32_t indices[3] = {triangle.a, triangle.b, triangle.c};

        for (std::uint32_t index : indices)
        {
            Color4 color =
                VertexColor(vertexColors, index, material, viewMode, nightWeight, useMissingTextureFallback);
            if (viewMode == ViewMode::Solid && vertexColors.empty() && index < geometry.normals.size())
            {
                color = Scene::SolidShade(transform, geometry.normals[index]);
            }
            glColor4ub(color.r, color.g, color.b, color.a);

            if (index < geometry.normals.size())
            {
                const Vec3& normal = geometry.normals[index];
                glNormal3f(normal.x, normal.y, normal.z);
            }

            if ((hasTexture || hasMissingTexture) && index < geometry.texCoords.size())
            {
                const Vec2& texCoord = geometry.texCoords[index];
                const float scale = hasMissingTexture ? 4.0f : 1.0f;
                glTexCoord2f(texCoord.x * scale, texCoord.y * scale);
            }

            const Vec3& vertex = geometry.vertices[index];
            glVertex3f(vertex.x, vertex.y, vertex.z);
        }
    }

    glEnd();
    glDisable(GL_ALPHA_TEST);
}

void OpenGLRenderer::InvalidateTextures()
{
    ReleaseTextures();
}

void OpenGLRenderer::ReleaseTextures()
{
    if (coronaFallbackTexture.id != 0)
    {
        glDeleteTextures(1, &coronaFallbackTexture.id);
        coronaFallbackTexture = {};
    }

    for (const auto& entry : uploadedTextures)
    {
        if (entry.second.id != 0)
        {
            glDeleteTextures(1, &entry.second.id);
        }
    }

    uploadedTextures.clear();

    if (missingMaterialTexture.id != 0)
    {
        glDeleteTextures(1, &missingMaterialTexture.id);
        missingMaterialTexture = {};
    }
}

void OpenGLRenderer::DrawGrid(float extent, float step) const
{
    const int lineCount = static_cast<int>(extent / step);

    glLineWidth(1.0f);
    glColor4ub(120, 116, 145, 255);

    glBegin(GL_LINES);

    for (int index = -lineCount; index <= lineCount; ++index)
    {
        const float coordinate = static_cast<float>(index) * step;

        glVertex3f(-extent, coordinate, 0.0f);
        glVertex3f(extent, coordinate, 0.0f);

        glVertex3f(coordinate, -extent, 0.0f);
        glVertex3f(coordinate, extent, 0.0f);
    }

    glEnd();

    glLineWidth(2.0f);
    glBegin(GL_LINES);

    glColor4ub(190, 125, 45, 255);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glVertex3f(extent, 0.0f, 0.0f);

    glColor4ub(65, 170, 75, 255);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glVertex3f(0.0f, extent, 0.0f);

    glColor4ub(65, 90, 205, 255);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glVertex3f(0.0f, 0.0f, extent);

    glEnd();
}

void Camera::ApplyView() const
{
    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};

    CalculateBasis(forward, right, up);

    const Vec3 eye = target - forward * distance;

    const float viewMatrix[16] = {right.x, up.x, -forward.x, 0.0f, right.y, up.y, -forward.y, 0.0f,
                                  right.z, up.z, -forward.z, 0.0f, 0.0f,    0.0f, 0.0f,       1.0f};

    glMultMatrixf(viewMatrix);
    glTranslatef(-eye.x, -eye.y, -eye.z);
}
