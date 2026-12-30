#pragma once

#include "Sprites.h"

class OpenGLRenderer
{
  public:
    Sprites sprites;
    void Render(const ModelDocument* document, const Camera& camera, int viewportX, int viewportY,
                int viewportWidth, int viewportHeight, ViewMode viewMode, bool showCollision,
                bool showEffects2D, bool showGrid, const TxdData* textureDictionary,
                const EffectPreviewSettings& effectPreview = {}, bool backfaceCulling = false) const;

    void InvalidateTextures();
    void ReleaseTextures();

  private:
    struct UploadedTexture
    {
        unsigned int id = 0;
        bool hasAlpha = false;
    };

    using WorldLight = Scene::WorldLight;

    void DrawModel(const ModelData& model, ViewMode viewMode, const TxdData* textureDictionary,
                   float nightWeight) const;

    void DrawGeometry(const Geometry& geometry, const Mat4& transform, const TxdData* textureDictionary,
                      float nightWeight, ViewMode viewMode) const;

    const UploadedTexture* UploadTexture(const TxdTextureInfo& texture, bool preserveAlpha = false) const;

    const UploadedTexture* MissingMaterialTexture() const;
    const UploadedTexture* CoronaFallbackTexture() const;

    void DrawMaterialTriangles(const Geometry& geometry, const Mat4& transform, const MaterialInfo* material,
                               std::uint16_t materialIndex, const UploadedTexture* texture, float nightWeight,
                               ViewMode viewMode) const;

    void DrawEffects2D(const ModelData& model, bool dynamicLighting, bool showCoronas,
                       const EffectPreviewSettings& effectPreview, const Vec3& cameraPosition) const;
    void DrawPointLightPass(const ModelData& model, const std::vector<WorldLight>& lights) const;
    void DrawGeometryPointLightPass(const Geometry& geometry, const Mat4& transform,
                                    const std::vector<WorldLight>& lights) const;
    void DrawLightGlows(const std::vector<WorldLight>& lights, const Vec3& cameraPosition) const;

    void DrawGrid(float extent, float step) const;

    mutable std::unordered_map<std::string, UploadedTexture> uploadedTextures;
    mutable UploadedTexture missingMaterialTexture{};
    mutable UploadedTexture coronaFallbackTexture{};
};
