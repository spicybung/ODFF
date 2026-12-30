#pragma once

struct ImVec2;

#include "Camera.h"
#include "MapExport.h"
#include "PedPose.h"
#include "Radiosity.h"
#include "CollisionBuilder.h"
#include "ColLibraryReader.h"
#include "DffExporter.h"
#include "EffectPreview.h"
#include "ModelDocument.h"
#include "Renderer.h"
#include "RenderWareReader.h"
#include "TxdReader.h"
#include "ProjectFile.h"
#include "VertexEditor.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;

class Application
{
  public:
    bool Initialize();
    void OpenStartupFiles(const std::vector<std::filesystem::path>& paths);
    int Run();
    void Shutdown();

  private:
    enum class WorkspaceAction
    {
        None,
        NewProject,
        OpenProject,
        OpenDff,
        OpenFolder,
        ImportTxd
    };

    bool SaveProject(bool saveAs);
    bool OpenProject(const std::filesystem::path& path);
    bool HasWorkspaceChanges() const;
    void RequestWorkspaceAction(WorkspaceAction action, const std::vector<std::filesystem::path>& paths = {});
    void ExecuteWorkspaceAction();
    void DrawWorkspaceSafety();
    void DrawTextureEditor();
    void SelectTexture(std::size_t index);
    void RefreshTexturePreview();
    void RememberTextureEdit();
    void TextureChanged();
    void RenameModelTextureReferences(const std::string& oldName, const std::string& newName);
    void RememberMaterialReferences(const std::string& name);
    bool SaveTxd();
    void ShowFileError(std::string message);
    void DrawFileError();
    void DrawMainMenu();
    bool CanImportIfp() const;
    void OpenIfp(const std::filesystem::path& path);
    void DrawPose();
    void ApplyPose(bool all, bool restore);
    std::vector<Ifp::Clip> animations;
    std::string ifpName;
    std::array<char, 96> animationSearch{};
    bool poseOpen = false, posePreview = false, groundPose = true, posePlaying = false;
    size_t clipIndex = 0;
    float poseTime = 0;
    int poseFrame = 0;
    ModelDocument posed;
    ModelDocument* poseTarget = nullptr;
    void DrawMap();
    void ImportMap();
    bool mapOpen = false;
    bool useSharedTxd = false;
    int firstModelId = -1000;
    int baseModelId = 19379;
    std::filesystem::path iplPath, ideFolder;
    MapExport::Map mapData;
    void DrawCatastrophicError();
    void SetCatastrophicError(std::string details);
    void RequestExit();
    void DrawExitSafety();
    std::vector<std::string> UnsavedDocumentNames() const;
    void DrawToolbar();
    void DrawModelList();
    void DrawProperties();
    void DrawStatusBar();
    void DrawViewport();
    void DrawViewGizmo(float left, float top, float right, float bottom);
    void DrawViewWheel(float left, float top, float right, float bottom);
    void DrawCollisionOverlay(float left, float top, float right, float bottom);
    Radiosity::Light light;
    bool lightOpen = false;
    bool bakeAll = false;
    bool lightDragging = false;
    void MoveLight(ImVec2 minimum, ImVec2 maximum);
    void CreateLight();
    void DrawLight();
    void DrawLightMarker(float left, float top, float right, float bottom);
    void ToggleVertices(ModelDocument& document);
    void DrawVertexPaintOverlay(float left, float top, float right, float bottom);
    void HandleViewportInput();

    bool LoadDffPaths(const std::vector<std::filesystem::path>& paths, bool replace);

    void LoadDffFolder(const std::filesystem::path& folder);

    bool EnsureDocumentLoaded(std::size_t index);
    bool LoadDocument(ModelDocument& document);
    void UnloadDocumentIfPristine(std::size_t index);

    void LoadTxd(const std::filesystem::path& path);

    void UpdateViewModeForTextureAvailability();

    void FindAndLoadMatchingTxd(const std::vector<std::filesystem::path>& dffPaths);

    void AttachCollisionToSelected();
    void AttachCollisionToAll();
    void DetachCollisionFromSelected();
    void DetachCollisionFromAll();
    void ExportSelectedDff();
    void PerformExportSelectedDff();
    void DrawSelectedExportCollisionSafety();
    void ContinueSelectedExportAfterCollisionSafety();
    void DrawSelectedExportTextureSafety();
    void DrawExportNameShorteningReport();
    void ExportDffGroup();
    void PerformExportDffGroup();
    void DrawGroupExportCollisionSafety();
    void ContinueGroupExportAfterCollisionSafety();
    void DrawGroupExportTextureSafety();
    void DrawGroupExportVertexColorSafety();
    void ContinueGroupExportAfterTextureSafety();
    void ImportColInfo();

    bool ReadSourceBytes(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes,
                         std::string& error) const;

    ModelDocument* SelectedDocument();
    const ModelDocument* SelectedDocument() const;
    void SetStatus(std::string text);

    void DropFiles(const std::vector<std::filesystem::path>& paths);
#ifdef ODFF_DX9
    HWND window = nullptr;
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
#else
    GLFWwindow* window = nullptr;
#endif

    RenderWareReader dffReader;
    TxdReader txdReader;
    Renderer renderer;
    CollisionBuilder collisionBuilder;
    ColLibraryReader colLibraryReader;
    DffExporter dffExporter;
    Camera camera;

    std::vector<std::unique_ptr<ModelDocument>> documents;
    std::size_t selectedIndex = 0;
    bool dffGroupOpen = false;
    TxdData txd;
    VertexEditorState vertexEditor;
    EffectPreviewSettings effectPreview;

    std::filesystem::path projectPath;
    bool projectDirty = false;
    bool txdModified = false;
    bool txdManuallyImported = false;
    WorkspaceAction pendingWorkspaceAction = WorkspaceAction::None;
    std::vector<std::filesystem::path> pendingWorkspacePaths;
    std::filesystem::path pendingDropTxd;
    std::filesystem::path pendingDropIfp;
    bool workspaceSafetyRequested = false;
    bool executeWorkspaceActionPending = false;
    bool fileErrorRequested = false;
    std::string fileError;

    bool textureEditorOpen = false;
    std::size_t selectedTextureIndex = 0;
    std::array<char, 128> textureSearch{};
    std::array<char, 128> textureNameInput{};
#ifdef ODFF_DX9
    IDirect3DTexture9* texturePreviewId = nullptr;
#else
    unsigned int texturePreviewId = 0;
#endif
    void ReleasePreview();
    bool texturePreviewDirty = true;
    int texturePreviewMip = 0;
    int texturePreviewChannel = 0;
    bool texturePreviewFit = true;
    float texturePreviewZoom = 1.0f;
    int textureResizeWidth = 1;
    int textureResizeHeight = 1;
    std::array<float, 4> textureTint{1.0f, 1.0f, 1.0f, 1.0f};
    std::unique_ptr<TxdData> textureUndo;
    struct MaterialReferenceUndo
    {
        std::size_t geometry = 0;
        std::size_t material = 0;
        std::string textureName;
        std::string maskName;
    };
    struct DocumentTextureUndo
    {
        ModelDocument* document = nullptr;
        std::vector<MaterialReferenceUndo> materials;
        std::vector<std::pair<std::string, std::string>> textureNameChanges;
        bool materialStateModified = false;
    };
    std::vector<DocumentTextureUndo> textureReferenceUndo;

    CollisionMode collisionMode = CollisionMode::Box;
    bool wireframe = false;
    ViewMode viewMode = ViewMode::Render;
    bool autoSolidForMissingTextures = false;
    bool viewWheelOpen = false;
    float viewWheelCenterX = 0.0f;
    float viewWheelCenterY = 0.0f;
    bool showCollision = true;
    bool showEffects2D = true;
    bool showGrid = true;
    bool backfaceCulling = false;

    bool viewportHovered = false;
    int viewportPixelX = 0;
    int viewportPixelY = 0;
    int viewportPixelWidth = 1;
    int viewportPixelHeight = 1;

    float pendingScroll = 0.0f;
    std::string statusText = "Ready";

    double lastCursorX = 0.0;
    double lastCursorY = 0.0;
    bool firstCursorSample = true;

    bool selectedExportCollisionWarningOpen = false;
    bool selectedExportRequested = false;
    bool selectedExportCollisionContinuePending = false;
    bool selectedExportTextureWarningOpen = false;
    bool exportNameShorteningReportOpen = false;
    std::size_t exportFrameNamesShortened = 0;
    std::size_t exportTextureNamesShortened = 0;

    bool sampOmpErrorListPopupOpen = false;
    bool aboutPopupOpen = false;
    bool catastrophicErrorOpen = false;
    bool catastrophicErrorPopupRequested = false;
    std::string catastrophicErrorDetails;
    bool exitSafetyPopupOpen = false;
    bool forceExitRequested = false;
    bool importTxdNoDffErrorOpen = false;
    bool groupExportCollisionWarningOpen = false;
    bool groupExportCollisionReviewVisible = false;
    bool groupExportCollisionContinuePending = false;
    std::vector<std::size_t> groupExportNoCollisionIndices;
    bool groupExportTextureWarningOpen = false;
    bool groupExportContinuePending = false;
    std::vector<std::size_t> groupExportTextureWarningIndices;

    int groupExportVertexColorReviewStage = 0;
    std::vector<std::size_t> groupExportVertexColorReviewIndices;
};
