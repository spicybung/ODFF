#include "OpenGLRenderer.h"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
    constexpr int Width = 160;
    constexpr int Height = 160;
    using Pixels = std::vector<std::uint8_t>;

    void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    Pixels Draw(OpenGLRenderer& renderer, const ModelDocument& document, const Camera& camera,
        bool lights, const TxdData* txd = nullptr, const EffectPreviewSettings& settings = {},
        bool backfaceCulling = false)
    {
        glDepthMask(GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        renderer.Render(&document, camera, 0, 0, Width, Height, ViewMode::Solid,
            false, lights, false, txd, settings, backfaceCulling);
        glFinish();
        Pixels pixels(Width * Height * 4);
        glReadPixels(0, 0, Width, Height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        Require(glGetError() == GL_NO_ERROR, "OpenGL reported an error.");
        return pixels;
    }

    std::size_t ColoredPixels(const Pixels& pixels)
    {
        std::size_t count = 0;
        for (std::size_t index = 0; index < pixels.size(); index += 4)
        {
            if (pixels[index] != 0 || pixels[index + 1] != 0 || pixels[index + 2] != 0) ++count;
        }
        return count;
    }
}

int main()
{
    GLFWwindow* window = nullptr;
    try
    {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
        Require(glfwInit() != 0, "GLFW initialization failed.");
        glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_OSMESA_CONTEXT_API);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glfwWindowHint(GLFW_DEPTH_BITS, 24);
        window = glfwCreateWindow(Width, Height, "Corona regression", nullptr, nullptr);
        Require(window != nullptr, "Could not create the software OpenGL context.");
        glfwMakeContextCurrent(window);
        OpenGLRenderer renderer;
        Camera camera;
        camera.yaw = 0;
        camera.pitch = 0;
        camera.distance = 5;
        ModelDocument document;
        document.model.bounds.Expand({-2, -2, -2});
        document.model.bounds.Expand({2, 2, 2});
        document.model.omniLightCount = 1;
        document.model.geometries.resize(1);
        Effect2D effect;
        effect.color = {255, 0, 0, 255};
        effect.coronaSize = 0.7f;
        effect.coronaFarClip = 100;
        effect.pointLightRange = 10;
        effect.flags1 = 64;
        effect.rawPayload = {4, 3, 2, 1};
        document.model.geometries[0].effects2d.reserve(2);
        document.model.geometries[0].effects2d.push_back(effect);
        Effect2D& light = document.model.geometries[0].effects2d[0];
        const Pixels day = Draw(renderer, document, camera, true);
        const std::size_t center = (Height / 2 * Width + Width / 2) * 4;
        Require(day[center] > 200 && day[center + 1] == 0 && day[center + 2] == 0,
            "The authored red corona did not render with a red center.");
        float coronaDepth = 0.0f;
        glReadPixels(Width / 2, Height / 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &coronaDepth);
        Require(coronaDepth == 1.0f, "Corona wrote to the scene depth buffer.");
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDepthFunc(GL_GREATER);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
        glPushAttrib(GL_ALL_ATTRIB_BITS);
        Draw(renderer, document, camera, true);
        glPopAttrib();
        GLint blendSource = 0;
        GLint blendDestination = 0;
        GLint depthFunction = 0;
        GLint unpackAlignment = 0;
        GLboolean inheritedDepthWrite = GL_TRUE;
        glGetIntegerv(GL_BLEND_SRC, &blendSource);
        glGetIntegerv(GL_BLEND_DST, &blendDestination);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunction);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &inheritedDepthWrite);
        Require(glIsEnabled(GL_BLEND) && blendSource == GL_SRC_ALPHA &&
            blendDestination == GL_ONE_MINUS_SRC_ALPHA && depthFunction == GL_GREATER &&
            inheritedDepthWrite == GL_FALSE && unpackAlignment == 8,
            "Rendering inside the ImGui callback did not restore inherited GL state.");
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        document.showNightVertexColors = true;
        Require(Draw(renderer, document, camera, true) == day, "Vertex-color selection changed corona appearance.");
        Require(ColoredPixels(Draw(renderer, document, camera, false)) == 0, "Lights toggle did not hide the corona.");
        light.color.a = 0;
        Require(ColoredPixels(Draw(renderer, document, camera, true)) == 0, "Zero authored alpha still draws a corona.");
        light.color.a = 128;
        const Pixels halfAlpha = Draw(renderer, document, camera, true);
        Require(halfAlpha[center] >= 115 && halfAlpha[center] <= 140, "Authored alpha was not applied.");
        light.color.a = 255;
        light.coronaSize = 0.2f;
        Require(ColoredPixels(Draw(renderer, document, camera, true)) < ColoredPixels(day) / 3,
            "Corona size did not control its screen footprint.");
        light.coronaSize = 0.7f;
        std::cout << "PASS: actual GL corona rendering, authored color/alpha/size, vertex preview independence\n";

        EffectPreviewSettings settings;
        settings.useGameTime = true;
        settings.hour = 12;
        Require(ColoredPixels(Draw(renderer, document, camera, true, nullptr, settings)) == 0,
            "Clock preview did not hide the night-only light at noon.");
        settings.hour = 23;
        Require(Draw(renderer, document, camera, true, nullptr, settings) == day,
            "Night-only light did not return at night.");
        light.coronaFarClip = 4;
        Require(ColoredPixels(Draw(renderer, document, camera, true)) == 0, "Corona far clip ignored.");
        light.coronaFarClip = 100;
        light.flags2 = 8;
        light.hasLookDirection = true;
        light.lookDirection = {1, 0, 0};
        document.model.frames.resize(1);
        document.model.frames[0].worldTransform.m[0] = -1;
        document.model.frames[0].worldTransform.m[5] = -1;
        document.model.atomics.push_back({0, 0, 0});
        Require(ColoredPixels(Draw(renderer, document, camera, true)) == 0,
            "Directional corona did not follow its model frame rotation.");
        document.model.atomics.clear();
        document.model.frames.clear();
        Require(ColoredPixels(Draw(renderer, document, camera, true)) != 0,
            "Forward-facing directional corona was hidden.");
        light.flags2 = 0;
        light.flags2 = 1;
        light.position.z = -1;
        Require(ColoredPixels(Draw(renderer, document, camera, true)) == 0,
            "Below-only flag did not hide the corona from above.");
        light.position.z = 1;
        Require(ColoredPixels(Draw(renderer, document, camera, true)) != 0,
            "Below-only corona did not render from below.");
        light.position.z = 0;
        light.flags2 = 0;
        std::cout << "PASS: actual GL clock, far clip and transformed direction behavior\n";

        TxdData txd;
        txd.textures.resize(1);
        TxdTextureInfo& texture = txd.textures[0];
        texture.name = "corona";
        texture.hasAlpha = true;
        texture.sampPreviewUsesAlpha = false;
        TxdMipLevel mip;
        mip.width = 2;
        mip.height = 2;
        for (int index = 0; index < 4; ++index)
            mip.rgbaPixels.insert(mip.rgbaPixels.end(), {0, 255, 0, 128});
        texture.mipLevels.push_back(mip);
        light.coronaTextureName = "corona";
        light.color = {255, 255, 255, 255};
        Require(renderer.sprites.Load(), "Embedded sprites failed to load.");
        for (const char* name : {"coronastar", "coronaringa", "coronaringb", "pointlight", "headlight",
            "headlight1", "coronareflect", "coronamoon", "coronaheadlightline"})
        {
            const auto* sprite = renderer.sprites.Find(name);
            Require(sprite && sprite->name == name && !sprite->mipLevels.empty(), "Missing embedded sprite.");
        }
        light.coronaTextureName = texture.name = "coronastar";
        const Pixels textured = Draw(renderer, document, camera, true, &txd);
        Require(ColoredPixels(textured) > 0 && textured[center] > 0, "Missing star.");
        renderer.InvalidateTextures();
        Require(Draw(renderer, document, camera, true) == textured, "Model TXD replaced the effect sprite.");
        light.coronaTextureName = "coronaringb";
        Require(Draw(renderer, document, camera, true) != textured, "Ring and star rendered identically.");
        renderer.InvalidateTextures();
        light.coronaTextureName.clear();
        light.color = {255, 0, 0, 255};
        std::cout << "PASS: embedded sprites and model TXD isolation\n";

        light.position.y = -0.9f;
        light.coronaSize = 0.2f;
        Effect2D second = light;
        second.position.y = 0.9f;
        second.coronaSize = 0.7f;
        second.color = {0, 0, 255, 128};
        document.model.geometries[0].effects2d.push_back(second);
        const Pixels pair = Draw(renderer, document, camera, true);
        std::size_t redCount = 0;
        std::size_t blueCount = 0;
        for (std::size_t offset = 0; offset < pair.size(); offset += 4)
        {
            if (pair[offset] > 0 && pair[offset + 2] == 0) ++redCount;
            if (pair[offset + 2] > 0 && pair[offset] == 0) ++blueCount;
        }
        Require(redCount > 0 && blueCount > redCount * 3,
            "Two distinct effects lost their individual color or radius.");
        document.model.geometries[0].effects2d.pop_back();
        light.position.y = 0;
        std::cout << "PASS: distinct per-effect colors and corona sizes in one model\n";

        Geometry& geometry = document.model.geometries[0];
        geometry.vertices = {{1, -0.5f, -0.5f}, {1, 0.5f, -0.5f}, {1, 0.5f, 0.5f}, {1, -0.5f, 0.5f}};
        geometry.triangles = {{0, 1, 2, 0}, {0, 2, 3, 0}};
        geometry.colors.assign(4, {30, 30, 30, 255});
        geometry.nightColors = geometry.colors;
        light.coronaSize = 1.5f;
        const Pixels unlitWall = Draw(renderer, document, camera, false);
        const Pixels front = Draw(renderer, document, camera, false, nullptr, {}, true);
        Require(front == unlitWall, "Culling hid the front of the wall.");
        geometry.triangles = {{2, 1, 0, 0}, {3, 2, 0, 0}};
        const Pixels back = Draw(renderer, document, camera, false, nullptr, {}, true);
        Require(ColoredPixels(front) > 0 && ColoredPixels(back) == 0, "Backface culling failed.");
        Require(glIsEnabled(GL_CULL_FACE) == GL_FALSE, "Culling leaked into overlays.");
        Require(Draw(renderer, document, camera, false) == front, "Two-sided rendering failed.");
        geometry.triangles = {{0, 1, 2, 0}, {0, 2, 3, 0}};
        std::cout << "PASS: global backface culling and two-sided rendering\n";
        light.flags1 |= 1;
        Require(Draw(renderer, document, camera, true) == unlitWall,
            "Obstacle-checked corona leaked around an occluding wall.");
        light.flags1 &= static_cast<std::uint8_t>(~1u);
        Require(Draw(renderer, document, camera, true) != unlitWall,
            "Depth-tested sprite edges did not draw outside the wall.");
        light.flags1 |= 8;
        document.dynamicLighting = true;
        light.position = {2, 0, 0};
        const Pixels pointLit = Draw(renderer, document, camera, false);
        document.dynamicLighting = false;
        const Pixels pointOff = Draw(renderer, document, camera, false);
        Require(pointLit != pointOff, "Dynamic point lighting was incorrectly tied to the Lights toggle.");
        Require(light.rawPayload == std::vector<std::uint8_t>({4, 3, 2, 1}), "Preview modified the original effect payload.");
        GLboolean depthWrite = GL_FALSE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
        Require(depthWrite == GL_TRUE && glIsEnabled(GL_BLEND) == GL_FALSE,
            "The effect pass left depth writes or additive blending active.");
        std::cout << "PASS: authored obstacle checks, depth clipping, independent point lighting, state/payload preservation\n";
        renderer.ReleaseTextures();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL: " << exception.what() << '\n';
        if (window != nullptr) glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
}
