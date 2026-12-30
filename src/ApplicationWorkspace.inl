#pragma once

void Application::OpenStartupFiles(const std::vector<std::filesystem::path>& paths)
{
    std::vector<std::filesystem::path> models;
    std::filesystem::path dictionary;
    std::filesystem::path animation;
    for (const auto& path : paths)
    {
        const std::string extension = LowerAscii(path.extension().u8string());
        if (extension == ".ifp")
        {
            animation = path;
        }
        else if (extension == ".odff")
        {
            OpenProject(path);
        }
        else if (extension == ".dff" || extension == ".col3" || extension == ".col")
        {
            models.push_back(path);
        }
        else if (extension == ".txd")
        {
            dictionary = path;
        }
    }
    if (!models.empty())
    {
        LoadDffPaths(models, documents.empty());
    }
    if (!animation.empty())
    {
        OpenIfp(animation);
    }
    if (!dictionary.empty())
    {
        LoadTxd(dictionary);
        textureEditorOpen = true;
    }
}

bool Application::HasWorkspaceChanges() const
{
    return projectDirty || (projectPath.empty() && (txdModified || !UnsavedDocumentNames().empty()));
}

void Application::ShowFileError(std::string message)
{
    fileError = std::move(message);
    fileErrorRequested = true;
    SetStatus(fileError);
}

void Application::DrawFileError()
{
    if (fileErrorRequested)
    {
        ImGui::OpenPopup("File Error");
        fileErrorRequested = false;
    }
    ImGui::SetNextWindowSize(ImVec2(660.0f, 380.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("File Error"))
    {
        ImGui::BeginChild("ErrorDetails", ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing()), true);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(fileError.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
        {
            ImGui::CloseCurrentPopup();
            if (pendingWorkspaceAction != WorkspaceAction::None)
            {
                workspaceSafetyRequested = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Copy Details"))
        {
            ImGui::SetClipboardText(fileError.c_str());
        }
        ImGui::EndPopup();
    }
}

bool Application::SaveProject(bool saveAs)
{
    std::filesystem::path destination = projectPath;
    if (saveAs || destination.empty())
    {
        destination = FileDialog::SaveProjectFile(destination.empty() ? "project.odff"
                                                                      : destination.filename().u8string());
    }
    if (destination.empty())
    {
        return false;
    }

    OdffProject project;
    project.documents.reserve(documents.size());
    std::size_t unavailableModels = 0;
    for (std::size_t index = 0; index < documents.size(); ++index)
    {
        if (!EnsureDocumentLoaded(index))
        {
            ++unavailableModels;
        }
        project.documents.push_back(*documents[index]);
    }
    project.txd = txd;
    project.effectPreview = effectPreview;
    project.txdModified = txdModified;
    project.selectedIndex = selectedIndex;
    project.groupOpen = dffGroupOpen;
    project.viewMode = static_cast<int>(viewMode);
    project.showCollision = showCollision;
    project.showEffects = showEffects2D;
    project.showGrid = showGrid;
    project.collisionMode = static_cast<int>(collisionMode);
    project.cameraTarget = camera.target;
    project.cameraYaw = camera.yaw;
    project.cameraPitch = camera.pitch;
    project.cameraRoll = camera.roll;
    project.cameraDistance = camera.distance;
    std::string error;
    if (!ProjectFile::Save(destination, project, error))
    {
        ShowFileError("Could not save project: " + error);
        return false;
    }
    projectPath = destination;
    projectDirty = false;
    for (const auto& document : documents)
    {
        document->residentProjectData = true;
    }
    SetStatus("Saved project: " + destination.u8string() +
              (unavailableModels == 0
                   ? ""
                   : " (" + std::to_string(unavailableModels) + " unavailable model(s) retained)"));
    return true;
}

bool Application::OpenProject(const std::filesystem::path& path)
{
    OdffProject project;
    std::string error;
    if (!ProjectFile::Load(path, project, error))
    {
        ShowFileError("Could not open project: " + error);
        return false;
    }
    std::vector<std::unique_ptr<ModelDocument>> restored;
    restored.reserve(project.documents.size());
    for (ModelDocument& document : project.documents)
    {
        restored.push_back(std::make_unique<ModelDocument>(std::move(document)));
    }
    documents = std::move(restored);
    mapData = {};
    selectedIndex = project.selectedIndex;
    dffGroupOpen = project.groupOpen;
    txd = std::move(project.txd);
    effectPreview = project.effectPreview;
    txdModified = project.txdModified;
    txdManuallyImported = true;
    viewMode = static_cast<ViewMode>(project.viewMode);
    wireframe = viewMode == ViewMode::Wireframe;
    autoSolidForMissingTextures = false;
    showCollision = project.showCollision;
    showEffects2D = project.showEffects;
    showGrid = project.showGrid;
    collisionMode = static_cast<CollisionMode>(project.collisionMode);
    camera.target = project.cameraTarget;
    camera.yaw = project.cameraYaw;
    camera.pitch = project.cameraPitch;
    camera.roll = project.cameraRoll;
    camera.distance = project.cameraDistance;
    projectPath = path;
    projectDirty = false;
    vertexEditor = {};
    textureUndo.reset();
    SelectTexture(0);
    renderer.InvalidateTextures();
    SetStatus("Opened project: " + path.filename().u8string());
    return true;
}

void Application::RequestWorkspaceAction(WorkspaceAction action,
                                         const std::vector<std::filesystem::path>& paths)
{
    if (pendingWorkspaceAction != WorkspaceAction::None)
    {
        return;
    }
    pendingWorkspaceAction = action;
    pendingWorkspacePaths = paths;
    const bool hasChanges = action == WorkspaceAction::ImportTxd ? txdModified : HasWorkspaceChanges();
    if (hasChanges)
    {
        workspaceSafetyRequested = true;
    }
    else
    {
        executeWorkspaceActionPending = true;
    }
}

void Application::ExecuteWorkspaceAction()
{
    const WorkspaceAction action = pendingWorkspaceAction;
    const auto paths = std::move(pendingWorkspacePaths);
    const auto droppedDictionary = std::move(pendingDropTxd);
    pendingDropTxd.clear();
    const auto animation = std::move(pendingDropIfp);
    pendingDropIfp.clear();
    pendingWorkspaceAction = WorkspaceAction::None;
    pendingWorkspacePaths.clear();
    switch (action)
    {
    case WorkspaceAction::NewProject:
        documents.clear();
        mapData = {};
        selectedIndex = 0;
        dffGroupOpen = false;
        txd = {};
        txdModified = false;
        txdManuallyImported = false;
        projectPath.clear();
        projectDirty = false;
        vertexEditor = {};
        textureUndo.reset();
        SelectTexture(0);
        renderer.InvalidateTextures();
        camera = {};
        effectPreview = {};
        SetStatus("New project");
        break;
    case WorkspaceAction::OpenProject:
        if (!paths.empty() && OpenProject(paths.front()) && !animation.empty())
        {
            OpenIfp(animation);
        }
        break;
    case WorkspaceAction::OpenDff:
        if (LoadDffPaths(paths, true))
        {
            if (!droppedDictionary.empty())
            {
                LoadTxd(droppedDictionary);
            }
            if (!animation.empty())
            {
                OpenIfp(animation);
            }
        }
        break;
    case WorkspaceAction::OpenFolder:
        if (!paths.empty())
        {
            LoadDffFolder(paths.front());
        }
        break;
    case WorkspaceAction::ImportTxd:
        if (!paths.empty())
        {
            LoadTxd(paths.front());
        }
        break;
    case WorkspaceAction::None:
        break;
    }
}

void Application::DrawWorkspaceSafety()
{
    if (workspaceSafetyRequested)
    {
        ImGui::OpenPopup("Unsaved Project");
        workspaceSafetyRequested = false;
    }
    if (!ImGui::BeginPopupModal("Unsaved Project", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }
    ImGui::TextUnformatted("Save the current project before continuing?");
    ImGui::Spacing();
    if (ImGui::Button("Save Project", ImVec2(130.0f, 0.0f)) && SaveProject(false))
    {
        ImGui::CloseCurrentPopup();
        executeWorkspaceActionPending = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard", ImVec2(110.0f, 0.0f)))
    {
        ImGui::CloseCurrentPopup();
        executeWorkspaceActionPending = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f)))
    {
        pendingWorkspaceAction = WorkspaceAction::None;
        pendingWorkspacePaths.clear();
        pendingDropTxd.clear();
        pendingDropIfp.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::RenameModelTextureReferences(const std::string& oldName, const std::string& newName)
{
    const std::string oldKey = NormalizeTextureName(oldName);
    for (const auto& document : documents)
    {
        if (!document->loaded)
        {
            continue;
        }
        bool changed = false;
        for (Geometry& geometry : document->model.geometries)
        {
            for (MaterialInfo& material : geometry.materials)
            {
                for (std::string* name : {&material.textureName, &material.maskName})
                {
                    if (NormalizeTextureName(*name) != oldKey)
                    {
                        continue;
                    }
                    bool updated = false;
                    for (auto& change : document->textureNameChanges)
                    {
                        if (NormalizeTextureName(change.second) == oldKey)
                        {
                            change.second = newName;
                            updated = true;
                        }
                    }
                    if (!updated)
                    {
                        document->textureNameChanges.emplace_back(*name, newName);
                    }
                    *name = newName;
                    changed = true;
                }
            }
        }
        if (changed)
        {
            document->materialStateModified = true;
            document->hasUnsavedChanges = true;
            projectDirty = true;
        }
    }
}

void Application::RememberMaterialReferences(const std::string& name)
{
    textureReferenceUndo.clear();
    const std::string key = NormalizeTextureName(name);
    for (const auto& document : documents)
    {
        DocumentTextureUndo previous;
        previous.document = document.get();
        previous.materialStateModified = document->materialStateModified;
        previous.textureNameChanges = document->textureNameChanges;
        for (std::size_t geometryIndex = 0; geometryIndex < document->model.geometries.size();
             ++geometryIndex)
        {
            const auto& materials = document->model.geometries[geometryIndex].materials;
            for (std::size_t materialIndex = 0; materialIndex < materials.size(); ++materialIndex)
            {
                const auto& material = materials[materialIndex];
                if (NormalizeTextureName(material.textureName) == key ||
                    NormalizeTextureName(material.maskName) == key)
                {
                    previous.materials.push_back(
                        {geometryIndex, materialIndex, material.textureName, material.maskName});
                }
            }
        }
        if (!previous.materials.empty())
        {
            textureReferenceUndo.push_back(std::move(previous));
        }
    }
}
