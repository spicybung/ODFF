#pragma once

void Application::ImportMap()
{
    MapExport::Map next;
    std::string error;
    if (!MapExport::Load(iplPath, ideFolder, next, error))
    {
        ShowFileError(error);
        return;
    }
    std::map<std::string, size_t> order;
    for (const auto& placement : next.placements)
    {
        order.emplace(MapExport::Key(placement.model), order.size());
    }
    auto key = [](const auto& document) { return MapExport::Key(document->sourcePath.stem().u8string()); };
    std::set<std::string> open;
    for (const auto& document : documents)
    {
        if (!document->model.standaloneCol3)
        {
            open.insert(key(document));
        }
    }
    std::vector<std::filesystem::path> add;
    for (const auto& file : next.files)
    {
        if (!open.count(MapExport::Key(file.stem().u8string())))
        {
            add.push_back(file);
        }
    }
    if (!add.empty())
    {
        LoadDffPaths(add, false);
    }
    auto rank = [&](const auto& document) {
        auto it = order.find(key(document));
        if (document->model.standaloneCol3 || document->validationState == ModelValidationState::Failed ||
            it == order.end())
        {
            return order.size();
        }
        return it->second;
    };
    auto* selected = SelectedDocument();
    std::stable_sort(documents.begin(), documents.end(),
                     [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
    if (!documents.empty() && rank(documents.front()) < order.size())
    {
        selectedIndex = 0;
        if (EnsureDocumentLoaded(0))
        {
            camera.Frame(documents[0]->model.bounds);
        }
        vertexEditor = {};
        projectDirty = true;
    }
    else
    {
        for (size_t i = 0; i < documents.size(); ++i)
        {
            if (documents[i].get() == selected)
            {
                selectedIndex = i;
            }
        }
    }
    mapData = std::move(next);
    SetStatus("IPL imported. Matched models are listed first.");
}

void Application::DrawMap()
{
    if (!mapOpen)
    {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(520, 400), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("IPL / Streamer", &mapOpen))
    {
        ImGui::End();
        return;
    }
    if (ImGui::Button("Choose IPL..."))
    {
        auto path = FileDialog::OpenIpl();
        if (!path.empty())
        {
            iplPath = path;
        }
    }
    ImGui::TextWrapped("%s", iplPath.u8string().c_str());
    if (ImGui::Button("IDE folder..."))
    {
        ideFolder = FileDialog::IdeFolder();
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear folder"))
    {
        ideFolder.clear();
    }
    ImGui::TextWrapped("%s", ideFolder.empty() ? "Optional. Subfolders are included."
                                               : ideFolder.u8string().c_str());
    ImGui::BeginDisabled(iplPath.empty());
    if (ImGui::Button("Import IPL"))
    {
        ImportMap();
    }
    ImGui::EndDisabled();
    if (!mapData.placements.empty())
    {
        ImGui::Separator();
        ImGui::TextWrapped("Loaded %s", mapData.source.filename().u8string().c_str());
        ImGui::Text("%zu instances   %zu IDE files   %zu invalid", mapData.placements.size(),
                    mapData.ideFiles, mapData.invalid);
        ImGui::InputInt("First custom ID", &firstModelId);
        ImGui::InputInt("Base ID", &baseModelId);
        ImGui::Checkbox("Use loaded TXD for missing IDE entries", &useSharedTxd);
        std::map<std::string, std::string> models;
        std::set<std::string> duplicates;
        for (const auto& document : documents)
        {
            if (document->validationState == ModelValidationState::Failed || document->model.standaloneCol3)
            {
                continue;
            }
            const auto name = document->sourcePath.stem().u8string();
            if (!models.emplace(MapExport::Key(name), name).second)
            {
                duplicates.insert(name);
            }
        }
        MapExport::Output output;
        std::string error;
        const auto shared = useSharedTxd ? txd.sourcePath.stem().u8string() : std::string{};
        if (!duplicates.empty())
        {
            ImGui::TextWrapped("Duplicate DFF name: %s", duplicates.begin()->c_str());
        }
        else if (!MapExport::Generate(mapData, models, shared, firstModelId, baseModelId, output, error))
        {
            ImGui::TextWrapped("%s", error.c_str());
        }
        else
        {
            ImGui::Text("%zu DFFs   %zu objects   %zu missing models", output.models, output.objects,
                        output.missing.size());
            if (ImGui::Button("Export PWN + artconfig.txt"))
            {
                const auto path = FileDialog::SavePawn(mapData.source.filename().u8string());
                if (!path.empty())
                {
                    const auto config = path.parent_path() / "artconfig.txt";
                    if (!HasExtension(path, ".pwn"))
                    {
                        ShowFileError("Choose a .pwn filename.");
                    }
                    else if (std::filesystem::exists(config))
                    {
                        ShowFileError("artconfig.txt already exists. Choose an empty export folder.");
                    }
                    else if (!OdffFile::WriteAtomically(config, {output.art.begin(), output.art.end()},
                                                        error))
                    {
                        ShowFileError(error);
                    }
                    else if (!OdffFile::WriteAtomically(path, {output.pawn.begin(), output.pawn.end()},
                                                        error))
                    {
                        std::error_code ec;
                        std::filesystem::remove(config, ec);
                        ShowFileError(error);
                    }
                    else
                    {
                        SetStatus("Exported " + path.filename().u8string() + " and artconfig.txt");
                    }
                }
            }
            for (const auto& name : output.missing)
            {
                ImGui::TextDisabled("Skipped %s", name.c_str());
            }
        }
    }
    ImGui::End();
}
