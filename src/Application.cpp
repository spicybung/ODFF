#include "Application.h"
#include "FileDialog.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include <imgui.h>
#ifdef ODFF_DX9
#include <backends/imgui_impl_win32.h>
#include <backends/imgui_impl_dx9.h>
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
#else
#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl2.h>
#endif

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace
{
    void OpenExternalUrl(const char* url)
    {
#ifdef _WIN32
        ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
        const std::string command = std::string("open \"") + url + "\"";
        std::system(command.c_str());
#else
        const std::string command = std::string("xdg-open \"") + url + "\" >/dev/null 2>&1 &";
        std::system(command.c_str());
#endif
    }

    using Scene::NormalizeTextureName;

    std::size_t CountModelTextureReferences(const ModelData& model)
    {
        std::unordered_set<std::string> references;

        for (const Geometry& geometry : model.geometries)
        {
            for (const MaterialInfo& material : geometry.materials)
            {
                const std::string textureName = NormalizeTextureName(material.textureName);

                if (!textureName.empty())
                {
                    references.insert(textureName);
                }
            }
        }

        return references.size();
    }

    bool ModelHasTextureReferences(const ModelData& model)
    {
        return CountModelTextureReferences(model) != 0;
    }

    std::size_t CountResolvedModelTextures(const ModelData& model, const TxdData& dictionary)
    {
        std::unordered_set<std::string> references;
        for (const Geometry& geometry : model.geometries)
        {
            for (const MaterialInfo& material : geometry.materials)
            {
                const std::string name = NormalizeTextureName(material.textureName);
                if (!name.empty())
                {
                    references.insert(name);
                }
            }
        }

        std::size_t resolved = 0;
        for (const std::string& reference : references)
        {
            const auto found = std::find_if(
                dictionary.textures.begin(), dictionary.textures.end(), [&](const TxdTextureInfo& texture) {
                    return texture.decodeError.empty() && !texture.mipLevels.empty() &&
                           NormalizeTextureName(texture.name) == reference;
                });

            if (found != dictionary.textures.end())
            {
                ++resolved;
            }
        }

        return resolved;
    }

    using Scene::LowerAscii;

    bool LooksLikeWeaponModel(const ModelDocument& document)
    {
        for (const Frame& frame : document.model.frames)
        {
            if (Scene::IsTransientWeaponEffectFrame(frame.name))
            {
                return true;
            }
        }

        std::string base = LowerAscii(document.sourcePath.stem().string());
        static const std::unordered_set<std::string> knownWeaponNames = {
            "brassknuckle", "golfclub",  "nitestick", "knife",    "bat",       "shovel",   "poolcue",
            "katana",       "chnsaw",    "grenade",   "teargas",  "molotov",   "colt45",   "silenced",
            "desert_eagle", "chromegun", "sawnoff",   "shotgspa", "micro_uzi", "mp5lng",   "ak47",
            "m4",           "tec9",      "cuntgun",   "sniper",   "rocketla",  "heatseek", "flame",
            "minigun",      "satchel",   "bomb",      "spraycan", "fire_ex",   "camera",   "nvgoggles",
            "irgoggles",    "parachute"};

        return knownWeaponNames.find(base) != knownWeaponNames.end();
    }

    bool LooksLikePedModel(const ModelDocument& document)
    {
        if (document.model.frames.size() < 8)
        {
            return false;
        }

        static const std::unordered_set<std::string> pedBoneNames = {
            "pelvis",        "spine",        "spine1",     "spine2",           "neck",
            "head",          "l clavicle",   "r clavicle", "l upperarm",       "r upperarm",
            "l forearm",     "r forearm",    "l hand",     "r hand",           "l thigh",
            "r thigh",       "l calf",       "r calf",     "l foot",           "r foot",
            "bip01 pelvis",  "bip01 spine",  "bip01 head", "bip01 l upperarm", "bip01 r upperarm",
            "bip01 l thigh", "bip01 r thigh"};

        std::size_t matches = 0;
        for (const Frame& frame : document.model.frames)
        {
            const std::string name = LowerAscii(frame.name);
            if (pedBoneNames.find(name) != pedBoneNames.end())
            {
                ++matches;
            }
        }

        // Check several bones before treating a prop as a character.
        return matches >= 4;
    }

    void DrawStatusMark(bool passed)
    {
        const float size = ImGui::GetTextLineHeight();
        ImGui::InvisibleButton("##status", ImVec2(size, size));

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 minimum = ImGui::GetItemRectMin();
        const ImU32 color = passed ? IM_COL32(65, 205, 95, 255) : IM_COL32(235, 70, 70, 255);

        if (passed)
        {
            drawList->AddLine(ImVec2(minimum.x + size * 0.16f, minimum.y + size * 0.53f),
                              ImVec2(minimum.x + size * 0.40f, minimum.y + size * 0.78f), color, 2.5f);
            drawList->AddLine(ImVec2(minimum.x + size * 0.40f, minimum.y + size * 0.78f),
                              ImVec2(minimum.x + size * 0.86f, minimum.y + size * 0.20f), color, 2.5f);
        }
        else
        {
            drawList->AddLine(ImVec2(minimum.x + size * 0.22f, minimum.y + size * 0.22f),
                              ImVec2(minimum.x + size * 0.78f, minimum.y + size * 0.78f), color, 2.5f);
            drawList->AddLine(ImVec2(minimum.x + size * 0.78f, minimum.y + size * 0.22f),
                              ImVec2(minimum.x + size * 0.22f, minimum.y + size * 0.78f), color, 2.5f);
        }
    }

    struct CollisionOverlayEdge
    {
        std::uint32_t first = 0;
        std::uint32_t second = 0;

        bool operator==(const CollisionOverlayEdge& other) const
        {
            return first == other.first && second == other.second;
        }
    };

    struct CollisionOverlayEdgeHash
    {
        std::size_t operator()(const CollisionOverlayEdge& edge) const
        {
            const std::size_t firstHash = std::hash<std::uint32_t>{}(edge.first);

            const std::size_t secondHash = std::hash<std::uint32_t>{}(edge.second);

            return firstHash ^ (secondHash << 1);
        }
    };

    struct CollisionViewPoint
    {
        float x = 0.0f;
        float y = 0.0f;
        float depth = 0.0f;
    };

    CollisionOverlayEdge MakeCollisionOverlayEdge(std::uint32_t first, std::uint32_t second)
    {
        if (first > second)
        {
            std::swap(first, second);
        }

        return {first, second};
    }

    bool IsFiniteCollisionPoint(const Vec3& point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    }

    bool HasExtension(const std::filesystem::path& path, const std::string& wantedExtension)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return extension == wantedExtension;
    }

    bool ClipLineToRectangle(float left, float top, float right, float bottom, ImVec2& first, ImVec2& second)
    {
        const float deltaX = second.x - first.x;
        const float deltaY = second.y - first.y;

        const float p[4] = {-deltaX, deltaX, -deltaY, deltaY};

        const float q[4] = {first.x - left, right - first.x, first.y - top, bottom - first.y};

        float minimum = 0.0f;
        float maximum = 1.0f;

        for (int index = 0; index < 4; ++index)
        {
            if (std::abs(p[index]) <= 0.000001f)
            {
                if (q[index] < 0.0f)
                {
                    return false;
                }

                continue;
            }

            const float ratio = q[index] / p[index];

            if (p[index] < 0.0f)
            {
                minimum = std::max(minimum, ratio);
            }
            else
            {
                maximum = std::min(maximum, ratio);
            }

            if (minimum > maximum)
            {
                return false;
            }
        }

        const ImVec2 originalFirst = first;

        first.x = originalFirst.x + deltaX * minimum;
        first.y = originalFirst.y + deltaY * minimum;

        second.x = originalFirst.x + deltaX * maximum;
        second.y = originalFirst.y + deltaY * maximum;

        return true;
    }

    bool GeometryHasDayVertexColors(const Geometry& geometry)
    {
        return !geometry.vertices.empty() && geometry.colors.size() == geometry.vertices.size();
    }

    bool GeometryHasNightVertexColors(const Geometry& geometry)
    {
        return !geometry.vertices.empty() && geometry.nightColors.size() == geometry.vertices.size();
    }

    bool ModelHasCompleteDayVertexColors(const ModelData& model)
    {
        bool foundGeometry = false;
        for (const Geometry& geometry : model.geometries)
        {
            if (geometry.vertices.empty())
            {
                continue;
            }
            foundGeometry = true;
            if (!GeometryHasDayVertexColors(geometry))
            {
                return false;
            }
        }
        return foundGeometry;
    }

    bool ModelHasCompleteNightVertexColors(const ModelData& model)
    {
        bool foundGeometry = false;
        for (const Geometry& geometry : model.geometries)
        {
            if (geometry.vertices.empty())
            {
                continue;
            }
            foundGeometry = true;
            if (!GeometryHasNightVertexColors(geometry))
            {
                return false;
            }
        }
        return foundGeometry;
    }

    bool DocumentHasCollision(const ModelDocument& document)
    {
        if (document.collisionDetached)
        {
            return false;
        }

        return document.hasCollision || document.model.hasNormalCollision || document.model.hasSampCollision;
    }
}

#ifdef ODFF_DX9
LRESULT CALLBACK Application::WindowProc(HWND handle, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* application = reinterpret_cast<Application*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (application && message == WM_CLOSE)
    {
        application->RequestExit();
        return 0;
    }
    if (application && message == WM_DROPFILES)
    {
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        const UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
        std::vector<std::filesystem::path> paths;
        for (UINT index = 0; index < count; ++index)
        {
            const UINT length = DragQueryFileW(drop, index, nullptr, 0);
            std::wstring path(length + 1, 0);
            if (DragQueryFileW(drop, index, path.data(), length + 1))
            {
                paths.emplace_back(path.c_str());
            }
        }
        DragFinish(drop);
        application->DropFiles(paths);
        return 0;
    }
    if (ImGui_ImplWin32_WndProcHandler(handle, message, wParam, lParam))
    {
        return 1;
    }
    return DefWindowProcW(handle, message, wParam, lParam);
}
#endif

bool Application::Initialize()
{
    if (!renderer.sprites.Load())
    {
        return false;
    }
#ifdef ODFF_DX9
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ODFF";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return false;
    }
    window = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"ODFF v0.3.7", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1280, 820, nullptr, nullptr, wc.hInstance, this);
    if (!window)
    {
        return false;
    }
#else
    if (!glfwInit())
    {
        return false;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);

    window = glfwCreateWindow(1280, 820, "ODFF v0.3.7", nullptr, nullptr);
    if (window == nullptr)
    {
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    glfwSetWindowUserPointer(window, this);
    glfwSetDropCallback(window, [](GLFWwindow* handle, int count, const char** names) {
        std::vector<std::filesystem::path> paths;
        for (int i = 0; i < count; ++i)
        {
            paths.push_back(std::filesystem::u8path(names[i]));
        }
        static_cast<Application*>(glfwGetWindowUserPointer(handle))->DropFiles(paths);
    });
#endif
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 2.0f;
    style.FrameRounding = 2.0f;
    style.ScrollbarRounding = 2.0f;

    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.105f, 0.108f, 0.118f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.092f, 0.095f, 0.104f, 1.0f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(0.115f, 0.118f, 0.128f, 0.98f);

#ifdef ODFF_DX9
    if (!ImGui_ImplWin32_Init(window) || !renderer.Initialize(window))
    {
        MessageBoxW(nullptr, L"Could not start Direct3D 9.", L"ODFF", MB_ICONERROR);
        renderer.Shutdown();
        if (io.BackendPlatformUserData)
        {
            ImGui_ImplWin32_Shutdown();
        }
        ImGui::DestroyContext();
        DestroyWindow(window);
        return false;
    }
    ShowWindow(window, SW_SHOW);
#else
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL2_Init();
#endif

    return true;
}

int Application::Run()
{
    while (!forceExitRequested)
    {
#ifdef ODFF_DX9
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                return 0;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (forceExitRequested)
        {
            break;
        }
        RECT client{};
        GetClientRect(window, &client);
        if (IsIconic(window) || !renderer.Ready(client.right, client.bottom))
        {
            Sleep(30);
            continue;
        }
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
#else
        glfwPollEvents();
        if (glfwWindowShouldClose(window))
        {
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            RequestExit();
        }
        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplGlfw_NewFrame();
#endif
        ImGui::NewFrame();
        effectPreview.elapsedSeconds = ImGui::GetTime();
        if (viewportHovered)
        {
            pendingScroll += ImGui::GetIO().MouseWheel;
        }

        const Camera previousCamera = camera;
        const ViewMode previousView = viewMode;
        const bool previousCollision = showCollision;
        const bool previousEffects = showEffects2D;
        const bool previousGrid = showGrid;
        const CollisionMode previousCollisionMode = collisionMode;

        try
        {
            if (catastrophicErrorOpen)
            {
                DrawCatastrophicError();
                DrawExitSafety();
            }
            else
            {
                DrawMainMenu();

                const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
                ImGui::SetNextWindowPos(mainViewport->WorkPos);
                ImGui::SetNextWindowSize(mainViewport->WorkSize);

                const ImGuiWindowFlags rootFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                                   ImGuiWindowFlags_NoBringToFrontOnFocus |
                                                   ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_MenuBar;

                ImGui::Begin("ODFFRoot", nullptr, rootFlags);

                DrawToolbar();

                const float statusHeight = ImGui::GetFrameHeightWithSpacing();
                const float contentHeight = ImGui::GetContentRegionAvail().y - statusHeight;

                ImGui::BeginChild("Content", ImVec2(0.0f, contentHeight), false);

                const bool groupMode = documents.size() > 1;

                if (groupMode)
                {
                    ImGui::BeginChild("ModelList", ImVec2(240.0f, 0.0f), true);
                    DrawModelList();
                    ImGui::EndChild();
                    ImGui::SameLine();
                }

                const float propertiesWidth = 290.0f;
                ImGui::BeginChild("ViewportArea",
                                  ImVec2(-propertiesWidth - ImGui::GetStyle().ItemSpacing.x, 0.0f), true);
                DrawViewport();
                ImGui::EndChild();

                ImGui::SameLine();

                ImGui::BeginChild("Properties", ImVec2(propertiesWidth, 0.0f), true);
                DrawProperties();
                ImGui::EndChild();

                ImGui::EndChild();

                DrawStatusBar();
                ImGui::End();

                DrawTextureEditor();
                DrawMap();
                DrawPose();
                DrawWorkspaceSafety();
                DrawFileError();
            }
        }
        catch (const std::exception& error)
        {
            SetCatastrophicError(error.what());
        }
        catch (...)
        {
            SetCatastrophicError("Unexpected error.");
        }

        if ((!documents.empty() || !txd.textures.empty()) &&
            (previousCamera.yaw != camera.yaw || previousCamera.pitch != camera.pitch ||
             previousCamera.roll != camera.roll || previousCamera.distance != camera.distance ||
             previousCamera.target.x != camera.target.x || previousCamera.target.y != camera.target.y ||
             previousCamera.target.z != camera.target.z || previousView != viewMode ||
             previousCollision != showCollision || previousEffects != showEffects2D ||
             previousGrid != showGrid || previousCollisionMode != collisionMode))
        {
            projectDirty = true;
        }

        ImGui::Render();

#ifdef ODFF_DX9
        renderer.Present();
#else
        int framebufferWidth = 0;
        int framebufferHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);

        glViewport(0, 0, framebufferWidth, framebufferHeight);
        glClearColor(0.52f, 0.53f, 0.56f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
#endif

        if (executeWorkspaceActionPending)
        {
            executeWorkspaceActionPending = false;
            ExecuteWorkspaceAction();
        }
    }

    return 0;
}

void Application::Shutdown()
{
    ReleasePreview();
#ifdef ODFF_DX9
    renderer.Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    DestroyWindow(window);
#else
    renderer.ReleaseTextures();
    ImGui_ImplOpenGL2_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
#endif
    window = nullptr;
}

void Application::SetCatastrophicError(std::string details)
{
    if (details.empty())
    {
        details = "Unexpected error.";
    }

    catastrophicErrorDetails = std::move(details);
    catastrophicErrorOpen = true;
    catastrophicErrorPopupRequested = true;
    SetStatus("ODFF error");
}

void Application::DrawCatastrophicError()
{
    if (catastrophicErrorPopupRequested)
    {
        ImGui::OpenPopup("ODFF Error");
        catastrophicErrorPopupRequested = false;
    }

    if (!ImGui::BeginPopupModal("ODFF Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("ODFF could not continue.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Error details:");

    ImGui::BeginChild("##CatastrophicErrorDetails", ImVec2(620.0f, 120.0f), true);
    ImGui::TextWrapped("%s", catastrophicErrorDetails.c_str());
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::TextWrapped(
        "Please report this error on the ODFF GitHub and include what you were doing when it occurred.");

    const char* githubLabel = "github.com/spicybung/ODFF/issues";
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.65f, 1.0f, 1.0f));
    ImGui::TextUnformatted(githubLabel);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("Open the ODFF GitHub issues page");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        OpenExternalUrl("https://github.com/spicybung/ODFF/issues");
    }

    ImGui::Spacing();
    if (ImGui::Button("Copy Error Details", ImVec2(160.0f, 0.0f)))
    {
        ImGui::SetClipboardText(catastrophicErrorDetails.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Report on GitHub", ImVec2(150.0f, 0.0f)))
    {
        OpenExternalUrl("https://github.com/spicybung/ODFF/issues");
    }
    ImGui::SameLine();
    if (ImGui::Button("Exit ODFF", ImVec2(120.0f, 0.0f)))
    {
        RequestExit();
    }

    ImGui::EndPopup();
}

void Application::DrawMainMenu()
{
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && io.KeyCtrl && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
    {
        if (ImGui::IsKeyPressed(ImGuiKey_S, false))
        {
            SaveProject(io.KeyShift);
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_O, false))
        {
            const auto path = FileDialog::OpenProjectFile();
            if (!path.empty())
            {
                RequestWorkspaceAction(WorkspaceAction::OpenProject, {path});
            }
        }
    }

    if (!ImGui::BeginMainMenuBar())
    {
        return;
    }

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("New Project"))
        {
            RequestWorkspaceAction(WorkspaceAction::NewProject);
        }
        if (ImGui::MenuItem("Open Project...", "Ctrl+O"))
        {
            const auto path = FileDialog::OpenProjectFile();
            if (!path.empty())
            {
                RequestWorkspaceAction(WorkspaceAction::OpenProject, {path});
            }
        }
        if (ImGui::MenuItem("Save Project", "Ctrl+S"))
        {
            SaveProject(false);
        }
        if (ImGui::MenuItem("Save Project As...", "Ctrl+Shift+S"))
        {
            SaveProject(true);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Import Model(s)..."))
        {
            LoadDffPaths(FileDialog::OpenDffFiles(true), false);
        }
        if (ImGui::MenuItem("Import IFP...", nullptr, false, CanImportIfp()))
        {
            OpenIfp(FileDialog::OpenIfp());
        }
        if (ImGui::MenuItem("Import IPL..."))
        {
            const auto path = FileDialog::OpenIpl();
            if (!path.empty())
            {
                iplPath = path;
                mapOpen = true;
            }
        }
        if (ImGui::MenuItem("Export PWN...", nullptr, false, !mapData.placements.empty()))
        {
            mapOpen = true;
        }
        if (ImGui::MenuItem("Export Model...", nullptr, false,
                            SelectedDocument() != nullptr && SelectedDocument()->loaded))
        {
            selectedExportRequested = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
        {
            RequestExit();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Backface Culling", nullptr, &backfaceCulling);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("Applies to all models. Turn off to render both sides of each face.");
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Tools"))
    {
        const auto* current = SelectedDocument();
        if (ImGui::MenuItem("Bake Radiosity", nullptr, lightOpen,
                            current && current->loaded && !current->model.standaloneCol3))
        {
            lightOpen = !lightOpen;
            lightDragging = false;
            light.source = Radiosity::Source::Model;
            bakeAll = false;
        }
        if (ImGui::MenuItem("TXD Editor"))
        {
            textureEditorOpen = true;
        }
        ImGui::EndMenu();
    }
    if (!projectPath.empty())
    {
        ImGui::TextDisabled("%s%s", projectPath.filename().u8string().c_str(), projectDirty ? " *" : "");
    }

    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("SA-MP and open.mp errors"))
        {
            sampOmpErrorListPopupOpen = true;
        }

        ImGui::Separator();

        if (ImGui::MenuItem("About"))
        {
            aboutPopupOpen = true;
        }

        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();

    if (sampOmpErrorListPopupOpen)
    {
        ImGui::OpenPopup("SA-MP and open.mp errors");
        sampOmpErrorListPopupOpen = false;
    }

    if (ImGui::BeginPopupModal("SA-MP and open.mp errors", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("SA-MP 0.3.DL model / texture validation");
        ImGui::Separator();

        if (ImGui::BeginChild("##SampOmpErrorList", ImVec2(760.0f, 430.0f), true))
        {
            ImGui::TextWrapped("44000  \"Could not validate 0x%%X.dff. Error(%%d) Deleting..\"");
            ImGui::TextDisabled("Invalid DFF structure.");
            ImGui::Spacing();

            ImGui::TextWrapped("44006  \"Could not validate 0x%%X.dff. Error(%%d:0x%%X) Deleting..\"");
            ImGui::TextDisabled("Malformed geometry-list or geometry structure.");
            ImGui::Spacing();

            ImGui::TextWrapped("44007  \"Could not validate 0x%%X.dff. Error(%%d:0x%%X) Deleting..\"");
            ImGui::TextDisabled("Invalid expected RenderWare structure or count.");
            ImGui::Spacing();

            ImGui::TextWrapped("44012  \"Could not validate 0x%%X.dff. Error(%%d:0x%%X) Deleting..\"");
            ImGui::TextDisabled("Frame count rejected; SA-MP allows fewer than 256 frames.");
            ImGui::Spacing();

            ImGui::TextWrapped("44014 / 44015 / 44016 / 44017  \"Could not validate 0x%%X.dff. "
                               "Error(%%d:0x%%X) Deleting..\"");
            ImGui::TextDisabled("Check the mesh and its frame links.");
            ImGui::Spacing();

            ImGui::Separator();

            ImGui::TextWrapped("54000  \"Could not verify 0x%%X.txd. Error(%%d) Deleting..\"");
            ImGui::TextDisabled("Invalid TXD root / texture dictionary structure.");
            ImGui::Spacing();

            ImGui::TextWrapped("54002  \"Could not verify 0x%%X.txd. Error(%%d) Deleting..\"");
            ImGui::TextDisabled("Texture dictionary entry count or content is invalid.");
            ImGui::Spacing();

            ImGui::TextWrapped("54005  \"Could not verify 0x%%X.txd. Error(%%d) Deleting..\"");
            ImGui::TextDisabled("Invalid texture name or string data.");
            ImGui::Spacing();

            ImGui::TextWrapped("54007  \"Could not verify 0x%%X.txd. Error(%%d) Deleting..\"");
            ImGui::TextDisabled("Texture raster dimensions exceed the accepted 2048 limit.");
            ImGui::Spacing();

            ImGui::Separator();

            ImGui::TextWrapped("\"SA-MP: FrameNode name was too long (%%u). SA-MP must exit.\"");
            ImGui::TextDisabled("Frame-node name exceeds the 22-byte client-safe limit.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[warning] Too many textures in 0x%%X.txd. (%%u) Deleting..\"");
            ImGui::TextDisabled("TXD contains more than 1024 textures.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[Error] not a COL3 collision\"");
            ImGui::TextDisabled("Embedded collision is not COL3.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[Error] model loader failed to load col.\"");
            ImGui::TextDisabled("Collision parsing or loading failed.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[Error] model loader failed to allocated a new col.\"");
            ImGui::TextDisabled("The client could not allocate a collision model.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[error] Failed to load texture for model ID: %%d\"");
            ImGui::TextDisabled("Custom-model texture loading failed.");
            ImGui::Spacing();

            ImGui::TextWrapped("\"[error] Failed to load model ID: %%d\"");
            ImGui::TextDisabled("Custom DFF/model loading failed.");
        }
        ImGui::EndChild();

        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (aboutPopupOpen)
    {
        ImGui::OpenPopup("About ODFF");
        aboutPopupOpen = false;
    }

    if (ImGui::BeginPopupModal("About ODFF", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("ODFF 0.3.7");
        ImGui::Separator();

        ImGui::TextUnformatted("DFF and COL3 editing, lighting and map export");
        ImGui::Separator();

        ImGui::TextUnformatted("Controls:");
        ImGui::TextUnformatted("Z: View wheel");
        ImGui::Separator();

        ImGui::TextWrapped("SA-MP and open.mp are third-party projects. ODFF and Reigns Studios are not "
                           "affiliated with or endorsed by the SA-MP & open.mp teams.");
        ImGui::TextUnformatted("Support open.mp and SA-MP!");
        ImGui::Separator();

        ImGui::TextUnformatted("Reigns Studios 2026");

        const char* githubLabel = "github.com/spicybung/ODFF";
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.65f, 1.0f, 1.0f));
        ImGui::TextUnformatted(githubLabel);
        ImGui::PopStyleColor();

        if (ImGui::IsItemHovered())
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Open https://github.com/spicybung/ODFF");
        }

        if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        {
            OpenExternalUrl("https://github.com/spicybung/ODFF");
        }

        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    DrawExitSafety();
}

std::vector<std::string> Application::UnsavedDocumentNames() const
{
    std::vector<std::string> names;
    for (const std::unique_ptr<ModelDocument>& document : documents)
    {
        if (document != nullptr && document->hasUnsavedChanges)
        {
            names.push_back(document->displayName);
        }
    }
    return names;
}

void Application::RequestExit()
{
    pendingWorkspaceAction = WorkspaceAction::None;
    pendingWorkspacePaths.clear();
    pendingDropTxd.clear();
    pendingDropIfp.clear();
    workspaceSafetyRequested = false;
    executeWorkspaceActionPending = false;

    if (!HasWorkspaceChanges())
    {
        forceExitRequested = true;
        return;
    }

    exitSafetyPopupOpen = true;
}

void Application::DrawExitSafety()
{
    if (exitSafetyPopupOpen)
    {
        ImGui::OpenPopup("Unsaved Progress");
        exitSafetyPopupOpen = false;
    }

    if (!ImGui::BeginPopupModal("Unsaved Progress", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    const std::vector<std::string> unsavedNames = UnsavedDocumentNames();
    ImGui::TextWrapped("Save the current project before exiting?");

    if (!unsavedNames.empty())
    {
        ImGui::Spacing();
        const std::size_t shown = std::min<std::size_t>(unsavedNames.size(), 8);
        for (std::size_t index = 0; index < shown; ++index)
        {
            ImGui::BulletText("%s", unsavedNames[index].c_str());
        }
        if (unsavedNames.size() > shown)
        {
            ImGui::TextDisabled("...and %d more", static_cast<int>(unsavedNames.size() - shown));
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("Save Project", ImVec2(120.0f, 0.0f)) && SaveProject(false))
    {
        forceExitRequested = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Exit Anyway", ImVec2(120.0f, 0.0f)))
    {
        forceExitRequested = true;
        ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
    {
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::DrawToolbar()
{
    if (lightOpen)
    {
        DrawLight();
        return;
    }
    if (ImGui::Button("Open Model"))
    {
        const auto paths = FileDialog::OpenDffFiles(false);
        if (!paths.empty())
        {
            RequestWorkspaceAction(WorkspaceAction::OpenDff, paths);
        }
    }

    ImGui::SameLine();

    if (ImGui::Button("Open Folder"))
    {
        const auto path = FileDialog::SelectDffFolder();
        if (!path.empty())
        {
            RequestWorkspaceAction(WorkspaceAction::OpenFolder, {path});
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Open a folder containing multiple DFF files");
    }

    ImGui::SameLine();

    if (ImGui::Button("Import TXD"))
    {
        if (documents.empty())
        {
            importTxdNoDffErrorOpen = true;
        }
        else
        {
            const auto path = FileDialog::OpenTxdFile();
            if (!path.empty())
            {
                RequestWorkspaceAction(WorkspaceAction::ImportTxd, {path});
            }
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Import a TXD for the currently opened DFF model or group");
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    ImGui::Checkbox("Collision", &showCollision);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Whether collision is visible");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Lights", &showEffects2D);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Whether lights are visible");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &showGrid);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Whether the grid is visible");
    }

    if (importTxdNoDffErrorOpen)
    {
        ImGui::OpenPopup("Import TXD Error");
        importTxdNoDffErrorOpen = false;
    }

    if (ImGui::BeginPopupModal("Import TXD Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("A DFF must be opened before importing a TXD.");
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void Application::DrawModelList()
{
    ImGui::TextUnformatted("Model Group");
    ImGui::Separator();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(documents.size()));

    while (clipper.Step())
    {
        for (int visibleIndex = clipper.DisplayStart; visibleIndex < clipper.DisplayEnd; ++visibleIndex)
        {
            const std::size_t index = static_cast<std::size_t>(visibleIndex);
            const bool selected = index == selectedIndex;
            const ModelDocument& document = *documents[index];

            ImGui::PushID(visibleIndex);

            if (document.validationState == ModelValidationState::NotScanned)
            {
                const float markSize = ImGui::GetTextLineHeight();
                ImGui::InvisibleButton("##unscanned", ImVec2(markSize, markSize));
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                const ImVec2 center = ImVec2(ImGui::GetItemRectMin().x + markSize * 0.5f,
                                             ImGui::GetItemRectMin().y + markSize * 0.5f);
                drawList->AddCircle(center, markSize * 0.25f, IM_COL32(135, 140, 150, 255), 12, 1.5f);
            }
            else
            {
                DrawStatusMark(document.validationState == ModelValidationState::Passed);
            }
            ImGui::SameLine();

            if (ImGui::Selectable(document.displayName.c_str(), selected))
            {
                const std::size_t previousIndex = selectedIndex;
                selectedIndex = index;
                if (previousIndex != selectedIndex)
                {
                    vertexEditor = {};
                    projectDirty = true;
                }

                const bool loaded = EnsureDocumentLoaded(selectedIndex);
                if (loaded)
                {
                    camera.Frame(documents[selectedIndex]->model.bounds);
                    if (!document.model.standaloneCol3)
                    {
                        FindAndLoadMatchingTxd({documents[selectedIndex]->sourcePath});
                    }
                }

                if (previousIndex != selectedIndex)
                {
                    UnloadDocumentIfPristine(previousIndex);
                }
            }

            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }

            ImGui::PopID();
        }
    }
}

void Application::DrawProperties()
{
    if (selectedExportRequested)
    {
        selectedExportRequested = false;
        ExportSelectedDff();
    }
    ModelDocument* document = SelectedDocument();

    ImGui::TextUnformatted("Model");
    ImGui::Separator();
    if (document && document->loaded)
    {
        vertexEditor.Bind(*document);
        if (PedPose::Compatible(*document) && ImGui::Button("Ped poses", ImVec2(-1, 0)))
        {
            if (animations.empty())
            {
                OpenIfp(FileDialog::OpenIfp());
            }
            else
            {
                poseOpen = true;
            }
        }
        if (ImGui::Button(vertexEditor.move.enabled ? "Finish Vertex Edit [Tab]" : "Edit Vertices [Tab]",
                          ImVec2(-1, 0)))
        {
            ToggleVertices(*document);
        }
        if (vertexEditor.move.enabled)
        {
            ImGui::Text("%zu selected", vertexEditor.SelectedCount());
            ImGui::TextWrapped("Drag a point or press G to move. X, Y or Z locks movement. B selects a "
                               "rectangle. V selects points.");
            ImGui::Checkbox("Select through", &document->vertexPaintThrough);
        }
        if (ImGui::BeginCombo("COL3 export", dffExporter.preferSamp ? "SA-MP" : "San Andreas"))
        {
            if (ImGui::Selectable("SA-MP", dffExporter.preferSamp))
            {
                dffExporter.preferSamp = true;
            }
            if (ImGui::Selectable("San Andreas", !dffExporter.preferSamp))
            {
                dffExporter.preferSamp = false;
            }
            ImGui::EndCombo();
        }
        if (document->model.standaloneCol3)
        {
            ImGui::TextWrapped("%s", document->displayName.c_str());
            for (const auto& mesh : document->model.geometries)
            {
                ImGui::Text("%s  %zu verts  %zu faces", mesh.name.c_str(), mesh.vertices.size(),
                            mesh.triangles.size());
            }
            if (ImGui::Button("Export COL3", ImVec2(-1, 0)))
            {
                ExportSelectedDff();
            }
            return;
        }
    }

    if (document == nullptr)
    {
        ImGui::TextDisabled("No model open.");
    }
    else
    {
        ImGui::TextWrapped("%s", document->displayName.c_str());

        ImGui::PushID("model-validation");
        if (document->validationState == ModelValidationState::NotScanned)
        {
            ImGui::TextDisabled("Model: not scanned");
        }
        else
        {
            const bool modelPassed = document->validationState == ModelValidationState::Passed;
            DrawStatusMark(modelPassed);
            ImGui::SameLine();
            ImGui::TextUnformatted(modelPassed ? "Model: OK" : "Model: FAIL");

            DrawStatusMark(document->clumpValid);
            ImGui::SameLine();
            ImGui::TextUnformatted(document->clumpValid ? "Model structure: OK" : "Model structure: FAIL");

            DrawStatusMark(document->atomicsValid);
            ImGui::SameLine();
            ImGui::Text("%s (%zu)", document->atomicsValid ? "Mesh links: OK" : "Mesh links: FAIL",
                        document->scannedAtomicCount);

            DrawStatusMark(document->extensionsValid);
            ImGui::SameLine();
            ImGui::Text("%s (%zu)", document->extensionsValid ? "Extra data: OK" : "Extra data: FAIL",
                        document->scannedExtensionCount);

            if (!document->validationError.empty())
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextDisabled("Failure: %s", document->validationError.c_str());
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::PopID();

        ImGui::Spacing();
        ImGui::Text("Meshes: %zu", document->model.geometries.size());
        ImGui::Text("Frames: %zu", document->model.frames.size());
        ImGui::Text("Objects: %zu", document->model.atomics.size());

        std::size_t vertexCount = 0;
        std::size_t triangleCount = 0;
        std::size_t materialCount = 0;
        std::unordered_set<std::string> textureReferences;

        for (const Geometry& geometry : document->model.geometries)
        {
            vertexCount += geometry.vertices.size();
            triangleCount += geometry.triangles.size();
            materialCount += geometry.materials.size();

            for (const MaterialInfo& material : geometry.materials)
            {
                const std::string textureName = NormalizeTextureName(material.textureName);
                if (!textureName.empty())
                {
                    textureReferences.insert(textureName);
                }
            }
        }

        ImGui::Text("Vertices: %zu", vertexCount);
        ImGui::Text("Faces: %zu", triangleCount);
        ImGui::Text("Materials: %zu", materialCount);

        std::size_t resolvedTextures = 0;
        for (const std::string& reference : textureReferences)
        {
            const auto found =
                std::find_if(txd.textures.begin(), txd.textures.end(), [&](const TxdTextureInfo& texture) {
                    return texture.decodeError.empty() && !texture.mipLevels.empty() &&
                           NormalizeTextureName(texture.name) == reference;
                });

            if (found != txd.textures.end())
            {
                ++resolvedTextures;
            }
        }

        ImGui::Text("Textures found: %zu/%zu", resolvedTextures, textureReferences.size());

        const bool normalCollisionPassed =
            document->model.hasNormalCollision && document->model.normalCollisionValid;

        const bool sampCollisionPassed =
            document->model.hasSampCollision && document->model.sampCollisionValid;

        ImGui::PushID("collision-status");
        const bool collisionBroken =
            (document->model.hasSampCollision || document->model.hasNormalCollision) &&
            !normalCollisionPassed && !sampCollisionPassed;

        const bool pendingCollision =
            document->hasCollision && document->collisionExportMode == CollisionExportMode::AttachOrReplace;

        const bool weaponWithoutCollision = !document->model.hasSampCollision &&
                                            !document->model.hasNormalCollision && !document->hasCollision &&
                                            LooksLikeWeaponModel(*document);

        const bool pedWithoutCollision = !weaponWithoutCollision && !document->model.hasSampCollision &&
                                         !document->model.hasNormalCollision && !document->hasCollision &&
                                         LooksLikePedModel(*document);

        DrawStatusMark(pendingCollision || sampCollisionPassed || normalCollisionPassed ||
                       pedWithoutCollision);
        ImGui::SameLine();
        if (pendingCollision)
        {
            ImGui::Text("Collision on export: %s", dffExporter.preferSamp ? "SA-MP" : "San Andreas");
        }
        else if (sampCollisionPassed)
        {
            ImGui::TextUnformatted("Collision: SA-MP");
        }
        else if (normalCollisionPassed)
        {
            ImGui::Text("Collision: %s", document->model.collisionFormat.c_str());
        }
        else if (collisionBroken)
        {
            ImGui::TextUnformatted("Collision: Invalid");
        }
        else if (weaponWithoutCollision)
        {
            ImGui::TextUnformatted("Collision: None");
        }
        else if (pedWithoutCollision)
        {
            ImGui::TextUnformatted("Collision: None needed");
        }
        else
        {
            ImGui::TextUnformatted("Collision: None");
        }
        ImGui::PopID();

        ImGui::Text("Lights: %zu", document->model.omniLightCount);

        if (document->model.omniLightCount != 0)
        {
            ImGui::PushID("light-status");
            DrawStatusMark(true);
            ImGui::SameLine();
            ImGui::TextUnformatted("Light data: OK");
            ImGui::PopID();
        }

        if (ImGui::Checkbox("Dynamic Lighting", &document->dynamicLighting))
        {
            projectDirty = true;
        }

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("Light the mesh with its own 2DFX lights.");
        }

        vertexEditor.Bind(*document);
        const bool hasDayVertexColors = ModelHasCompleteDayVertexColors(document->model);
        const bool hasNightVertexColors = ModelHasCompleteNightVertexColors(document->model);
        ImGui::Separator();
        ImGui::TextUnformatted("Vertex lighting [N]");
        auto selectPrelight = [&](bool night) {
            vertexEditor.EndStroke(*document);
            document->showNightVertexColors = night;
            document->vertexPaintNight = night;
            if (effectPreview.useGameTime)
            {
                effectPreview.hour = night ? 0.f : 12.f;
            }
            projectDirty = true;
        };
        const float weight = Scene::NightWeight(*document, effectPreview);
        const float halfWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ImGui::Selectable("Day", weight == 0, 0, ImVec2(halfWidth, 24)))
        {
            selectPrelight(false);
        }
        ImGui::SameLine();
        if (ImGui::Selectable("Night", weight == 1, 0, ImVec2(halfWidth, 24)))
        {
            selectPrelight(true);
        }
        if (ImGui::Checkbox("Match lights to time of day", &effectPreview.useGameTime))
        {
            if (effectPreview.useGameTime)
            {
                effectPreview.hour = document->showNightVertexColors ? 0.f : 12.f;
            }
            projectDirty = true;
        }
        if (effectPreview.useGameTime)
        {
            ImGui::BeginDisabled(document->vertexPaintMode);
            if (ImGui::SliderFloat("Hour", &effectPreview.hour, 0.f, 24.f, "%.2f"))
            {
                document->showNightVertexColors = EffectPreview::NightBalance(effectPreview.hour) >= 0.5f;
                document->vertexPaintNight = document->showNightVertexColors;
                projectDirty = true;
            }
            ImGui::EndDisabled();
            ImGui::Text("Day %.0f%%   Night %.0f%%", 100 * (1 - weight), 100 * weight);
        }
        if (document->model.omniLightCount && ImGui::Checkbox("Animate lights", &effectPreview.animate))
        {
            projectDirty = true;
        }
        if (!document->vertexPaintMode)
        {
            if (!hasDayVertexColors && !hasNightVertexColors)
            {
                ImGui::TextDisabled("No day/night vertex colors in this model.");
            }
            else if (!hasDayVertexColors)
            {
                ImGui::TextDisabled("Day vertex colors not present.");
            }
            else if (!hasNightVertexColors)
            {
                ImGui::TextDisabled("Night vertex colors not present.");
            }
        }

        if (ImGui::Button(document->vertexPaintMode ? "Finish Editing Vertex Colors" : "Edit Vertex Colors",
                          ImVec2(-1.0f, 0.0f)))
        {
            vertexEditor.EndStroke(*document);
            vertexEditor.dragging = false;
            vertexEditor.move.Cancel();
            vertexEditor.move.enabled = false;
            vertexEditor.tool = VertexEditTool::Paint;
            document->vertexPaintMode = !document->vertexPaintMode;
            document->vertexPaintNight = document->showNightVertexColors;
            projectDirty = true;
        }

        if (document->vertexPaintMode)
        {
            auto tooltip = [](const char* text) {
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
                {
                    ImGui::SetTooltip("%s", text);
                }
            };
            ImGui::Separator();
            int tool = static_cast<int>(vertexEditor.tool);
            ImGui::RadioButton("Paint", &tool, static_cast<int>(VertexEditTool::Paint));
            tooltip("Paint vertices under the brush. P selects this tool. Alt + left drag rotates the view.");
            ImGui::SameLine();
            ImGui::RadioButton("Select", &tool, static_cast<int>(VertexEditTool::Select));
            tooltip("Click a vertex. Shift adds to the selection; Ctrl removes. V selects this tool.");
            ImGui::SameLine();
            ImGui::RadioButton("Box", &tool, static_cast<int>(VertexEditTool::Box));
            tooltip("Drag a rectangle to select vertices. Shift adds; Ctrl removes. B selects this tool.");
            if (tool != static_cast<int>(vertexEditor.tool))
            {
                vertexEditor.EndStroke(*document);
                vertexEditor.dragging = false;
                vertexEditor.tool = static_cast<VertexEditTool>(tool);
            }

            const char* geometryLabel =
                vertexEditor.activeGeometry < 0
                    ? "All geometry"
                    : document->model.geometries[static_cast<std::size_t>(vertexEditor.activeGeometry)]
                          .name.c_str();
            if (ImGui::BeginCombo("Geometry", geometryLabel))
            {
                if (ImGui::Selectable("All geometry", vertexEditor.activeGeometry < 0))
                {
                    vertexEditor.activeGeometry = -1;
                }
                for (std::size_t index = 0; index < document->model.geometries.size(); ++index)
                {
                    ImGui::PushID(static_cast<int>(index));
                    const std::string label = document->model.geometries[index].name.empty()
                                                  ? "Geometry " + std::to_string(index)
                                                  : document->model.geometries[index].name;
                    if (ImGui::Selectable(label.c_str(),
                                          vertexEditor.activeGeometry == static_cast<int>(index)))
                    {
                        vertexEditor.activeGeometry = static_cast<int>(index);
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            tooltip("Limit selection and painting to one geometry group.");
            ImGui::Text("Selected: %zu", vertexEditor.SelectedCount());
            ImGui::SameLine();
            if (ImGui::SmallButton("All"))
            {
                vertexEditor.SelectAll(true);
            }
            tooltip("Select every vertex in the chosen geometry group. A also selects all.");
            ImGui::SameLine();
            if (ImGui::SmallButton("None"))
            {
                vertexEditor.SelectAll(false);
            }
            tooltip("Clear the selection in the chosen geometry group. Alt + A also clears it.");
            ImGui::Checkbox("Selected only", &vertexEditor.selectedOnly);
            tooltip("Limit brush painting and layer copies to selected vertices.");
            if (ImGui::Checkbox("X-Ray", &document->vertexPaintThrough))
            {
                projectDirty = true;
            }
            tooltip("Select and paint through the model. Turn off to affect only visible vertices.");

            Color4& paintColor =
                document->vertexPaintNight ? document->nightVertexPaintColor : document->dayVertexPaintColor;
            float rgba[4] = {paintColor.r / 255.0f, paintColor.g / 255.0f, paintColor.b / 255.0f,
                             paintColor.a / 255.0f};
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 240.0f));
            if (ImGui::ColorPicker4("##vertex-color-wheel", rgba,
                                    ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_AlphaBar |
                                        ImGuiColorEditFlags_AlphaPreviewHalf |
                                        ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoLabel))
            {
                auto toByte = [](float value) {
                    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
                };
                paintColor = {toByte(rgba[0]), toByte(rgba[1]), toByte(rgba[2]), toByte(rgba[3])};
                projectDirty = true;
            }
            if (ImGui::Button(vertexEditor.tool == VertexEditTool::Sample ? "Cancel Sample" : "Sample Color"))
            {
                vertexEditor.tool = vertexEditor.tool == VertexEditTool::Sample ? VertexEditTool::Paint
                                                                                : VertexEditTool::Sample;
            }
            tooltip("Click a vertex to sample its current day or night color. I activates the eyedropper.");

            if (vertexEditor.tool == VertexEditTool::Paint)
            {
                if (ImGui::SliderFloat("Radius", &document->vertexPaintBrushRadius, 2.0f, 160.0f, "%.0f px"))
                {
                    projectDirty = true;
                }
                tooltip("Brush radius in screen pixels.");
                ImGui::SliderFloat("Strength", &vertexEditor.strength, 0.01f, 1.0f, "%.2f");
                tooltip("How strongly each stroke blends the paint color into the existing vertex colors.");
                ImGui::SliderFloat("Hardness", &vertexEditor.hardness, 0.0f, 1.0f, "%.2f");
                tooltip("A softer brush fades toward its edge.");
            }

            ImGui::BeginDisabled(vertexEditor.SelectedCount() == 0);
            if (ImGui::Button("Fill Selected"))
            {
                projectDirty |= vertexEditor.FillSelected(*document, document->vertexPaintNight, paintColor);
            }
            tooltip("Fill selected vertices with the current color in the active day or night layer.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!vertexEditor.CanUndo());
            if (ImGui::Button("Undo"))
            {
                projectDirty |= vertexEditor.Undo(*document);
            }
            tooltip("Undo the last vertex-color edit. Ctrl + Z.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!vertexEditor.CanRedo());
            if (ImGui::Button("Redo"))
            {
                projectDirty |= vertexEditor.Redo(*document);
            }
            tooltip("Redo the last vertex-color edit. Ctrl + Shift + Z.");
            ImGui::EndDisabled();

            ImGui::BeginDisabled(!vertexEditor.CanCopy(*document, false));
            if (ImGui::Button("Day -> Night"))
            {
                projectDirty |= vertexEditor.CopyColors(*document, false);
            }
            tooltip("Copy actual day vertex colors to the night layer. Respects the geometry group and "
                    "Selected only.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!vertexEditor.CanCopy(*document, true));
            if (ImGui::Button("Night -> Day"))
            {
                projectDirty |= vertexEditor.CopyColors(*document, true);
            }
            tooltip("Copy actual night vertex colors to the day layer. Respects the geometry group and "
                    "Selected only.");
            ImGui::EndDisabled();
            if (vertexEditor.undoLimitReached)
            {
                ImGui::TextDisabled("Undo history limit reached.");
                tooltip("Vertex-color history keeps up to 32 edits and 128 MiB. The oldest edits have been "
                        "discarded.");
            }
        }

        ImGui::Spacing();
        if (ImGui::Checkbox("Breakable", &document->breakableEnabled))
        {
            document->hasUnsavedChanges = true;
            projectDirty = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("Allow the model to break in San Andreas.");
        }
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Collision");
    ImGui::Separator();

    int mode = static_cast<int>(collisionMode);
    ImGui::RadioButton("Empty", &mode, static_cast<int>(CollisionMode::Empty));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::SetTooltip("Allow objects to pass through the model.");
    }

    ImGui::RadioButton("Box", &mode, static_cast<int>(CollisionMode::Box));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::SetTooltip("Collision is a simple box shape");
    }

    ImGui::RadioButton("Faces", &mode, static_cast<int>(CollisionMode::MeshFaces));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::SetTooltip("Collision is created from exact model geometry");
    }
    collisionMode = static_cast<CollisionMode>(mode);

    const bool selectedModelUsable = document != nullptr && document->loaded;

    if (!selectedModelUsable)
    {
        ImGui::BeginDisabled();
    }

    if (ImGui::Button("Attach Collision", ImVec2(-1.0f, 0.0f)))
    {
        AttachCollisionToSelected();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Attach collision");
    }

    const bool canDetachSelected =
        selectedModelUsable &&
        (document->model.hasNormalCollision || document->model.hasSampCollision || document->hasCollision ||
         document->collisionExportMode == CollisionExportMode::AttachOrReplace);

    if (!canDetachSelected)
    {
        ImGui::BeginDisabled();
    }

    if (ImGui::Button("Detach Collision", ImVec2(-1.0f, 0.0f)))
    {
        DetachCollisionFromSelected();
    }

    if (!canDetachSelected)
    {
        ImGui::EndDisabled();
    }

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Detach the current embedded collision");
    }

    if (dffGroupOpen)
    {
        if (ImGui::Button("Attach Collision to All", ImVec2(-1.0f, 0.0f)))
        {
            AttachCollisionToAll();
        }

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("Attach collision to all DFF files in the group");
        }

        if (ImGui::Button("Detach Collision from All", ImVec2(-1.0f, 0.0f)))
        {
            DetachCollisionFromAll();
        }

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("Detach the current embedded collision from all DFF files in the group");
        }
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Export");
    ImGui::Separator();

    if (ImGui::Button("Export DFF", ImVec2(-1.0f, 0.0f)))
    {
        ExportSelectedDff();
    }

    if (documents.size() <= 1)
    {
        ImGui::BeginDisabled();
    }

    if (ImGui::Button("Export DFF Group", ImVec2(-1.0f, 0.0f)))
    {
        ExportDffGroup();
    }

    if (documents.size() <= 1)
    {
        ImGui::EndDisabled();
    }

    if (ImGui::Button("Import COL Info", ImVec2(-1.0f, 0.0f)))
    {
        ImportColInfo();
    }

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
    {
        ImGui::SetTooltip("Match collision files to open models by name.");
    }

    if (!selectedModelUsable)
    {
        ImGui::EndDisabled();
    }

    if (document != nullptr && document->hasCollision)
    {
        if (document->importedCollisionFromLibrary)
        {
            ImGui::Text("Collision file: %s (%s)", document->importedCollisionName.c_str(),
                        document->importedCollisionFormat.c_str());
        }

        ImGui::Text("Collision points: %zu", document->collision.vertices.size());
        ImGui::Text("Collision faces: %zu", document->collision.faces.size());
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("TXD");
    ImGui::Separator();

    if (ImGui::Button("Preview / Edit TXD", ImVec2(-1.0f, 0.0f)))
    {
        textureEditorOpen = true;
    }

    if (txd.sourcePath.empty() && txd.textures.empty())
    {
        ImGui::TextDisabled("No TXD open.");
    }
    else if (txd.sourcePath.empty())
    {
        ImGui::TextUnformatted("Unsaved TXD");
    }
    else
    {
        ImGui::TextWrapped("%s", txd.sourcePath.filename().string().c_str());
    }

    struct ModelTextureReference
    {
        std::string displayName;
        std::string normalizedName;
    };

    std::vector<ModelTextureReference> modelTextureReferences;
    std::unordered_set<std::string> seenTextureReferences;

    for (const std::unique_ptr<ModelDocument>& openDocument : documents)
    {
        if (openDocument == nullptr || !openDocument->loaded)
        {
            continue;
        }

        for (const Geometry& geometry : openDocument->model.geometries)
        {
            for (const MaterialInfo& material : geometry.materials)
            {
                const std::string normalized = NormalizeTextureName(material.textureName);
                if (normalized.empty() || !seenTextureReferences.insert(normalized).second)
                {
                    continue;
                }

                ModelTextureReference reference{};
                reference.displayName = material.textureName.empty() ? normalized : material.textureName;
                reference.normalizedName = normalized;
                modelTextureReferences.push_back(std::move(reference));
            }
        }
    }

    if (modelTextureReferences.empty())
    {
        ImGui::TextDisabled("No TXD reference(s) found.");
    }
    else
    {
        std::size_t resolvedCount = 0;
        for (const ModelTextureReference& reference : modelTextureReferences)
        {
            const auto found =
                std::find_if(txd.textures.begin(), txd.textures.end(), [&](const TxdTextureInfo& texture) {
                    return texture.decodeError.empty() && !texture.mipLevels.empty() &&
                           NormalizeTextureName(texture.name) == reference.normalizedName;
                });
            if (found != txd.textures.end())
            {
                ++resolvedCount;
            }
        }

        ImGui::Text("Textures: %zu/%zu", resolvedCount, modelTextureReferences.size());

        ImGui::BeginChild("TextureList", ImVec2(0.0f, 180.0f), true);

        for (const ModelTextureReference& reference : modelTextureReferences)
        {
            const auto found =
                std::find_if(txd.textures.begin(), txd.textures.end(), [&](const TxdTextureInfo& texture) {
                    return NormalizeTextureName(texture.name) == reference.normalizedName;
                });

            if (found == txd.textures.end())
            {
                ImGui::Text("%s", reference.displayName.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("(missing)");

                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                {
                    ImGui::SetTooltip("Referenced by the DFF material but not found in the imported TXD.");
                }
                continue;
            }

            const TxdTextureInfo& texture = *found;
            bool materialAlpha = false;
            bool vertexAlpha = false;

            for (const std::unique_ptr<ModelDocument>& openDocument : documents)
            {
                if (openDocument == nullptr)
                {
                    continue;
                }

                for (const Geometry& geometry : openDocument->model.geometries)
                {
                    for (std::size_t materialIndex = 0; materialIndex < geometry.materials.size();
                         ++materialIndex)
                    {
                        const MaterialInfo& material = geometry.materials[materialIndex];
                        if (NormalizeTextureName(material.textureName) != reference.normalizedName)
                        {
                            continue;
                        }

                        materialAlpha = materialAlpha || material.color.a < 255;

                        for (const Triangle& triangle : geometry.triangles)
                        {
                            if (triangle.materialIndex != materialIndex)
                            {
                                continue;
                            }

                            const std::uint32_t indices[3] = {triangle.a, triangle.b, triangle.c};

                            for (const std::uint32_t index : indices)
                            {
                                if (index < geometry.colors.size() && geometry.colors[index].a < 255)
                                {
                                    vertexAlpha = true;
                                    break;
                                }
                            }

                            if (vertexAlpha)
                            {
                                break;
                            }
                        }
                    }
                }
            }

            ImGui::Text("%s", reference.displayName.c_str());
            ImGui::SameLine();

            if (!texture.decodeError.empty())
            {
                ImGui::TextDisabled("[broken]");
            }
            else if (texture.sampAlphaPreferred)
            {
                ImGui::TextDisabled("[texture alpha]");
            }
            else if (texture.sampPreviewUsesAlpha)
            {
                ImGui::TextDisabled("[texture alpha, large]");
            }
            else if (texture.sampAlphaExperimental)
            {
                ImGui::TextDisabled("[DXT5 alpha disabled]");
            }
            else if (texture.hasAlpha)
            {
                ImGui::TextDisabled("[texture alpha disabled]");
            }
            else if (materialAlpha && vertexAlpha)
            {
                ImGui::TextDisabled("[material + vertex alpha]");
            }
            else if (materialAlpha)
            {
                ImGui::TextDisabled("[material alpha]");
            }
            else if (vertexAlpha)
            {
                ImGui::TextDisabled("[vertex alpha]");
            }
            else
            {
                ImGui::TextDisabled("[opaque]");
            }

            if (ImGui::IsItemHovered())
            {
                if (texture.decodeError.empty())
                {
                    std::string alphaSources;
                    if (texture.hasAlpha)
                    {
                        alphaSources += "Texture pixels contain alpha.";
                    }
                    if (materialAlpha)
                    {
                        if (!alphaSources.empty())
                        {
                            alphaSources += "\n";
                        }
                        alphaSources += "A model material using this texture is semi-transparent.";
                    }
                    if (vertexAlpha)
                    {
                        if (!alphaSources.empty())
                        {
                            alphaSources += "\n";
                        }
                        alphaSources += "Model vertices using this texture contain alpha.";
                    }
                    if (alphaSources.empty())
                    {
                        alphaSources = "No transparency was found in the texture or loaded model.";
                    }

                    ImGui::SetTooltip("%ux%u, %u-bit, %u mipmaps, platform %u\n%s\n%s", texture.width,
                                      texture.height, texture.depth, texture.mipmapCount, texture.platformId,
                                      alphaSources.c_str(), texture.sampCompatibility.c_str());
                }
                else
                {
                    ImGui::SetTooltip("%s\n%s", texture.decodeError.c_str(),
                                      texture.sampCompatibility.c_str());
                }
            }
        }

        ImGui::EndChild();
    }

    DrawSelectedExportCollisionSafety();
    if (selectedExportCollisionContinuePending)
    {
        selectedExportCollisionContinuePending = false;
        ContinueSelectedExportAfterCollisionSafety();
    }
    DrawSelectedExportTextureSafety();
    DrawGroupExportCollisionSafety();
    if (groupExportCollisionContinuePending)
    {
        groupExportCollisionContinuePending = false;
        ContinueGroupExportAfterCollisionSafety();
    }
    DrawGroupExportTextureSafety();
    if (groupExportContinuePending)
    {
        groupExportContinuePending = false;
        ContinueGroupExportAfterTextureSafety();
    }
    DrawGroupExportVertexColorSafety();
    DrawExportNameShorteningReport();
}

void Application::DrawStatusBar()
{
    ImGui::Separator();
    ImGui::TextUnformatted(statusText.c_str());
}

void Application::DrawViewport()
{
    const ImVec2 available = ImGui::GetContentRegionAvail();

    ImGui::InvisibleButton("ModelViewport", available,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);

    viewportHovered = ImGui::IsItemHovered();

    const ImVec2 viewportMinimum = ImGui::GetItemRectMin();
    const ImVec2 viewportMaximum = ImGui::GetItemRectMax();
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    const ImVec2 framebufferScale = ImGui::GetIO().DisplayFramebufferScale;

    const int framebufferWidth = static_cast<int>(ImGui::GetIO().DisplaySize.x * framebufferScale.x);
    const int framebufferHeight = static_cast<int>(ImGui::GetIO().DisplaySize.y * framebufferScale.y);

    const int rawX = static_cast<int>((viewportMinimum.x - mainViewport->Pos.x) * framebufferScale.x);

    const int rawYTop = static_cast<int>((viewportMinimum.y - mainViewport->Pos.y) * framebufferScale.y);

    const int rawWidth = static_cast<int>((viewportMaximum.x - viewportMinimum.x) * framebufferScale.x);

    const int rawHeight = static_cast<int>((viewportMaximum.y - viewportMinimum.y) * framebufferScale.y);

#ifdef ODFF_DX9
    const int rawY = rawYTop;
#else
    const int rawY = framebufferHeight - rawYTop - rawHeight;
#endif

    viewportPixelX = std::clamp(rawX, 0, framebufferWidth);
    viewportPixelY = std::clamp(rawY, 0, framebufferHeight);
    viewportPixelWidth = std::clamp(rawWidth, 0, std::max(framebufferWidth - viewportPixelX, 0));

    viewportPixelHeight = std::clamp(rawHeight, 0, std::max(framebufferHeight - viewportPixelY, 0));

    if (viewportHovered && !ImGui::GetIO().WantTextInput && !ImGui::GetIO().KeyCtrl &&
        ImGui::IsKeyPressed(ImGuiKey_N, false))
    {
        if (auto* current = SelectedDocument(); current && current->loaded && !current->model.standaloneCol3)
        {
            vertexEditor.Bind(*current);
            vertexEditor.EndStroke(*current);
            current->showNightVertexColors = Scene::NightWeight(*current, effectPreview) < 0.5f;
            current->vertexPaintNight = current->showNightVertexColors;
            if (effectPreview.useGameTime)
            {
                effectPreview.hour = current->showNightVertexColors ? 0.f : 12.f;
            }
            projectDirty = true;
        }
    }
    if (viewportHovered && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Tab, false))
    {
        if (auto* current = SelectedDocument(); current && current->loaded)
        {
            ToggleVertices(*current);
        }
    }
    MoveLight(viewportMinimum, viewportMaximum);
    HandleViewportInput();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddCallback(
        [](const ImDrawList*, const ImDrawCmd* command) {
            auto* application = static_cast<Application*>(command->UserCallbackData);

            const int x = application->viewportPixelX;
            const int y = application->viewportPixelY;
            const int width = application->viewportPixelWidth;
            const int height = application->viewportPixelHeight;

            if (width <= 0 || height <= 0)
            {
                return;
            }

            ModelDocument* document = application->SelectedDocument();
#ifndef ODFF_DX9
            glPushAttrib(GL_ALL_ATTRIB_BITS);
            glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);

            GLint previousMatrixMode = GL_MODELVIEW;
            glGetIntegerv(GL_MATRIX_MODE, &previousMatrixMode);

            glMatrixMode(GL_PROJECTION);
            glPushMatrix();

            glMatrixMode(GL_MODELVIEW);
            glPushMatrix();

            glEnable(GL_SCISSOR_TEST);
            glScissor(x, y, width, height);

            glClearColor(0.055f, 0.055f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

#endif
            auto& move = application->vertexEditor.move;
            if (document && application->poseOpen && application->posePreview &&
                application->poseTarget == document && !move.enabled && !document->vertexPaintMode)
                document = &application->posed;
            if (document && move.Active())
                move.Preview(*document, true);
            application->renderer.Render(document, application->camera, x, y, width, height,
                                         application->viewMode, application->showCollision,
                                         application->showEffects2D, application->showGrid,
                                         application->txd.textures.empty() ? nullptr : &application->txd,
                                         application->effectPreview, application->backfaceCulling);
            if (document && move.Active())
                move.Preview(*document, false);

#ifndef ODFF_DX9
            glMatrixMode(GL_MODELVIEW);
            glPopMatrix();

            glMatrixMode(GL_PROJECTION);
            glPopMatrix();

            glMatrixMode(previousMatrixMode);
            glPopClientAttrib();
            glPopAttrib();
#endif
        },
        this);
#ifdef ODFF_DX9
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
#endif

    DrawLightMarker(viewportMinimum.x, viewportMinimum.y, viewportMaximum.x, viewportMaximum.y);
    DrawVertexPaintOverlay(viewportMinimum.x, viewportMinimum.y, viewportMaximum.x, viewportMaximum.y);

    DrawCollisionOverlay(viewportMinimum.x, viewportMinimum.y, viewportMaximum.x, viewportMaximum.y);

    DrawViewGizmo(viewportMinimum.x, viewportMinimum.y, viewportMaximum.x, viewportMaximum.y);

    DrawViewWheel(viewportMinimum.x, viewportMinimum.y, viewportMaximum.x, viewportMaximum.y);
}

void Application::ToggleVertices(ModelDocument& document)
{
    posePreview = posePlaying = false;
    vertexEditor.Bind(document);
    vertexEditor.EndStroke(document);
    vertexEditor.move.Cancel();
    vertexEditor.move.enabled = !vertexEditor.move.enabled;
    vertexEditor.dragging = false;
    vertexEditor.activeGeometry = -1;
    vertexEditor.tool = VertexEditTool::Select;
    document.vertexPaintMode = false;
}

void Application::DrawVertexPaintOverlay(float left, float top, float right, float bottom)
{
    ModelDocument* document = SelectedDocument();
    if (document)
    {
        vertexEditor.Bind(*document);
    }
    auto& move = vertexEditor.move;
    if (document == nullptr || (!document->vertexPaintMode && !move.enabled) || right - left <= 1.0f ||
        bottom - top <= 1.0f)
    {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    const float width = right - left;
    const float height = bottom - top;
    const float aspect = width / height;
    constexpr float tangentHalfFieldOfView = 0.52056705055f;
    const Vec3 eye = camera.Position();
    const Vec3 forward = camera.Forward();
    const Vec3 cameraRight = camera.Right();
    const Vec3 cameraUp = camera.Up();
    const float sceneRadius =
        document->model.bounds.valid ? std::max(document->model.bounds.Radius(), 0.01f) : 10.0f;
    const float nearPlane = std::max({0.001f, camera.distance * 0.001f, sceneRadius * 0.0005f});
    const float farPlane =
        std::max({nearPlane + 1.0f, camera.distance + sceneRadius * 8.0f, nearPlane * 1000.0f});
    const Vec2 mouse{io.MousePos.x - left, io.MousePos.y - top};
    const bool moving = move.Active();
    if (moving)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(1) || io.AppFocusLost)
        {
            move.Cancel();
        }
        else
        {
            if (ImGui::IsKeyPressed(ImGuiKey_X, false))
            {
                move.axis = move.axis == 1 ? 0 : 1;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Y, false))
            {
                move.axis = move.axis == 2 ? 0 : 2;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
            {
                move.axis = move.axis == 3 ? 0 : 3;
            }
            const float scale = 2 * move.depth * tangentHalfFieldOfView / height;
            const float dx = mouse.x - move.origin.x, dy = move.origin.y - mouse.y;
            Vec3 delta = (cameraRight * dx + cameraUp * dy) * scale;
            if (move.axis)
            {
                const Vec3 axis{float(move.axis == 1), float(move.axis == 2), float(move.axis == 3)};
                const float u = Dot(axis, cameraRight), v = Dot(axis, cameraUp);
                const float length = u * u + v * v;
                delta = axis * (scale * (length < 0.01f ? dy : (dx * u + dy * v) / length));
            }
            move.Translate(delta);
            if ((move.grab ? ImGui::IsMouseClicked(0) : !ImGui::IsMouseDown(0)) ||
                ImGui::IsKeyPressed(ImGuiKey_Enter))
            {
                projectDirty |= move.Commit(*document);
            }
        }
    }
    move.Preview(*document, true);
    VertexOcclusionGrid occlusion(width, height);

    struct ProjectedVertex
    {
        VertexReference reference;
        VertexScreenPoint screen;
        bool visible = false;
        std::size_t instance = 0;
    };
    std::vector<Mat4> transforms;
    std::vector<ProjectedVertex> projected;
    auto project = [&](const Vec3& point) {
        return VertexScreenPoint{
            (point.x / (point.z * tangentHalfFieldOfView * aspect) + 1.0f) * width * 0.5f,
            (1.0f - point.y / (point.z * tangentHalfFieldOfView)) * height * 0.5f, point.z};
    };
    auto collectGeometry = [&](std::size_t geometryIndex, const Mat4& transform) {
        transforms.push_back(transform);
        const Geometry& geometry = document->model.geometries[geometryIndex];
        std::vector<Vec3> viewVertices;
        viewVertices.reserve(geometry.vertices.size());
        for (std::size_t index = 0; index < geometry.vertices.size(); ++index)
        {
            const Vec3 relative = TransformPoint(transform, geometry.vertices[index]) - eye;
            const Vec3 view{Dot(relative, cameraRight), Dot(relative, cameraUp), Dot(relative, forward)};
            viewVertices.push_back(view);
            if (!vertexEditor.InActiveGeometry(geometryIndex) || view.z < nearPlane || view.z > farPlane ||
                !std::isfinite(view.x) || !std::isfinite(view.y) || !std::isfinite(view.z))
            {
                continue;
            }
            const VertexScreenPoint point = project(view);
            if (point.x >= 0.0f && point.x <= width && point.y >= 0.0f && point.y <= height)
            {
                projected.push_back({{geometryIndex, index}, point, false, transforms.size() - 1});
            }
        }
        if (document->vertexPaintThrough)
        {
            return;
        }
        for (const Triangle& triangle : geometry.triangles)
        {
            if (triangle.a >= viewVertices.size() || triangle.b >= viewVertices.size() ||
                triangle.c >= viewVertices.size())
            {
                continue;
            }
            const Vec3 original[3] = {viewVertices[triangle.a], viewVertices[triangle.b],
                                      viewVertices[triangle.c]};
            Vec3 clipped[4];
            std::size_t count = 0;
            Vec3 previous = original[2];
            bool previousInside = previous.z >= nearPlane;
            for (const Vec3& current : original)
            {
                const bool currentInside = current.z >= nearPlane;
                if (currentInside != previousInside)
                {
                    const float amount = (nearPlane - previous.z) / (current.z - previous.z);
                    clipped[count++] = previous + (current - previous) * amount;
                }
                if (currentInside)
                {
                    clipped[count++] = current;
                }
                previous = current;
                previousInside = currentInside;
            }
            for (std::size_t index = 1; index + 1 < count; ++index)
            {
                occlusion.AddTriangle(project(clipped[0]), project(clipped[index]),
                                      project(clipped[index + 1]));
            }
        }
    };

    Scene::ForEachGeometry(document->model, [&](const Geometry& geometry, const Mat4& transform, bool flash) {
        if (Scene::ShowGeometry(geometry, flash, viewMode, &txd))
        {
            collectGeometry(static_cast<std::size_t>(&geometry - document->model.geometries.data()),
                            transform);
        }
    });
    move.Preview(*document, false);
    for (ProjectedVertex& vertex : projected)
    {
        vertex.visible = document->vertexPaintThrough ||
                         occlusion.IsVisible(
                             vertex.screen, std::max(sceneRadius * 0.00001f, vertex.screen.depth * 0.00001f));
    }

    const bool overGizmo = width >= 180.0f && height >= 150.0f && mouse.x >= width - 148.0f &&
                           mouse.x <= width - 10.0f && mouse.y >= 10.0f && mouse.y <= 126.0f;
    const bool mouseInside =
        mouse.x >= 0.0f && mouse.x <= width && mouse.y >= 0.0f && mouse.y <= height && !overGizmo;
    const bool canInteract = !moving && viewportHovered && mouseInside && !viewWheelOpen && !io.WantTextInput;
    if (canInteract && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const bool control = io.KeyCtrl || io.KeySuper;
        if (control && ImGui::IsKeyPressed(ImGuiKey_Z, false))
        {
            projectDirty |= move.enabled
                                ? move.History(*document, io.KeyShift)
                                : (io.KeyShift ? vertexEditor.Redo(*document) : vertexEditor.Undo(*document));
        }
        else if (control && ImGui::IsKeyPressed(ImGuiKey_Y, false))
        {
            projectDirty |= move.enabled ? move.History(*document, true) : vertexEditor.Redo(*document);
        }
        else if (!control)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_A, false))
            {
                vertexEditor.SelectAll(!io.KeyAlt);
            }
            if (!io.KeyAlt)
            {
                if (!move.enabled && ImGui::IsKeyPressed(ImGuiKey_P, false))
                {
                    vertexEditor.tool = VertexEditTool::Paint;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_V, false))
                {
                    vertexEditor.tool = VertexEditTool::Select;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_B, false))
                {
                    vertexEditor.tool = VertexEditTool::Box;
                }
                if (!move.enabled && ImGui::IsKeyPressed(ImGuiKey_I, false))
                {
                    vertexEditor.tool = VertexEditTool::Sample;
                }
            }
        }
    }
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        vertexEditor.EndStroke(*document);
        vertexEditor.dragging = false;
        if (vertexEditor.tool == VertexEditTool::Sample)
        {
            vertexEditor.tool = VertexEditTool::Paint;
        }
    }

    std::size_t nearest = projected.size();
    float nearestDistance = 100.0f;
    float nearestDepth = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < projected.size(); ++index)
    {
        const ProjectedVertex& vertex = projected[index];
        if (!vertex.visible)
        {
            continue;
        }
        const float dx = vertex.screen.x - mouse.x;
        const float dy = vertex.screen.y - mouse.y;
        const float distance = dx * dx + dy * dy;
        if (distance < nearestDistance ||
            (std::abs(distance - nearestDistance) < 0.01f && vertex.screen.depth < nearestDepth))
        {
            nearest = index;
            nearestDistance = distance;
            nearestDepth = vertex.screen.depth;
        }
    }

    auto beginMove = [&](const ProjectedVertex& point, bool grab) {
        if (!move.Begin(*document, vertexEditor, mouse, point.screen.depth, grab, point.reference.geometry,
                        transforms[point.instance]))
        {
            SetStatus("These vertices cannot be moved.");
        }
    };
    if (move.enabled && canInteract && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_G, false))
    {
        for (const auto& point : projected)
        {
            if (vertexEditor.IsSelected(point.reference))
            {
                beginMove(point, true);
                break;
            }
        }
    }
    if (canInteract && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        vertexEditor.selectionOperation = io.KeyCtrl ? -1 : (io.KeyShift ? 1 : 0);
        vertexEditor.dragStart = mouse;
        vertexEditor.previousBrush = mouse;
        if (vertexEditor.tool == VertexEditTool::Paint)
        {
            vertexEditor.BeginStroke(*document);
            vertexEditor.dragging = true;
        }
        else if (vertexEditor.tool == VertexEditTool::Box)
        {
            vertexEditor.dragging = true;
        }
        else if (vertexEditor.tool == VertexEditTool::Select)
        {
            if (vertexEditor.selectionOperation == 0 &&
                (!move.enabled || nearest == projected.size() ||
                 !vertexEditor.IsSelected(projected[nearest].reference)))
            {
                vertexEditor.SelectAll(false);
            }
            if (nearest < projected.size())
            {
                vertexEditor.Select(projected[nearest].reference, vertexEditor.selectionOperation >= 0);
                if (move.enabled && !io.KeyCtrl && !io.KeyShift)
                {
                    beginMove(projected[nearest], false);
                }
            }
        }
        else if (nearest < projected.size())
        {
            Color4 sampled;
            if (VertexEditorState::ReadColor(*document, projected[nearest].reference,
                                             document->vertexPaintNight, sampled))
            {
                Color4& color = document->vertexPaintNight ? document->nightVertexPaintColor
                                                           : document->dayVertexPaintColor;
                color = sampled;
                projectDirty = true;
                vertexEditor.tool = VertexEditTool::Paint;
            }
            else
            {
                SetStatus(document->vertexPaintNight ? "This vertex has no night color to sample."
                                                     : "This vertex has no day color to sample.");
            }
        }
    }

    if (vertexEditor.dragging && vertexEditor.tool == VertexEditTool::Paint &&
        ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        if (mouseInside && !viewWheelOpen && !io.KeyAlt)
        {
            const Vec2 start = vertexEditor.previousBrush;
            const float segmentX = mouse.x - start.x;
            const float segmentY = mouse.y - start.y;
            const float segmentLengthSquared = segmentX * segmentX + segmentY * segmentY;
            std::vector<VertexBrushHit> hits;
            for (const ProjectedVertex& vertex : projected)
            {
                if (!vertex.visible)
                {
                    continue;
                }
                const float along = segmentLengthSquared > 0.0001f
                                        ? std::clamp(((vertex.screen.x - start.x) * segmentX +
                                                      (vertex.screen.y - start.y) * segmentY) /
                                                         segmentLengthSquared,
                                                     0.0f, 1.0f)
                                        : 0.0f;
                const float dx = vertex.screen.x - (start.x + along * segmentX);
                const float dy = vertex.screen.y - (start.y + along * segmentY);
                const float weight = VertexEditorState::BrushWeight(
                    std::sqrt(dx * dx + dy * dy), document->vertexPaintBrushRadius, vertexEditor.hardness,
                    vertexEditor.strength);
                if (weight > 0.0f)
                {
                    hits.push_back({vertex.reference, weight});
                }
            }
            const Color4 color =
                document->vertexPaintNight ? document->nightVertexPaintColor : document->dayVertexPaintColor;
            projectDirty |= vertexEditor.ApplyBrush(*document, hits, document->vertexPaintNight, color);
        }
        vertexEditor.previousBrush = mouse;
    }

    if (vertexEditor.dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (vertexEditor.tool == VertexEditTool::Box)
        {
            if (vertexEditor.selectionOperation == 0)
            {
                vertexEditor.SelectAll(false);
            }
            const float minimumX = std::min(vertexEditor.dragStart.x, mouse.x);
            const float maximumX = std::max(vertexEditor.dragStart.x, mouse.x);
            const float minimumY = std::min(vertexEditor.dragStart.y, mouse.y);
            const float maximumY = std::max(vertexEditor.dragStart.y, mouse.y);
            for (const ProjectedVertex& vertex : projected)
            {
                if (vertex.visible && vertex.screen.x >= minimumX && vertex.screen.x <= maximumX &&
                    vertex.screen.y >= minimumY && vertex.screen.y <= maximumY)
                {
                    vertexEditor.Select(vertex.reference, vertexEditor.selectionOperation >= 0);
                }
            }
        }
        if (move.enabled)
        {
            vertexEditor.tool = VertexEditTool::Select;
        }
        vertexEditor.EndStroke(*document);
        vertexEditor.dragging = false;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(left, top), ImVec2(right, bottom), true);
    for (std::size_t index = 0; index < projected.size(); ++index)
    {
        const ProjectedVertex& vertex = projected[index];
        if (!vertex.visible)
        {
            continue;
        }
        const bool selected = vertexEditor.IsSelected(vertex.reference);
        const bool hovered = canInteract && nearest == index && vertexEditor.tool != VertexEditTool::Paint;
        const ImU32 color = hovered    ? IM_COL32(255, 245, 175, 255)
                            : selected ? IM_COL32(255, 160, 50, 255)
                                       : IM_COL32(215, 220, 230, 150);
        const ImVec2 position(left + vertex.screen.x, top + vertex.screen.y);
        if (selected || hovered)
        {
            drawList->AddCircleFilled(position, 4.2f, IM_COL32(15, 18, 24, 220), 12);
        }
        drawList->AddCircleFilled(position, selected || hovered ? 3.0f : 1.8f, color, 10);
    }
    if (vertexEditor.dragging && vertexEditor.tool == VertexEditTool::Box)
    {
        const ImVec2 minimum(left + std::min(vertexEditor.dragStart.x, mouse.x),
                             top + std::min(vertexEditor.dragStart.y, mouse.y));
        const ImVec2 maximum(left + std::max(vertexEditor.dragStart.x, mouse.x),
                             top + std::max(vertexEditor.dragStart.y, mouse.y));
        drawList->AddRectFilled(minimum, maximum, IM_COL32(255, 160, 50, 30));
        drawList->AddRect(minimum, maximum, IM_COL32(255, 180, 70, 230));
    }
    else if (canInteract && !io.KeyAlt && vertexEditor.tool == VertexEditTool::Paint)
    {
        drawList->AddCircle(io.MousePos, document->vertexPaintBrushRadius, IM_COL32(255, 255, 255, 220), 48,
                            1.4f);
        if (vertexEditor.hardness < 0.98f)
        {
            drawList->AddCircle(io.MousePos, document->vertexPaintBrushRadius * vertexEditor.hardness,
                                IM_COL32(255, 255, 255, 75), 40);
        }
    }
    else if (canInteract && vertexEditor.tool == VertexEditTool::Sample)
    {
        drawList->AddCircle(io.MousePos, 8.0f, IM_COL32(255, 245, 175, 230), 24, 1.5f);
        drawList->AddLine(ImVec2(io.MousePos.x - 11.0f, io.MousePos.y),
                          ImVec2(io.MousePos.x + 11.0f, io.MousePos.y), IM_COL32(255, 245, 175, 230));
        drawList->AddLine(ImVec2(io.MousePos.x, io.MousePos.y - 11.0f),
                          ImVec2(io.MousePos.x, io.MousePos.y + 11.0f), IM_COL32(255, 245, 175, 230));
    }
    drawList->PopClipRect();
}

void Application::DrawViewGizmo(float left, float top, float right, float bottom)
{
    if (right - left < 180.0f || bottom - top < 150.0f)
    {
        return;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float panelWidth = 138.0f;
    const ImVec2 panelMin(right - panelWidth - 10.0f, top + 10.0f);

    const ImVec2 center(panelMin.x + panelWidth * 0.5f, panelMin.y + 58.0f);
    const float axisLength = 36.0f;
    const Vec3 viewRight = camera.Right();
    const Vec3 viewUp = camera.Up();

    struct AxisHandle
    {
        const char* id;
        const char* label;
        Vec3 axis;
        ImU32 color;
    };

    const AxisHandle axes[3] = {{"##gizmo-x", "X", {1.0f, 0.0f, 0.0f}, IM_COL32(235, 75, 75, 255)},
                                {"##gizmo-y", "Y", {0.0f, 1.0f, 0.0f}, IM_COL32(85, 220, 105, 255)},
                                {"##gizmo-z", "Z", {0.0f, 0.0f, 1.0f}, IM_COL32(90, 145, 245, 255)}};

    for (int index = 0; index < 3; ++index)
    {
        const AxisHandle& handle = axes[index];
        float screenX = Dot(handle.axis, viewRight);
        float screenY = -Dot(handle.axis, viewUp);
        const float length = std::sqrt(screenX * screenX + screenY * screenY);
        if (length < 0.08f)
        {
            screenX = index == 0 ? 1.0f : 0.3f;
            screenY = index == 2 ? -1.0f : 0.3f;
        }
        else
        {
            screenX /= length;
            screenY /= length;
        }

        const ImVec2 endPoint(center.x + screenX * axisLength, center.y + screenY * axisLength);

        drawList->AddLine(center, endPoint, handle.color, 2.2f);
        drawList->AddCircleFilled(endPoint, 7.0f, handle.color, 16);
        drawList->AddText(ImVec2(endPoint.x - 3.5f, endPoint.y - 7.0f), IM_COL32(245, 245, 245, 255),
                          handle.label);

        ImGui::SetCursorScreenPos(ImVec2(endPoint.x - 10.0f, endPoint.y - 10.0f));
        ImGui::InvisibleButton(handle.id, ImVec2(20.0f, 20.0f),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);

        if (ImGui::IsItemActive())
        {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            const float signedDrag = delta.x * screenX + delta.y * screenY;

            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                if (index == 0)
                {
                    camera.pitch += signedDrag * 0.55f;
                }
                else if (index == 1)
                {
                    camera.roll += signedDrag * 0.55f;
                }
                else
                {
                    camera.yaw += signedDrag * 0.55f;
                }
            }
            else if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
            {
                const float slideScale = std::max(camera.distance * 0.0025f, 0.0005f);
                camera.target += handle.axis * (signedDrag * slideScale);
            }
        }
    }

    drawList->AddCircleFilled(center, 4.0f, IM_COL32(215, 218, 224, 255), 12);
}

void Application::DrawCollisionOverlay(float left, float top, float right, float bottom)
{
    const ModelDocument* document = SelectedDocument();

    if (!showCollision || document == nullptr || !document->hasCollision ||
        document->collision.mode == CollisionMode::Empty || right - left <= 1.0f || bottom - top <= 1.0f)
    {
        return;
    }

    const CollisionData& collision = document->collision;

    if (collision.vertices.empty())
    {
        return;
    }

    std::unordered_set<CollisionOverlayEdge, CollisionOverlayEdgeHash> edges;

    if (collision.mode == CollisionMode::Box && collision.vertices.size() >= 8)
    {
        const std::uint32_t boxEdges[][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                             {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};

        for (const auto& edge : boxEdges)
        {
            edges.insert(MakeCollisionOverlayEdge(edge[0], edge[1]));
        }
    }
    else
    {
        edges.reserve(collision.faces.size() * 3);

        for (const CollisionFace& face : collision.faces)
        {
            if (face.a >= collision.vertices.size() || face.b >= collision.vertices.size() ||
                face.c >= collision.vertices.size())
            {
                continue;
            }

            edges.insert(MakeCollisionOverlayEdge(face.a, face.b));

            edges.insert(MakeCollisionOverlayEdge(face.b, face.c));

            edges.insert(MakeCollisionOverlayEdge(face.c, face.a));
        }
    }

    if (edges.empty())
    {
        return;
    }

    const Vec3 eye = camera.Position();
    const Vec3 cameraForward = camera.Forward();
    const Vec3 cameraRight = camera.Right();
    const Vec3 cameraUp = camera.Up();

    const float viewportWidth = right - left;
    const float viewportHeight = bottom - top;
    const float aspect = viewportWidth / viewportHeight;

    constexpr float fieldOfViewDegrees = 55.0f;
    constexpr float pi = 3.14159265358979323846f;

    const float tangentHalfFieldOfView = std::tan(fieldOfViewDegrees * pi / 360.0f);

    float sceneRadius = 1.0f;

    if (document->model.bounds.valid)
    {
        sceneRadius = std::max(document->model.bounds.Radius(), 0.01f);
    }

    const float nearPlane = std::max({0.001f, camera.distance * 0.001f, sceneRadius * 0.0005f});

    auto toViewPoint = [&](const Vec3& point) {
        const Vec3 relative = point - eye;

        return CollisionViewPoint{Dot(relative, cameraRight), Dot(relative, cameraUp),
                                  Dot(relative, cameraForward)};
    };

    auto project = [&](const CollisionViewPoint& point) {
        const float normalizedX = point.x / (point.depth * tangentHalfFieldOfView * aspect);

        const float normalizedY = point.y / (point.depth * tangentHalfFieldOfView);

        return ImVec2(left + (normalizedX + 1.0f) * viewportWidth * 0.5f,
                      top + (1.0f - normalizedY) * viewportHeight * 0.5f);
    };

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(left, top), ImVec2(right, bottom), true);

    const ImU32 collisionColor = IM_COL32(220, 30, 48, 255);

    for (const CollisionOverlayEdge& edge : edges)
    {
        if (edge.first >= collision.vertices.size() || edge.second >= collision.vertices.size())
        {
            continue;
        }

        const Vec3& worldFirst = collision.vertices[edge.first];

        const Vec3& worldSecond = collision.vertices[edge.second];

        if (!IsFiniteCollisionPoint(worldFirst) || !IsFiniteCollisionPoint(worldSecond))
        {
            continue;
        }

        CollisionViewPoint viewFirst = toViewPoint(worldFirst);

        CollisionViewPoint viewSecond = toViewPoint(worldSecond);

        if (viewFirst.depth < nearPlane && viewSecond.depth < nearPlane)
        {
            continue;
        }

        if (viewFirst.depth < nearPlane || viewSecond.depth < nearPlane)
        {
            CollisionViewPoint* behind = viewFirst.depth < nearPlane ? &viewFirst : &viewSecond;

            const CollisionViewPoint* inFront = viewFirst.depth < nearPlane ? &viewSecond : &viewFirst;

            const float denominator = inFront->depth - behind->depth;

            if (std::abs(denominator) <= 0.000001f)
            {
                continue;
            }

            const float amount = (nearPlane - behind->depth) / denominator;

            behind->x += (inFront->x - behind->x) * amount;

            behind->y += (inFront->y - behind->y) * amount;

            behind->depth = nearPlane;
        }

        ImVec2 screenFirst = project(viewFirst);
        ImVec2 screenSecond = project(viewSecond);

        if (!std::isfinite(screenFirst.x) || !std::isfinite(screenFirst.y) ||
            !std::isfinite(screenSecond.x) || !std::isfinite(screenSecond.y))
        {
            continue;
        }

        if (!ClipLineToRectangle(left, top, right, bottom, screenFirst, screenSecond))
        {
            continue;
        }

        drawList->AddLine(screenFirst, screenSecond, collisionColor, 1.25f);
    }

    drawList->PopClipRect();
}

void Application::DrawViewWheel(float left, float top, float right, float bottom)
{
    if (!viewWheelOpen)
    {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    if (drawList == nullptr)
    {
        return;
    }

    const ImVec2 center(viewWheelCenterX, viewWheelCenterY);
    const float radius = 74.0f;
    const float labelRadius = 52.0f;

    const float clampedX = std::clamp(center.x, left + radius + 4.0f, right - radius - 4.0f);
    const float clampedY = std::clamp(center.y, top + radius + 4.0f, bottom - radius - 4.0f);
    const ImVec2 wheelCenter(clampedX, clampedY);
    viewWheelCenterX = clampedX;
    viewWheelCenterY = clampedY;

    const float dx = io.MousePos.x - wheelCenter.x;
    const float dy = io.MousePos.y - wheelCenter.y;

    int selection = -1;
    if (std::abs(dx) > 10.0f || std::abs(dy) > 10.0f)
    {
        if (std::abs(dx) > std::abs(dy))
        {
            selection = dx < 0.0f ? 0 : 1; // left/right
        }
        else
        {
            selection = dy < 0.0f ? 3 : 2; // top/bottom
        }
    }

    const ImU32 ring = IM_COL32(210, 215, 230, 220);
    const ImU32 fill = IM_COL32(18, 21, 29, 180);
    const ImU32 active = IM_COL32(70, 125, 205, 230);
    const ImU32 textColor = IM_COL32(245, 245, 250, 255);

    drawList->PushClipRect(ImVec2(left, top), ImVec2(right, bottom), true);
    drawList->AddCircleFilled(wheelCenter, radius, fill, 48);
    drawList->AddCircle(wheelCenter, radius, ring, 48, 1.5f);
    drawList->AddCircle(wheelCenter, 18.0f, IM_COL32(135, 140, 155, 180), 32, 1.0f);

    auto label = [&](int id, const char* name, ImVec2 pos) {
        const ImVec2 size = ImGui::CalcTextSize(name);
        const ImVec2 min(pos.x - size.x * 0.5f - 7.0f, pos.y - size.y * 0.5f - 4.0f);
        const ImVec2 max(pos.x + size.x * 0.5f + 7.0f, pos.y + size.y * 0.5f + 4.0f);
        if (selection == id)
        {
            drawList->AddRectFilled(min, max, active, 4.0f);
        }
        drawList->AddText(ImVec2(pos.x - size.x * 0.5f, pos.y - size.y * 0.5f), textColor, name);
    };

    label(0, "Wireframe", ImVec2(wheelCenter.x - labelRadius, wheelCenter.y));
    label(1, "Solid", ImVec2(wheelCenter.x + labelRadius, wheelCenter.y));
    label(2, "Material", ImVec2(wheelCenter.x, wheelCenter.y + labelRadius));
    label(3, "Render", ImVec2(wheelCenter.x, wheelCenter.y - labelRadius));
    drawList->PopClipRect();

    if (ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        viewWheelOpen = false;
        return;
    }

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && selection >= 0)
    {
        switch (selection)
        {
        case 0:
            viewMode = ViewMode::Wireframe;
            break;
        case 1:
            viewMode = ViewMode::Solid;
            break;
        case 2:
            viewMode = ViewMode::Material;
            break;
        case 3:
        default:
            viewMode = ViewMode::Render;
            break;
        }

        wireframe = viewMode == ViewMode::Wireframe;
        autoSolidForMissingTextures = false;
        viewWheelOpen = false;
    }
}

void Application::HandleViewportInput()
{
    if (lightDragging)
    {
        pendingScroll = 0;
        firstCursorSample = true;
        return;
    }
    if (!viewportHovered)
    {
        firstCursorSample = true;
        return;
    }

    ImGuiIO& io = ImGui::GetIO();

    if (vertexEditor.move.Active())
    {
        pendingScroll = 0;
        firstCursorSample = true;
        return;
    }
    if (pendingScroll != 0.0f)
    {
        camera.Zoom(pendingScroll);
        pendingScroll = 0.0f;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_F))
    {
        const ModelDocument* document = SelectedDocument();
        if (document != nullptr)
        {
            camera.Frame(document->model.bounds);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Z) && !io.WantTextInput && !io.KeyCtrl && !io.KeySuper && !io.KeyAlt)
    {
        viewWheelOpen = true;
        viewWheelCenterX = io.MousePos.x;
        viewWheelCenterY = io.MousePos.y;
    }

    double cursorX = 0.0;
    double cursorY = 0.0;
#ifdef ODFF_DX9
    POINT cursor{};
    ::GetCursorPos(&cursor);
    ScreenToClient(window, &cursor);
    cursorX = cursor.x;
    cursorY = cursor.y;
#else
    glfwGetCursorPos(window, &cursorX, &cursorY);
#endif

    if (firstCursorSample)
    {
        lastCursorX = cursorX;
        lastCursorY = cursorY;
        firstCursorSample = false;
    }

    const float deltaX = static_cast<float>(cursorX - lastCursorX);
    const float deltaY = static_cast<float>(cursorY - lastCursorY);

    const ModelDocument* activeDocument = SelectedDocument();
    const bool vertexPainting =
        activeDocument != nullptr && (activeDocument->vertexPaintMode || vertexEditor.move.enabled);

    if (io.MouseDown[0] && (!vertexPainting || io.KeyAlt) && !viewWheelOpen)
    {
        camera.Orbit(deltaX, deltaY);
    }

    if (io.MouseDown[2])
    {
        camera.Pan(deltaX, deltaY);
    }

    lastCursorX = cursorX;
    lastCursorY = cursorY;
}

bool Application::LoadDffPaths(const std::vector<std::filesystem::path>& paths, bool replace)
{
    if (paths.empty())
    {
        return false;
    }

    auto pathKey = [](const std::filesystem::path& path) {
        std::error_code error;
        std::filesystem::path normalized = std::filesystem::weakly_canonical(path, error);
        if (error)
        {
            error.clear();
            normalized = std::filesystem::absolute(path, error);
            if (error)
            {
                normalized = path;
            }
        }
        std::string key = normalized.lexically_normal().generic_u8string();
#ifdef _WIN32
        key = LowerAscii(key);
#endif
        return key;
    };

    std::unordered_set<std::string> seenPaths;
    if (!replace)
    {
        for (const auto& document : documents)
        {
            seenPaths.insert(pathKey(document->sourcePath));
        }
    }

    std::vector<std::unique_ptr<ModelDocument>> staged;
    staged.reserve(paths.size());
    std::size_t duplicateCount = 0;
    std::size_t passedCount = 0;
    std::size_t failedCount = 0;
    std::size_t firstValidIndex = 0;
    std::ostringstream failures;
    for (const std::filesystem::path& path : paths)
    {
        if (!seenPaths.insert(pathKey(path)).second)
        {
            ++duplicateCount;
            continue;
        }
        auto document = std::make_unique<ModelDocument>();
        document->sourcePath = path;
        document->displayName = path.filename().u8string();
        if (LoadDocument(*document))
        {
            if (passedCount == 0)
            {
                firstValidIndex = staged.size();
            }
            ++passedCount;
        }
        else
        {
            failures << document->displayName << ": " << document->validationError << '\n';
            ++failedCount;
        }
        staged.push_back(std::move(document));
    }

    if (staged.empty())
    {
        SetStatus("These models are already open.");
        return false;
    }
    if (passedCount == 0)
    {
        ShowFileError("No models could be imported.\n\n" + failures.str());
        return false;
    }

    if (replace)
    {
        documents = std::move(staged);
        mapData = {};
        selectedIndex = firstValidIndex;
        dffGroupOpen = documents.size() > 1;
        projectPath.clear();
        txd = {};
        txdModified = false;
        txdManuallyImported = false;
        textureUndo.reset();
        SelectTexture(0);
        renderer.InvalidateTextures();
    }
    else
    {
        const std::size_t firstAddedIndex = documents.size();
        documents.reserve(documents.size() + staged.size());
        for (auto& document : staged)
        {
            documents.push_back(std::move(document));
        }
        selectedIndex = firstAddedIndex + firstValidIndex;
        dffGroupOpen = dffGroupOpen || documents.size() > 1;
    }
    vertexEditor = {};
    projectDirty = true;
    camera.Frame(documents[selectedIndex]->model.bounds);
    if (!documents[selectedIndex]->model.standaloneCol3)
    {
        FindAndLoadMatchingTxd({documents[selectedIndex]->sourcePath});
    }

    std::ostringstream status;
    status << "Imported " << passedCount << " model" << (passedCount == 1 ? "" : "s");
    if (duplicateCount != 0)
    {
        status << ". Skipped " << duplicateCount << " duplicate path" << (duplicateCount == 1 ? "" : "s");
    }
    if (failedCount != 0)
    {
        status << ". " << failedCount << " file" << (failedCount == 1 ? "" : "s")
               << " could not be imported.\n\n";
        ShowFileError(status.str() + failures.str());
    }
    else
    {
        SetStatus(status.str());
    }
    return true;
}

void Application::LoadDffFolder(const std::filesystem::path& folder)
{
    if (folder.empty())
    {
        return;
    }

    std::vector<std::filesystem::path> paths;
    std::error_code error;
    for (std::filesystem::directory_iterator iterator(folder, error);
         !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error))
    {
        const bool regularFile = iterator->is_regular_file(error);
        if (error)
        {
            break;
        }
        if (regularFile &&
            (HasExtension(iterator->path(), ".dff") || HasExtension(iterator->path(), ".col3")))
        {
            paths.push_back(iterator->path());
        }
    }
    if (error)
    {
        ShowFileError("Could not open DFF folder: " + folder.u8string() + "\n" + error.message());
        return;
    }
    if (paths.empty())
    {
        ShowFileError("No DFF files found in " + folder.u8string());
        return;
    }
    std::sort(paths.begin(), paths.end());

    std::vector<std::unique_ptr<ModelDocument>> staged;
    staged.reserve(paths.size());
    for (const std::filesystem::path& path : paths)
    {
        auto document = std::make_unique<ModelDocument>();
        document->sourcePath = path;
        document->displayName = path.filename().u8string();
        staged.push_back(std::move(document));
    }

    std::size_t firstValidIndex = staged.size();
    std::ostringstream failures;
    for (std::size_t index = 0; index < staged.size(); ++index)
    {
        if (LoadDocument(*staged[index]))
        {
            firstValidIndex = index;
            break;
        }
        failures << staged[index]->displayName << ": " << staged[index]->validationError << '\n';
    }
    if (firstValidIndex == staged.size())
    {
        ShowFileError("No DFF files could be imported from " + folder.u8string() + "\n\n" + failures.str());
        return;
    }

    documents = std::move(staged);
    mapData = {};
    selectedIndex = firstValidIndex;
    dffGroupOpen = true;
    projectPath.clear();
    txd = {};
    txdModified = false;
    txdManuallyImported = false;
    textureUndo.reset();
    SelectTexture(0);
    renderer.InvalidateTextures();
    vertexEditor = {};
    projectDirty = true;
    camera.Frame(documents[selectedIndex]->model.bounds);
    if (!documents[selectedIndex]->model.standaloneCol3)
    {
        FindAndLoadMatchingTxd({documents[selectedIndex]->sourcePath});
    }

    const std::string status = "Opened folder with " + std::to_string(documents.size()) + " DFF files.";
    if (firstValidIndex != 0)
    {
        ShowFileError(status + "\n\nCould not open these files:\n" + failures.str());
    }
    else
    {
        SetStatus(status);
    }
}

bool Application::EnsureDocumentLoaded(std::size_t index)
{
    if (index >= documents.size())
    {
        return false;
    }

    return LoadDocument(*documents[index]);
}

bool Application::LoadDocument(ModelDocument& document)
{
    if (document.loaded)
    {
        return true;
    }

    if (document.loadAttempted && document.validationState == ModelValidationState::Failed)
    {
        SetStatus("Model failed validation: " + document.displayName + ": " + document.validationError);
        return false;
    }

    document.loadAttempted = true;

    std::vector<std::uint8_t> sourceBytes;
    std::string error;
    if (!ReadSourceBytes(document.sourcePath, sourceBytes, error))
    {
        document.validationState = ModelValidationState::Failed;
        document.validationError = error;
        SetStatus("Could not open " + document.displayName + ": " + error);
        return false;
    }

    if (HasExtension(document.sourcePath, ".col3") || HasExtension(document.sourcePath, ".col"))
    {
        document.sourceBytes = std::move(sourceBytes);
        document.loaded = Col3::Load(document.sourceBytes, document.model, document.validationError);
        document.validationState =
            document.loaded ? ModelValidationState::Passed : ModelValidationState::Failed;
        return document.loaded;
    }

    DffValidationResult validation{};
    if (!dffReader.ValidateBytes(sourceBytes, validation))
    {
        document.validationState = ModelValidationState::Failed;
        document.clumpValid = validation.clumpValid;
        document.atomicsValid = validation.atomicsValid;
        document.extensionsValid = validation.extensionsValid;
        document.scannedAtomicCount = validation.atomicCount;
        document.scannedExtensionCount = validation.extensionCount;
        document.validationError =
            validation.error.empty() ? "Unknown RenderWare validation failure." : validation.error;
        document.sourceBytes = std::move(sourceBytes);

        SetStatus("Model failed validation: " + document.displayName + ": " + document.validationError);
        return false;
    }

    document.validationState = ModelValidationState::Passed;
    document.clumpValid = validation.clumpValid;
    document.atomicsValid = validation.atomicsValid;
    document.extensionsValid = validation.extensionsValid;
    document.scannedAtomicCount = validation.atomicCount;
    document.scannedExtensionCount = validation.extensionCount;
    document.validationError.clear();

    ModelData model{};
    if (!dffReader.LoadBytes(sourceBytes, model, error))
    {
        document.validationState = ModelValidationState::Failed;
        document.validationError =
            error.empty() ? "RenderWare parser rejected the DFF after structural validation." : error;
        document.sourceBytes = std::move(sourceBytes);
        SetStatus("Could not open " + document.displayName + ": " + document.validationError);
        return false;
    }

    document.model = std::move(model);
    document.sourceBytes = std::move(sourceBytes);

    for (const Geometry& geometry : document.model.geometries)
    {
        if (!geometry.colors.empty())
        {
            document.dayVertexPaintColor = geometry.colors.front();
            break;
        }
    }
    for (const Geometry& geometry : document.model.geometries)
    {
        if (!geometry.nightColors.empty())
        {
            document.nightVertexPaintColor = geometry.nightColors.front();
            break;
        }
    }

    if (!document.breakableStateInitialized)
    {
        document.breakableEnabled =
            std::any_of(document.model.geometries.begin(), document.model.geometries.end(),
                        [](const Geometry& geometry) { return geometry.hasBreakableModel; });
        document.breakableStateInitialized = true;
    }
    document.loaded = true;
    return true;
}

void Application::UnloadDocumentIfPristine(std::size_t index)
{
    if (index >= documents.size() || index == selectedIndex)
    {
        return;
    }

    ModelDocument& document = *documents[index];
    const bool sourceBreakable =
        std::any_of(document.model.geometries.begin(), document.model.geometries.end(),
                    [](const Geometry& geometry) { return geometry.hasBreakableModel; });

    const bool modified =
        document.residentProjectData || document.materialStateModified || document.hasUnsavedChanges ||
        document.hasCollision || document.collisionDetached ||
        document.collisionExportMode != CollisionExportMode::PreserveSource ||
        document.vertexColorStateModified ||
        (document.breakableStateInitialized && document.breakableEnabled != sourceBreakable);

    if (!document.loaded || modified)
    {
        return;
    }

    document.sourceBytes.clear();
    document.sourceBytes.shrink_to_fit();
    document.model = {};
    document.collision = {};
    document.loaded = false;
}

void Application::UpdateViewModeForTextureAvailability()
{
    ModelDocument* document = SelectedDocument();
    if (document == nullptr || !document->loaded)
    {
        autoSolidForMissingTextures = false;
        return;
    }

    const std::size_t referenced = CountModelTextureReferences(document->model);
    if (referenced == 0)
    {
        if (viewMode != ViewMode::Solid)
        {
            viewMode = ViewMode::Solid;
            wireframe = false;
        }
        autoSolidForMissingTextures = true;
        return;
    }

    const std::size_t resolved = CountResolvedModelTextures(document->model, txd);
    if (resolved == 0)
    {
        viewMode = ViewMode::Solid;
        wireframe = false;
        autoSolidForMissingTextures = true;
        return;
    }

    if (autoSolidForMissingTextures)
    {
        viewMode = ViewMode::Render;
        wireframe = false;
        autoSolidForMissingTextures = false;
    }
}

void Application::LoadTxd(const std::filesystem::path& path)
{
    if (path.empty())
    {
        return;
    }

    std::string error;
    TxdData loaded{};

    if (!txdReader.Load(path, loaded, error))
    {
        ShowFileError("Could not open TXD: " + error);
        return;
    }

    txd = std::move(loaded);
    txdModified = false;
    txdManuallyImported = true;
    projectDirty = true;
    textureUndo.reset();
    SelectTexture(0);
    renderer.InvalidateTextures();
    UpdateViewModeForTextureAvailability();

    std::ostringstream status;
    status << "Opened " << path.filename().string() << " (" << txd.textures.size() << " texture";
    if (txd.textures.size() != 1)
    {
        status << "s";
    }
    status << ").";

    SetStatus(status.str());
}

void Application::FindAndLoadMatchingTxd(const std::vector<std::filesystem::path>& dffPaths)
{
    if (txdModified || txdManuallyImported || !projectPath.empty())
    {
        UpdateViewModeForTextureAvailability();
        return;
    }
    std::unordered_set<std::string> requiredNames;
    for (const std::unique_ptr<ModelDocument>& document : documents)
    {
        for (const Geometry& geometry : document->model.geometries)
        {
            for (const MaterialInfo& material : geometry.materials)
            {
                const std::string name = NormalizeTextureName(material.textureName);
                if (!name.empty())
                {
                    requiredNames.insert(name);
                }
            }
        }
    }

    if (requiredNames.empty())
    {
        UpdateViewModeForTextureAvailability();
        return;
    }

    std::unordered_set<std::string> seenDirectories;
    std::vector<std::filesystem::path> searchDirectories;

    auto addDirectory = [&](const std::filesystem::path& directory) {
        if (directory.empty())
        {
            return;
        }

        std::error_code error;
        if (!std::filesystem::is_directory(directory, error))
        {
            return;
        }

        const std::string key = directory.lexically_normal().string();
        if (seenDirectories.insert(key).second)
        {
            searchDirectories.push_back(directory);
        }
    };

    for (const std::filesystem::path& dffPath : dffPaths)
    {
        const std::filesystem::path modelDirectory = dffPath.parent_path();
        const std::filesystem::path assetDirectory = modelDirectory.parent_path();
        addDirectory(modelDirectory);
        addDirectory(assetDirectory);

        std::error_code error;
        for (std::filesystem::directory_iterator iterator(assetDirectory, error);
             !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error))
        {
            if (!iterator->is_directory(error))
            {
                continue;
            }

            std::string folderName = iterator->path().filename().string();
            std::transform(
                folderName.begin(), folderName.end(), folderName.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

            if (folderName == "txd" || folderName == "textures" || folderName == "texture")
            {
                addDirectory(iterator->path());
            }
        }
    }

    std::vector<std::filesystem::path> candidates;
    std::unordered_set<std::string> seenCandidates;
    for (const std::filesystem::path& directory : searchDirectories)
    {
        std::error_code error;
        for (std::filesystem::directory_iterator iterator(directory, error);
             !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error))
        {
            if (!iterator->is_regular_file(error) || !HasExtension(iterator->path(), ".txd"))
            {
                continue;
            }

            const std::string key = iterator->path().lexically_normal().string();
            if (seenCandidates.insert(key).second)
            {
                candidates.push_back(iterator->path());
            }
        }
    }

    std::sort(candidates.begin(), candidates.end());

    std::size_t bestScore = 0;
    TxdData bestDictionary{};
    for (const std::filesystem::path& candidate : candidates)
    {
        TxdData candidateDictionary{};
        std::string error;
        if (!txdReader.Load(candidate, candidateDictionary, error))
        {
            continue;
        }

        std::size_t score = 0;
        for (const TxdTextureInfo& texture : candidateDictionary.textures)
        {
            if (requiredNames.count(NormalizeTextureName(texture.name)) != 0)
            {
                ++score;
            }
        }

        if (score > bestScore)
        {
            bestScore = score;
            bestDictionary = std::move(candidateDictionary);
        }

        if (bestScore == requiredNames.size())
        {
            break;
        }
    }

    if (bestScore == 0)
    {
        UpdateViewModeForTextureAvailability();
        return;
    }

    txd = std::move(bestDictionary);
    SelectTexture(0);
    renderer.InvalidateTextures();
    UpdateViewModeForTextureAvailability();

    std::ostringstream status;
    status << "Opened " << txd.sourcePath.filename().string() << " (" << bestScore << " of "
           << requiredNames.size() << " textures found).";
    SetStatus(status.str());
}

void Application::AttachCollisionToSelected()
{
    ModelDocument* document = SelectedDocument();
    if (document == nullptr)
    {
        return;
    }

    document->collision = collisionBuilder.Build(document->model, collisionMode);

    document->importedCollisionBytes.clear();
    document->importedCollisionName.clear();
    document->importedCollisionFormat.clear();
    document->importedCollisionFromLibrary = false;
    document->hasCollision = true;
    document->collisionDetached = false;
    document->collisionExportMode = CollisionExportMode::AttachOrReplace;
    document->hasUnsavedChanges = true;
    projectDirty = true;

    SetStatus(collisionMode == CollisionMode::Empty
                  ? "Empty collision added to " + document->displayName + "."
                  : "Collision attached to " + document->displayName + ".");
}

void Application::AttachCollisionToAll()
{
    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (documents[index]->model.standaloneCol3)
        {
            continue;
        }
        if (!EnsureDocumentLoaded(index))
        {
            continue;
        }

        std::unique_ptr<ModelDocument>& document = documents[index];
        document->collision = collisionBuilder.Build(document->model, collisionMode);

        document->importedCollisionBytes.clear();
        document->importedCollisionName.clear();
        document->importedCollisionFormat.clear();
        document->importedCollisionFromLibrary = false;
        document->hasCollision = true;
        document->collisionDetached = false;
        document->collisionExportMode = CollisionExportMode::AttachOrReplace;
        document->hasUnsavedChanges = true;
        projectDirty = true;
    }

    std::ostringstream status;
    status << (collisionMode == CollisionMode::Empty ? "Empty collision added to " : "Collision attached to ")
           << documents.size() << " DFF files.";
    SetStatus(status.str());
}

void Application::DetachCollisionFromSelected()
{
    ModelDocument* document = SelectedDocument();
    if (document == nullptr)
    {
        return;
    }

    bool detached = false;
    std::string error;

    if (!dffExporter.DetachCollisionFromDocument(*document, detached, error))
    {
        SetStatus("Could not remove collision from " + document->displayName + ": " + error);
        return;
    }

    if (!detached)
    {
        SetStatus(document->displayName + " has no collision.");
        return;
    }

    document->hasUnsavedChanges = true;

    projectDirty = true;
    SetStatus("Collision removed from " + document->displayName + ".");
}

void Application::DetachCollisionFromAll()
{
    std::size_t detachedCount = 0;
    std::size_t failureCount = 0;
    std::ostringstream failures;

    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (documents[index]->model.standaloneCol3)
        {
            continue;
        }
        if (!EnsureDocumentLoaded(index))
        {
            continue;
        }

        std::unique_ptr<ModelDocument>& document = documents[index];
        bool detached = false;
        std::string error;

        if (!dffExporter.DetachCollisionFromDocument(*document, detached, error))
        {
            ++failureCount;
            failures << document->displayName << ": " << error << "  ";
            continue;
        }

        if (detached)
        {
            document->hasUnsavedChanges = true;
            projectDirty = true;
            ++detachedCount;
        }
    }

    std::ostringstream status;
    status << "Collision removed from " << detachedCount << " of " << documents.size() << " DFF files.";

    if (failureCount != 0)
    {
        status << " Failed: " << failures.str();
    }

    SetStatus(status.str());
}

void Application::ImportColInfo()
{
    if (documents.empty())
    {
        SetStatus("Open a DFF or DFF folder before importing COL info.");
        return;
    }

    const std::vector<std::filesystem::path> colPaths = FileDialog::OpenColFiles();
    if (colPaths.empty())
    {
        return;
    }

    std::unordered_map<std::string, ColLibraryEntry> entries;
    std::size_t loadedArchiveCount = 0;
    std::size_t duplicateEntryCount = 0;
    std::vector<std::string> failedArchives;

    // The last match wins.
    for (const std::filesystem::path& colPath : colPaths)
    {
        std::unordered_map<std::string, ColLibraryEntry> archiveEntries;
        std::string error;
        if (!colLibraryReader.Load(colPath, archiveEntries, error))
        {
            failedArchives.push_back(colPath.filename().string() + ": " + error);
            continue;
        }

        ++loadedArchiveCount;
        for (auto& item : archiveEntries)
        {
            auto found = entries.find(item.first);
            if (found != entries.end())
            {
                ++duplicateEntryCount;
                found->second = std::move(item.second);
            }
            else
            {
                entries.emplace(item.first, std::move(item.second));
            }
        }
    }

    if (entries.empty())
    {
        std::ostringstream status;
        status << "COL import failed: no usable entries in " << colPaths.size() << " selected archive(s).";
        if (!failedArchives.empty())
        {
            status << " " << failedArchives.front();
        }
        SetStatus(status.str());
        return;
    }

    std::size_t matchedCount = 0;
    std::size_t previewCount = 0;
    std::size_t loadFailureCount = 0;
    std::vector<std::string> missingNames;

    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (documents[index]->model.standaloneCol3)
        {
            continue;
        }
        if (!EnsureDocumentLoaded(index))
        {
            ++loadFailureCount;
            continue;
        }

        ModelDocument& document = *documents[index];
        const std::string key = ColLibraryReader::NormalizeModelName(document.sourcePath.stem().string());

        const auto found = entries.find(key);
        if (found == entries.end())
        {
            missingNames.push_back(document.sourcePath.stem().string());
            continue;
        }

        const ColLibraryEntry& entry = found->second;

        if (!entry.previewAvailable)
        {
            missingNames.push_back(document.sourcePath.stem().string() + " (unsupported " + entry.format +
                                   ")");
            continue;
        }

        document.importedCollisionBytes.clear();
        document.importedCollisionName = entry.name;
        document.importedCollisionFormat = entry.format;
        document.importedCollisionFromLibrary = true;
        document.collisionDetached = false;
        document.collisionExportMode = CollisionExportMode::AttachOrReplace;
        document.collision = entry.collision;
        document.hasCollision = true;
        document.hasUnsavedChanges = true;
        projectDirty = true;

        ++previewCount;
        ++matchedCount;
    }

    std::ostringstream status;
    status << "Imported COL info for " << matchedCount << " of " << documents.size() << " DFF";

    if (documents.size() != 1)
    {
        status << "s";
    }

    status << " from " << loadedArchiveCount << " of " << colPaths.size() << " selected COL archive(s).";

    if (duplicateEntryCount != 0)
    {
        status << " " << duplicateEntryCount << " duplicate model name(s) replaced by later archives.";
    }

    if (!failedArchives.empty())
    {
        status << " Skipped " << failedArchives.size() << " invalid archive(s): ";
        const std::size_t shown = std::min<std::size_t>(failedArchives.size(), 3);
        for (std::size_t index = 0; index < shown; ++index)
        {
            if (index != 0)
            {
                status << "; ";
            }
            status << failedArchives[index];
        }
        if (shown < failedArchives.size())
        {
            status << "; and " << (failedArchives.size() - shown) << " more";
        }
        status << ".";
    }

    if (matchedCount != 0)
    {
        status << " Attached " << previewCount << " match" << (previewCount == 1 ? "" : "es")
               << " as COL3 collision.";
    }

    if (!missingNames.empty())
    {
        status << " Unmatched or unsupported: ";
        const std::size_t shown = std::min<std::size_t>(missingNames.size(), 5);

        for (std::size_t missingIndex = 0; missingIndex < shown; ++missingIndex)
        {
            if (missingIndex != 0)
            {
                status << ", ";
            }

            status << missingNames[missingIndex];
        }

        if (missingNames.size() > shown)
        {
            status << " and " << (missingNames.size() - shown) << " more";
        }

        status << ".";
    }

    if (loadFailureCount != 0)
    {
        status << " " << loadFailureCount << " DFF(s) could not be loaded.";
    }

    SetStatus(status.str());
}

void Application::ExportSelectedDff()
{
    ModelDocument* document = SelectedDocument();

    if (document == nullptr)
    {
        return;
    }

    if (document->model.standaloneCol3)
    {
        const auto output = FileDialog::SaveCol3File(document->displayName);
        if (output.empty())
        {
            return;
        }
        std::string error;
        const auto bytes = Col3::Export(document->sourceBytes, document->model, output.stem().u8string(),
                                        dffExporter.preferSamp);
        if (!OdffFile::WriteAtomically(output, bytes, error))
        {
            ShowFileError(error);
        }
        else
        {
            document->hasUnsavedChanges = false;
            SetStatus("Exported " + output.filename().u8string());
        }
        return;
    }

    if (!DocumentHasCollision(*document))
    {
        selectedExportCollisionWarningOpen = true;
        ImGui::OpenPopup("Collision Export Warning");
        return;
    }

    ContinueSelectedExportAfterCollisionSafety();
}

void Application::ContinueSelectedExportAfterCollisionSafety()
{
    ModelDocument* document = SelectedDocument();

    if (document == nullptr)
    {
        return;
    }

    if (!ModelHasTextureReferences(document->model))
    {
        selectedExportTextureWarningOpen = true;
        ImGui::OpenPopup("Texture Export Warning");
        return;
    }

    PerformExportSelectedDff();
}

void Application::DrawSelectedExportCollisionSafety()
{
    if (!selectedExportCollisionWarningOpen)
    {
        return;
    }

    if (!ImGui::BeginPopupModal("Collision Export Warning", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("WARNING: This DFF model has no collision. Continue?");
    ImGui::Spacing();

    if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
    {
        selectedExportCollisionWarningOpen = false;
        ImGui::CloseCurrentPopup();
        selectedExportCollisionContinuePending = true;
    }

    ImGui::SameLine();

    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
    {
        selectedExportCollisionWarningOpen = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::PerformExportSelectedDff()
{
    ModelDocument* document = SelectedDocument();

    if (document == nullptr)
    {
        return;
    }

    const std::filesystem::path outputPath = FileDialog::SaveDffFile(document->displayName);

    if (outputPath.empty())
    {
        return;
    }

    std::string error;
    DffExportReport report{};

    if (!dffExporter.ExportDocument(*document, outputPath, error, &report))
    {
        SetStatus("DFF export failed: " + error);
        return;
    }

    document->hasUnsavedChanges = false;

    exportFrameNamesShortened = report.frameNamesShortened;
    exportTextureNamesShortened = report.textureNamesShortened;
    if (exportFrameNamesShortened != 0 || exportTextureNamesShortened != 0)
    {
        exportNameShorteningReportOpen = true;
    }

    if (document->collisionExportMode == CollisionExportMode::AttachOrReplace)
    {
        SetStatus("Exported DFF with collision: " + outputPath.string());
    }
    else if (document->collisionDetached)
    {
        SetStatus("Exported DFF without collision: " + outputPath.string());
    }
    else
    {
        SetStatus("Exported DFF: " + outputPath.string());
    }
}

void Application::DrawSelectedExportTextureSafety()
{
    if (!selectedExportTextureWarningOpen)
    {
        return;
    }

    if (!ImGui::BeginPopupModal("Texture Export Warning", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("WARNING! This DFF model has no textures embedded. Continue?");
    ImGui::Spacing();

    if (ImGui::Button("Export", ImVec2(120.0f, 0.0f)))
    {
        selectedExportTextureWarningOpen = false;
        ImGui::CloseCurrentPopup();
        PerformExportSelectedDff();
    }

    ImGui::SameLine();

    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
    {
        selectedExportTextureWarningOpen = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::DrawExportNameShorteningReport()
{
    if (!exportNameShorteningReportOpen)
    {
        return;
    }

    ImGui::OpenPopup("Export Name Safety");

    if (!ImGui::BeginPopupModal("Export Name Safety", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    if (exportFrameNamesShortened != 0)
    {
        ImGui::TextWrapped("%zu frame names exceeded 22 bytes and were reduced to 22-byte frame names.",
                           exportFrameNamesShortened);
    }

    if (exportTextureNamesShortened != 0)
    {
        ImGui::TextWrapped("%zu texture names exceeded 22 bytes and were reduced to 22-byte texture names.",
                           exportTextureNamesShortened);
    }

    ImGui::Spacing();
    if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
    {
        exportNameShorteningReportOpen = false;
        exportFrameNamesShortened = 0;
        exportTextureNamesShortened = 0;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::ExportDffGroup()
{
    if (documents.empty())
    {
        return;
    }

    groupExportNoCollisionIndices.clear();
    groupExportTextureWarningIndices.clear();
    groupExportVertexColorReviewIndices.clear();
    groupExportCollisionReviewVisible = false;

    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (documents[index]->model.standaloneCol3)
        {
            continue;
        }
        if (!EnsureDocumentLoaded(index))
        {
            continue;
        }

        const ModelDocument& document = *documents[index];
        if (!DocumentHasCollision(document))
        {
            groupExportNoCollisionIndices.push_back(index);
        }

        if (!ModelHasTextureReferences(document.model))
        {
            groupExportTextureWarningIndices.push_back(index);
        }

        const bool hasDay = ModelHasCompleteDayVertexColors(document.model);
        const bool hasNight = ModelHasCompleteNightVertexColors(document.model);
        if (!hasDay || !hasNight)
        {
            groupExportVertexColorReviewIndices.push_back(index);
        }
    }

    if (!groupExportNoCollisionIndices.empty())
    {
        groupExportCollisionWarningOpen = true;
        ImGui::OpenPopup("Group Collision Export Warning");
        return;
    }

    ContinueGroupExportAfterCollisionSafety();
}

void Application::ContinueGroupExportAfterCollisionSafety()
{
    if (!groupExportTextureWarningIndices.empty())
    {
        groupExportTextureWarningOpen = true;
        ImGui::OpenPopup("Group Texture Export Warning");
        return;
    }

    ContinueGroupExportAfterTextureSafety();
}

void Application::DrawGroupExportCollisionSafety()
{
    if (!groupExportCollisionWarningOpen)
    {
        return;
    }

    if (!ImGui::BeginPopupModal("Group Collision Export Warning", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("%zu DFF models have no collision. Continue?", groupExportNoCollisionIndices.size());

    if (groupExportCollisionReviewVisible)
    {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted("DFF models with no collision:");
        ImGui::BeginChild("##group-no-collision-list", ImVec2(520.0f, 220.0f), true);
        for (const std::size_t index : groupExportNoCollisionIndices)
        {
            if (index < documents.size() && documents[index])
            {
                ImGui::TextUnformatted(documents[index]->displayName.c_str());
            }
        }
        ImGui::EndChild();
    }

    ImGui::Spacing();

    if (ImGui::Button("Review", ImVec2(120.0f, 0.0f)))
    {
        groupExportCollisionReviewVisible = true;
    }

    ImGui::SameLine();
    if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
    {
        groupExportCollisionWarningOpen = false;
        groupExportCollisionReviewVisible = false;
        groupExportNoCollisionIndices.clear();
        ImGui::CloseCurrentPopup();
        groupExportCollisionContinuePending = true;
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
    {
        groupExportCollisionWarningOpen = false;
        groupExportCollisionReviewVisible = false;
        groupExportNoCollisionIndices.clear();
        groupExportTextureWarningIndices.clear();
        groupExportVertexColorReviewIndices.clear();
        groupExportVertexColorReviewStage = 0;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::ContinueGroupExportAfterTextureSafety()
{
    if (groupExportVertexColorReviewIndices.empty())
    {
        PerformExportDffGroup();
        return;
    }

    groupExportVertexColorReviewStage = 1;
    ImGui::OpenPopup("Group Export Vertex Color Check");
}

void Application::DrawGroupExportTextureSafety()
{
    if (!groupExportTextureWarningOpen)
    {
        return;
    }

    if (!ImGui::BeginPopupModal("Group Texture Export Warning", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("WARNING! %zu DFF model(s) have no textures embedded. Continue?",
                       groupExportTextureWarningIndices.size());
    ImGui::Spacing();

    ImGui::BeginChild("##group-no-texture-list", ImVec2(520.0f, 180.0f), true);
    for (const std::size_t index : groupExportTextureWarningIndices)
    {
        if (index < documents.size() && documents[index])
        {
            ImGui::TextUnformatted(documents[index]->displayName.c_str());
        }
    }
    ImGui::EndChild();

    if (ImGui::Button("Export", ImVec2(120.0f, 0.0f)))
    {
        groupExportTextureWarningOpen = false;
        groupExportTextureWarningIndices.clear();
        ImGui::CloseCurrentPopup();
        groupExportContinuePending = true;
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
    {
        groupExportTextureWarningOpen = false;
        groupExportTextureWarningIndices.clear();
        groupExportVertexColorReviewIndices.clear();
        groupExportVertexColorReviewStage = 0;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void Application::DrawGroupExportVertexColorSafety()
{
    if (!ImGui::BeginPopupModal("Group Export Vertex Color Check", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    if (groupExportVertexColorReviewStage == 1)
    {
        ImGui::TextWrapped("%zu DFF file(s) do not have a complete Day and Night vertex-color set.",
                           groupExportVertexColorReviewIndices.size());
        ImGui::TextWrapped(
            "ODFF will not create vertex colors automatically. Review the list before group export.");
        ImGui::Spacing();

        if (ImGui::Button("OK", ImVec2(150.0f, 0.0f)))
        {
            groupExportVertexColorReviewStage = 2;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
        {
            groupExportVertexColorReviewStage = 0;
            groupExportVertexColorReviewIndices.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    else
    {
        ImGui::TextUnformatted("DFFs missing Day and/or Night vertex colors:");
        ImGui::Separator();

        ImGui::BeginChild("##group-vertex-review-list", ImVec2(520.0f, 220.0f), true);
        for (const std::size_t index : groupExportVertexColorReviewIndices)
        {
            if (index >= documents.size() || !documents[index])
            {
                continue;
            }

            const ModelDocument& document = *documents[index];
            const bool hasDay = ModelHasCompleteDayVertexColors(document.model);
            const bool hasNight = ModelHasCompleteNightVertexColors(document.model);

            ImGui::TextUnformatted(document.displayName.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("[%s%s]", hasDay ? "" : "Missing Day",
                                hasNight ? "" : (hasDay ? "Missing Night" : ", Missing Night"));
        }
        ImGui::EndChild();

        if (ImGui::Button("Add Default Day/Night", ImVec2(200.0f, 0.0f)))
        {
            std::size_t changedModels = 0;
            for (const std::size_t index : groupExportVertexColorReviewIndices)
            {
                if (index >= documents.size() || !documents[index])
                {
                    continue;
                }

                ModelDocument& document = *documents[index];
                bool changed = false;

                for (Geometry& geometry : document.model.geometries)
                {
                    if (geometry.vertices.empty())
                    {
                        continue;
                    }

                    if (!GeometryHasDayVertexColors(geometry))
                    {
                        geometry.colors.assign(geometry.vertices.size(), document.dayVertexPaintColor);
                        geometry.flags |= 0x0008u;
                        changed = true;
                    }

                    if (!GeometryHasNightVertexColors(geometry))
                    {
                        geometry.nightColors.assign(geometry.vertices.size(), document.nightVertexPaintColor);
                        changed = true;
                    }
                }

                if (changed)
                {
                    document.vertexColorStateModified = true;
                    document.hasUnsavedChanges = true;
                    projectDirty = true;
                    ++changedModels;
                }
            }

            SetStatus("Added default Day/Night vertex colors to " + std::to_string(changedModels) +
                      " DFF file(s).");
        }

        ImGui::SameLine();
        if (ImGui::Button("OK", ImVec2(100.0f, 0.0f)))
        {
            groupExportVertexColorReviewStage = 0;
            groupExportVertexColorReviewIndices.clear();
            ImGui::CloseCurrentPopup();
            PerformExportDffGroup();
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
        {
            groupExportVertexColorReviewStage = 0;
            groupExportVertexColorReviewIndices.clear();
            ImGui::CloseCurrentPopup();
        }
    }

    ImGui::EndPopup();
}

void Application::PerformExportDffGroup()
{
    if (documents.empty())
    {
        return;
    }

    const std::filesystem::path outputFolder = FileDialog::SelectExportFolder();

    if (outputFolder.empty())
    {
        return;
    }

    std::unordered_set<std::string> exportedNames;
    std::size_t exportedCount = 0;
    std::size_t failedCount = 0;
    std::size_t skippedDuplicates = 0;
    std::size_t shortenedFrameNames = 0;
    std::size_t shortenedTextureNames = 0;
    std::ostringstream failures;

    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (!EnsureDocumentLoaded(index))
        {
            ++failedCount;
            failures << documents[index]->displayName << ": " << documents[index]->validationError << '\n';
            continue;
        }

        if (documents[index]->model.standaloneCol3)
        {
            continue;
        }
        const std::unique_ptr<ModelDocument>& document = documents[index];
        std::string key = document->sourcePath.filename().string();

        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char value) { return static_cast<char>(std::tolower(value)); });

        if (!exportedNames.insert(key).second)
        {
            ++skippedDuplicates;
            continue;
        }

        const std::filesystem::path outputPath = outputFolder / document->sourcePath.filename();

        std::string error;
        DffExportReport report{};

        if (!dffExporter.ExportDocument(*document, outputPath, error, &report))
        {
            ++failedCount;
            failures << document->displayName << ": " << error << '\n';
            continue;
        }

        document->hasUnsavedChanges = false;
        shortenedFrameNames += report.frameNamesShortened;
        shortenedTextureNames += report.textureNamesShortened;
        ++exportedCount;
    }

    std::ostringstream status;
    status << "Exported " << exportedCount << " DFF file";

    if (exportedCount != 1)
    {
        status << "s";
    }

    status << " to " << outputFolder.string();

    if (skippedDuplicates != 0)
    {
        status << ". Skipped " << skippedDuplicates << " duplicate filename";

        if (skippedDuplicates != 1)
        {
            status << "s";
        }
    }

    if (!failures.str().empty())
    {
        status << ". Failed: " << failedCount;
        ShowFileError(std::to_string(failedCount) + " DFF file(s) could not be exported.\n\n" +
                      failures.str());
    }

    SetStatus(status.str());

    exportFrameNamesShortened = shortenedFrameNames;
    exportTextureNamesShortened = shortenedTextureNames;
    if (exportFrameNamesShortened != 0 || exportTextureNamesShortened != 0)
    {
        exportNameShorteningReportOpen = true;
    }
}

bool Application::ReadSourceBytes(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes,
                                  std::string& error) const
{
    std::ifstream stream(path, std::ios::binary | std::ios::ate);

    if (!stream)
    {
        error = "Could not reopen the DFF to retain its original bytes.";
        return false;
    }

    const std::streampos endPosition = stream.tellg();

    if (endPosition < 0)
    {
        error = "Could not determine the file size.";
        return false;
    }

    const std::size_t size = static_cast<std::size_t>(endPosition);

    bytes.resize(size);
    stream.seekg(0, std::ios::beg);

    if (size != 0)
    {
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    }

    if (!stream)
    {
        error = "Could not read the whole file.";
        bytes.clear();
        return false;
    }

    return true;
}

ModelDocument* Application::SelectedDocument()
{
    if (documents.empty() || selectedIndex >= documents.size())
    {
        return nullptr;
    }

    return documents[selectedIndex].get();
}

const ModelDocument* Application::SelectedDocument() const
{
    if (documents.empty() || selectedIndex >= documents.size())
    {
        return nullptr;
    }

    return documents[selectedIndex].get();
}

void Application::SetStatus(std::string text)
{
    statusText = std::move(text);
}

void Application::DropFiles(const std::vector<std::filesystem::path>& paths)
{
    if (paths.empty() || pendingWorkspaceAction != WorkspaceAction::None)
    {
        return;
    }
    std::vector<std::filesystem::path> dffPaths;
    std::filesystem::path txdPath;
    std::filesystem::path projectFile;
    std::filesystem::path ifpPath;

    for (const auto& path : paths)
    {
        const std::string extension = LowerAscii(path.extension().u8string());
        if (extension == ".ifp")
        {
            ifpPath = path;
        }
        else if (extension == ".dff" || extension == ".col3" || extension == ".col")
        {
            dffPaths.push_back(path);
        }
        else if (extension == ".txd")
        {
            txdPath = path;
        }
        else if (extension == ".odff")
        {
            projectFile = path;
        }
    }

    if (!projectFile.empty() || !dffPaths.empty())
    {
        pendingDropIfp = ifpPath;
    }
    else if (!ifpPath.empty())
    {
        OpenIfp(ifpPath);
    }
    if (!projectFile.empty())
    {
        RequestWorkspaceAction(WorkspaceAction::OpenProject, {projectFile});
    }
    else if (!dffPaths.empty())
    {
        RequestWorkspaceAction(WorkspaceAction::OpenDff, dffPaths);
        pendingDropTxd = txdPath;
    }
    else if (!txdPath.empty())
    {
        RequestWorkspaceAction(WorkspaceAction::ImportTxd, {txdPath});
        textureEditorOpen = true;
    }
}

#include "ApplicationWorkspace.inl"
#include "ApplicationTextureEditor.inl"
#include "ApplicationMap.inl"
#include "ApplicationLight.inl"

#include "ApplicationPose.inl"
