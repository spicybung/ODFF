#pragma once
#include "Sprites.h"
#include <d3d9.h>

class DX9Renderer
{
  public:
    bool Initialize(HWND window);
    bool Ready(int width, int height);
    void Present();
    void Shutdown();
    void InvalidateTextures();
    IDirect3DTexture9* CreatePreview(unsigned width, unsigned height,
                                     const std::vector<std::uint8_t>& pixels);
    void Render(const ModelDocument* document, const Camera& camera, int x, int y, int width, int height,
                ViewMode mode, bool showCollision, bool effects, bool grid, const TxdData* dictionary,
                const EffectPreviewSettings& settings, bool culling);

    Sprites sprites;

  private:
    IDirect3DTexture9* checker = nullptr;
    IDirect3D9* api = nullptr;
    IDirect3DDevice9* device = nullptr;
    D3DPRESENT_PARAMETERS parameters{};
    std::unordered_map<const TxdTextureInfo*, IDirect3DTexture9*> textures;
    IDirect3DTexture9* Texture(const TxdTextureInfo* source, bool sprite);
    void Bind(IDirect3DTexture9* texture, DWORD filter, bool sprite);
};
