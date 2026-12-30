#include "DX9Renderer.h"
#include <imgui.h>
#include <backends/imgui_impl_dx9.h>

namespace
{
    struct Vertex
    {
        Vec3 position;
        DWORD color;
        Vec2 uv;
    };

    struct Batch
    {
        const TxdTextureInfo* texture = nullptr;
        std::vector<Vertex> vertices;
        bool blend = false;
        bool missing = false;
    };

    DWORD Pack(Color4 c)
    {
        return D3DCOLOR_ARGB(c.a, c.r, c.g, c.b);
    }

    bool Upload(IDirect3DTexture9* texture, UINT level, UINT width, UINT height,
                const std::vector<std::uint8_t>& pixels, bool alpha)
    {
        D3DSURFACE_DESC desc{};
        if (FAILED(texture->GetLevelDesc(level, &desc)) || desc.Width != width || desc.Height != height ||
            pixels.size() != size_t(width) * height * 4)
        {
            return false;
        }
        D3DLOCKED_RECT lock{};
        if (FAILED(texture->LockRect(level, &lock, nullptr, 0)))
        {
            return false;
        }
        for (UINT y = 0; y < height; ++y)
        {
            auto* row = reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits) + y * lock.Pitch);
            for (UINT x = 0; x < width; ++x)
            {
                const auto* pixel = pixels.data() + 4 * (size_t(y) * width + x);
                row[x] = D3DCOLOR_ARGB(alpha ? pixel[3] : 255, pixel[0], pixel[1], pixel[2]);
            }
        }
        return SUCCEEDED(texture->UnlockRect(level));
    }

    DWORD Wrap(DWORD mode)
    {
        switch (mode & 15)
        {
        case 2:
            return D3DTADDRESS_MIRROR;
        case 3:
        case 4:
            return D3DTADDRESS_CLAMP;
        default:
            return D3DTADDRESS_WRAP;
        }
    }

    void Draw(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, const std::vector<Vertex>& vertices)
    {
        const size_t stride = type == D3DPT_LINELIST ? 2 : 3;
        for (size_t i = 0; i < vertices.size();)
        {
            const UINT count = static_cast<UINT>(std::min<size_t>(16384, (vertices.size() - i) / stride));
            if (!count)
            {
                break;
            }
            device->DrawPrimitiveUP(type, count, vertices.data() + i, sizeof(Vertex));
            i += count * stride;
        }
    }

    bool Blocked(const std::vector<Batch>& batches, Vec3 eye, Vec3 target, bool culling)
    {
        const Vec3 ray = target - eye;
        for (const Batch& batch : batches)
        {
            if (batch.blend)
            {
                continue;
            }
            const auto& v = batch.vertices;
            for (size_t i = 0; i + 2 < v.size(); i += 3)
            {
                const Vec3 a = v[i].position;
                const Vec3 ab = v[i + 1].position - a, ac = v[i + 2].position - a;
                const Vec3 p = Cross(ray, ac);
                const float det = Dot(ab, p);
                if (std::abs(det) < 1e-8f || (culling && det < 0))
                {
                    continue;
                }
                const Vec3 offset = eye - a;
                const float u = Dot(offset, p) / det;
                if (u < 0 || u > 1)
                {
                    continue;
                }
                const Vec3 q = Cross(offset, ab);
                const float w = Dot(ray, q) / det;
                if (w < 0 || w + u > 1)
                {
                    continue;
                }
                const float t = Dot(ac, q) / det;
                if (t > 0.00001f && t < 0.99999f)
                {
                    return true;
                }
            }
        }
        return false;
    }
}

bool DX9Renderer::Initialize(HWND window)
{
    api = Direct3DCreate9(D3D_SDK_VERSION);
    if (!api)
    {
        return false;
    }
    parameters.Windowed = TRUE;
    parameters.hDeviceWindow = window;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.EnableAutoDepthStencil = TRUE;
    parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    RECT rect{};
    GetClientRect(window, &rect);
    parameters.BackBufferWidth = rect.right;
    parameters.BackBufferHeight = rect.bottom;
    for (auto format : {D3DFMT_D24S8, D3DFMT_D16})
    {
        parameters.AutoDepthStencilFormat = format;
        for (DWORD flags : {D3DCREATE_HARDWARE_VERTEXPROCESSING, D3DCREATE_SOFTWARE_VERTEXPROCESSING})
        {
            auto options = parameters;
            if (SUCCEEDED(api->CreateDevice(0, D3DDEVTYPE_HAL, window, flags, &options, &device)))
            {
                return ImGui_ImplDX9_Init(device);
            }
        }
    }
    return false;
}

bool DX9Renderer::Ready(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    const HRESULT status = device->TestCooperativeLevel();
    if (status == D3DERR_DEVICELOST)
    {
        return false;
    }
    if (status == D3DERR_DEVICENOTRESET || UINT(width) != parameters.BackBufferWidth ||
        UINT(height) != parameters.BackBufferHeight)
    {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        auto options = parameters;
        options.BackBufferWidth = width;
        options.BackBufferHeight = height;
        if (FAILED(device->Reset(&options)))
        {
            return false;
        }
        parameters.BackBufferWidth = width;
        parameters.BackBufferHeight = height;
    }
    return SUCCEEDED(device->TestCooperativeLevel());
}

void DX9Renderer::Present()
{
    device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff85878f, 1, 0);
    if (SUCCEEDED(device->BeginScene()))
    {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        device->EndScene();
        device->Present(nullptr, nullptr, nullptr, nullptr);
    }
}

void DX9Renderer::InvalidateTextures()
{
    for (auto& pair : textures)
    {
        pair.second->Release();
    }
    textures.clear();
}

void DX9Renderer::Shutdown()
{
    InvalidateTextures();
    if (checker)
    {
        checker->Release();
    }
    checker = nullptr;
    if (ImGui::GetIO().BackendRendererUserData)
    {
        ImGui_ImplDX9_Shutdown();
    }
    if (device)
    {
        device->Release();
    }
    if (api)
    {
        api->Release();
    }
    device = nullptr;
    api = nullptr;
}

IDirect3DTexture9* DX9Renderer::CreatePreview(unsigned width, unsigned height,
                                              const std::vector<std::uint8_t>& pixels)
{
    IDirect3DTexture9* texture = nullptr;
    if (FAILED(
            device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)))
    {
        return nullptr;
    }
    if (Upload(texture, 0, width, height, pixels, true))
    {
        return texture;
    }
    texture->Release();
    return nullptr;
}

IDirect3DTexture9* DX9Renderer::Texture(const TxdTextureInfo* source, bool sprite)
{
    if (!source || source->mipLevels.empty())
    {
        return nullptr;
    }
    auto found = textures.find(source);
    if (found != textures.end())
    {
        return found->second;
    }
    const auto& base = source->mipLevels.front();
    UINT levels = 1;
    while (levels < source->mipLevels.size() && levels < 16 &&
           (std::max(base.width, base.height) >> levels) > 0)
    {
        const auto& mip = source->mipLevels[levels];
        if (mip.width != std::max(1, base.width >> levels) ||
            mip.height != std::max(1, base.height >> levels))
        {
            break;
        }
        ++levels;
    }
    IDirect3DTexture9* texture = nullptr;
    if (FAILED(device->CreateTexture(base.width, base.height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                     &texture, nullptr)))
    {
        return nullptr;
    }
    for (UINT i = 0; i < levels; ++i)
    {
        const auto& mip = source->mipLevels[i];
        if (!Upload(texture, i, mip.width, mip.height, mip.rgbaPixels,
                    sprite || source->sampPreviewUsesAlpha))
        {
            texture->Release();
            return nullptr;
        }
    }
    textures.emplace(source, texture);
    return texture;
}

void DX9Renderer::Bind(IDirect3DTexture9* texture, DWORD filter, bool sprite)
{
    device->SetTexture(0, texture);
    for (auto op : {D3DTSS_COLOROP, D3DTSS_ALPHAOP})
    {
        device->SetTextureStageState(0, op, texture ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
    }
    if (!texture)
    {
        return;
    }
    const DWORD mode = filter & 255;
    const DWORD sample = mode == 1 && !sprite ? D3DTEXF_POINT : D3DTEXF_LINEAR;
    device->SetSamplerState(0, D3DSAMP_MINFILTER, sample);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, sample);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER,
                            texture->GetLevelCount() == 1
                                ? D3DTEXF_NONE
                                : (mode == 1 || mode == 3 || mode == 5 ? D3DTEXF_POINT : D3DTEXF_LINEAR));
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, sprite ? DWORD(D3DTADDRESS_CLAMP) : Wrap(filter >> 8));
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, sprite ? DWORD(D3DTADDRESS_CLAMP) : Wrap(filter >> 12));
}

namespace
{
    void SetupCamera(IDirect3DDevice9* device, const Camera& camera, float radius, int width, int height)
    {
        const Vec3 right = camera.Right(), up = camera.Up(), forward = camera.Forward(),
                   eye = camera.Position();
        D3DMATRIX world{};
        world._11 = world._22 = world._33 = world._44 = 1;
        D3DMATRIX view{};
        view._11 = right.x;
        view._21 = right.y;
        view._31 = right.z;
        view._41 = -Dot(eye, right);
        view._12 = up.x;
        view._22 = up.y;
        view._32 = up.z;
        view._42 = -Dot(eye, up);
        view._13 = forward.x;
        view._23 = forward.y;
        view._33 = forward.z;
        view._43 = -Dot(eye, forward);
        view._44 = 1;
        const float nearClip = std::max({0.001f, camera.distance * 0.001f, radius * 0.0005f});
        const float farClip = std::max({nearClip + 1, camera.distance + radius * 8, nearClip * 1000});
        D3DMATRIX projection{};
        projection._22 = 1 / std::tan(55.0f * 3.14159265f / 360.0f);
        projection._11 = projection._22 * height / width;
        projection._33 = farClip / (farClip - nearClip);
        projection._34 = 1;
        projection._43 = -nearClip * projection._33;
        device->SetTransform(D3DTS_WORLD, &world);
        device->SetTransform(D3DTS_VIEW, &view);
        device->SetTransform(D3DTS_PROJECTION, &projection);
    }

    void DrawGrid(IDirect3DDevice9* device, float radius)
    {
        const float step = std::max(radius * 0.2f, 1.0f);
        const float extent = 20 * step;
        std::vector<Vertex> lines;
        for (int i = -20; i <= 20; ++i)
        {
            const float t = i * step;
            const DWORD x = i ? 0xff383838 : 0xffbd4949;
            const DWORD y = i ? 0xff383838 : 0xff49bd49;
            lines.push_back({{-extent, t, 0}, x, {}});
            lines.push_back({{extent, t, 0}, x, {}});
            lines.push_back({{t, -extent, 0}, y, {}});
            lines.push_back({{t, extent, 0}, y, {}});
        }
        Draw(device, D3DPT_LINELIST, lines);
    }

    Color4 Illuminate(Color4 color, Vec3 position, Vec3 normal, const std::vector<Scene::WorldLight>& lights)
    {
        Vec3 sum{};
        for (const auto& light : lights)
        {
            const Vec3 delta = light.position - position;
            const float distance = Length(delta);
            const float facing =
                distance > 0.000001f ? std::max(0.0f, Dot(normal, delta) * (1 / distance)) : 1;
            const float strength =
                EffectPreview::PointLightAttenuation(light.effect, distance) * light.intensity * facing;
            const auto& c = light.effect.color;
            sum += Vec3{float(c.r), float(c.g), float(c.b)} * strength;
        }
        color.r = BYTE(std::min(255.0f, color.r + sum.x));
        color.g = BYTE(std::min(255.0f, color.g + sum.y));
        color.b = BYTE(std::min(255.0f, color.b + sum.z));
        return color;
    }

    std::vector<Batch> BuildBatches(const ModelDocument& document, ViewMode mode, const TxdData* dictionary,
                                    const std::vector<Scene::WorldLight>& lights, float night)
    {
        std::vector<Batch> batches;
        const bool textured = mode == ViewMode::Material || mode == ViewMode::Render;

        Scene::ForEachGeometry(document.model, [&](const Geometry& geometry, const Mat4& transform,
                                                   bool flash) {
            if (!Scene::ShowGeometry(geometry, flash, mode, dictionary))
            {
                return;
            }
            const size_t start = batches.size();
            const size_t count = geometry.materials.size();
            batches.resize(start + count + 1);
            for (size_t i = 0; i < count && textured; ++i)
            {
                auto& batch = batches[start + i];
                const auto& name = geometry.materials[i].textureName;
                if (name.empty())
                {
                    continue;
                }
                batch.texture = Scene::FindTexture(dictionary, name);
                batch.missing = !batch.texture || batch.texture->mipLevels.empty();
                batch.blend = !batch.missing && batch.texture->sampPreviewUsesAlpha;
            }
            std::vector<Color4> mixed;
            const auto& colors = Scene::Prelight(geometry, night, mixed);
            const auto& vertices = geometry.vertices;
            for (const Triangle& triangle : geometry.triangles)
            {
                if (triangle.a >= vertices.size() || triangle.b >= vertices.size() ||
                    triangle.c >= vertices.size())
                {
                    continue;
                }
                const size_t slot = std::min<size_t>(triangle.materialIndex, count);
                auto& batch = batches[start + slot];
                const auto* material = slot < count ? &geometry.materials[slot] : nullptr;
                Vec3 face{};
                if (!lights.empty())
                {
                    const auto a = TransformPoint(transform, vertices[triangle.a]);
                    face = Normalize(Cross(TransformPoint(transform, vertices[triangle.b]) - a,
                                           TransformPoint(transform, vertices[triangle.c]) - a));
                }
                for (auto index : {triangle.a, triangle.b, triangle.c})
                {
                    const Vec3 position = TransformPoint(transform, vertices[index]);
                    Color4 color = Scene::VertexColor(colors, index, material, mode, night, batch.missing);
                    if (mode == ViewMode::Solid && colors.empty() && index < geometry.normals.size())
                    {
                        color = Scene::SolidShade(transform, geometry.normals[index]);
                    }
                    if (!lights.empty())
                    {
                        const auto normal =
                            index < geometry.normals.size()
                                ? Scene::TransformSurfaceNormal(transform, geometry.normals[index])
                                : face;
                        color = Illuminate(color, position, normal, lights);
                    }
                    Vec2 uv = index < geometry.texCoords.size() ? geometry.texCoords[index] : Vec2{};
                    if (batch.missing)
                    {
                        color = {};
                        uv.x *= 4;
                        uv.y *= 4;
                    }
                    batch.blend |= color.a < 255;
                    batch.vertices.push_back({position, Pack(color), uv});
                }
            }
        });
        return batches;
    }
}

void DX9Renderer::Render(const ModelDocument* document, const Camera& camera, int x, int y, int width,
                         int height, ViewMode mode, bool, bool effects, bool grid, const TxdData* dictionary,
                         const EffectPreviewSettings& settings, bool culling)
{
    // Restore the UI buffers after drawing the mesh.
    IDirect3DStateBlock9* state = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state)))
    {
        return;
    }
    D3DVIEWPORT9 viewport{DWORD(x), DWORD(y), DWORD(width), DWORD(height), 0, 1};
    device->SetViewport(&viewport);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    D3DRECT rect{x, y, x + width, y + height};
    device->Clear(1, &rect, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff0e0e0e, 1, 0);
    device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_ZENABLE, TRUE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    device->SetRenderState(D3DRS_ALPHAREF, 1);
    device->SetRenderState(D3DRS_CULLMODE, culling ? D3DCULL_CW : D3DCULL_NONE);
    const float radius =
        document && document->model.bounds.valid ? std::max(0.01f, document->model.bounds.Radius()) : 10;
    SetupCamera(device, camera, radius, width, height);
    Bind(nullptr, 0, false);
    if (grid)
    {
        DrawGrid(device, radius);
    }
    if (document)
    {
        const auto lights = effects || document->dynamicLighting
                                ? Scene::CollectLights(document->model, settings)
                                : std::vector<Scene::WorldLight>{};
        std::vector<Scene::WorldLight> preview;
        if (settings.placedRange > 0)
        {
            if (document->dynamicLighting) preview = lights;
            preview.push_back(Scene::PlacedLight(settings));
        }
        const auto& illumination = settings.placedRange > 0 || !document->dynamicLighting ? preview : lights;
        const auto batches =
            BuildBatches(*document, mode, dictionary, illumination, Scene::NightWeight(*document, settings));
        device->SetRenderState(D3DRS_FILLMODE,
                               mode == ViewMode::Wireframe ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
        for (bool alpha : {false, true})
        {
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, alpha);
            device->SetRenderState(D3DRS_ZWRITEENABLE, !alpha);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, alpha);
            for (const Batch& batch : batches)
            {
                if (batch.vertices.empty() || batch.blend != alpha)
                {
                    continue;
                }
                if (batch.missing)
                {
                    if (!checker)
                    {
                        checker = CreatePreview(
                            2, 2, {255, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255});
                    }
                    Bind(checker, 1, false);
                }
                else
                {
                    Bind(Texture(batch.texture, false), batch.texture ? batch.texture->filterAddressing : 0,
                         false);
                }
                Draw(device, D3DPT_TRIANGLELIST, batch.vertices);
            }
        }
        if (effects)
        {
            device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
            const Vec3 eye = camera.Position();
            for (const auto& light : lights)
            {
                const auto& effect = light.effect;
                const auto p = light.position;
                const float alpha =
                    light.intensity * EffectPreview::CoronaVisibility(effect, p, light.direction, eye);
                if (!(alpha > 0) || Dot(p - eye, camera.Forward()) <= 0)
                {
                    continue;
                }
                if ((effect.flags1 & 1) && Blocked(batches, eye, p, culling))
                {
                    continue;
                }
                auto* texture = Texture(sprites.Find(effect.coronaTextureName), true);
                if (!texture)
                {
                    continue;
                }
                Bind(texture, 2, true);
                const Vec3 r = camera.Right() * effect.coronaSize, u = camera.Up() * effect.coronaSize;
                auto color = effect.color;
                color.a = BYTE(std::clamp(alpha, 0.0f, 1.0f) * 255 + 0.5f);
                const DWORD c = Pack(color);
                const Vertex quad[] = {{p - r + u, c, {0, 0}},
                                       {p + r + u, c, {1, 0}},
                                       {p - r - u, c, {0, 1}},
                                       {p + r - u, c, {1, 1}}};
                device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
            }
        }
    }
    state->Apply();
    state->Release();
}
