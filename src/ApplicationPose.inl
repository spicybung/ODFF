#pragma once

bool Application::CanImportIfp() const
{
    const auto* document = SelectedDocument();
    return document && PedPose::Compatible(*document);
}

void Application::OpenIfp(const std::filesystem::path& path)
{
    if (path.empty())
    {
        return;
    }
    if (!CanImportIfp())
    {
        SetStatus("Select a ped model before importing an IFP.");
        return;
    }
    std::string error;
    if (!Ifp::Load(path, animations, error))
    {
        ShowFileError(error);
        return;
    }
    ifpName = path.filename().u8string();
    animationSearch.fill(0);
    clipIndex = 0;
    poseFrame = 0;
    poseOpen = true;
    posePreview = true;
    posePlaying = false;
    poseTarget = nullptr;
    for (size_t i = 0; i < animations.size(); ++i)
    {
        if (LowerAscii(animations[i].name) == "floor_hit_f")
        {
            clipIndex = i;
            poseFrame = animations[i].last;
            break;
        }
    }
}

void Application::ApplyPose(bool all, bool restore)
{
    size_t changed = 0, skipped = 0;
    std::string failure;
    for (size_t index = 0; index < documents.size(); ++index)
    {
        if (!all && index != selectedIndex)
        {
            continue;
        }
        auto& document = *documents[index];
        if (!EnsureDocumentLoaded(index) || !PedPose::Compatible(document) ||
            (restore && document.beforePose.empty()))
        {
            ++skipped;
            continue;
        }
        std::string error;
        const bool ok = restore
                            ? PedPose::Restore(document, error)
                            : PedPose::Apply(document, animations[clipIndex], poseFrame, groundPose, error);
        if (!ok)
        {
            if (failure.empty())
            {
                failure = document.displayName + " - " + error;
            }
            ++skipped;
            continue;
        }
        document.vertexPaintMode = false;
        ++changed;
    }
    posePlaying = false;
    if (changed)
    {
        projectDirty = true;
        vertexEditor = {};
        posePreview = false;
        poseTarget = nullptr;
        if (auto* current = SelectedDocument())
        {
            camera.Frame(current->model.bounds);
        }
    }
    SetStatus(std::string(restore ? "Restored " : "Posed ") + std::to_string(changed) + " models. Skipped " +
              std::to_string(skipped) + ".");
    if (!failure.empty())
    {
        ShowFileError(failure);
    }
}

void Application::DrawPose()
{
    if (!poseOpen || animations.empty())
    {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(395, 385), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 406, 72), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Ped poses", &poseOpen))
    {
        ImGui::End();
        return;
    }
    ImGui::Text("%s   %zu animations", ifpName.c_str(), animations.size());
    ImGui::InputTextWithHint("##filter", "Find animation", animationSearch.data(), animationSearch.size());
    bool fit = false;
    if (ImGui::BeginCombo("Animation", animations[clipIndex].name.c_str()))
    {
        const std::string filter = LowerAscii(animationSearch.data());
        for (size_t i = 0; i < animations.size(); ++i)
        {
            if (LowerAscii(animations[i].name).find(filter) == std::string::npos)
            {
                continue;
            }
            ImGui::PushID(int(i));
            if (ImGui::Selectable(animations[i].name.c_str(), i == clipIndex))
            {
                clipIndex = i;
                poseFrame = 0;
                posePreview = true;
                posePlaying = false;
                fit = true;
            }
            if (i == clipIndex)
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button("Face down"))
    {
        const auto found = std::find_if(animations.begin(), animations.end(), [](const Ifp::Clip& clip) {
            return LowerAscii(clip.name) == "floor_hit_f";
        });
        if (found == animations.end())
        {
            ShowFileError("This IFP has no FLOOR_hit_f animation. Open the San Andreas ped.ifp.");
        }
        else
        {
            clipIndex = found - animations.begin();
            poseFrame = found->last;
            posePreview = true;
            groundPose = true;
            posePlaying = false;
            fit = true;
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("Place on ground", &groundPose);
    const auto& clip = animations[clipIndex];
    if (ImGui::SliderInt("Frame", &poseFrame, 0, clip.last, "%d", ImGuiSliderFlags_AlwaysClamp))
    {
        posePreview = true;
        posePlaying = false;
    }
    const auto step = [&](int amount) {
        poseFrame = std::clamp(poseFrame + amount, 0, clip.last);
        posePlaying = false;
        posePreview = true;
    };
    const bool keys = !ImGui::GetIO().WantTextInput && (viewportHovered || ImGui::IsWindowFocused());
    if (ImGui::Button("Previous") || (keys && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)))
    {
        step(-1);
    }
    ImGui::SameLine();
    if (ImGui::Button(posePlaying ? "Pause" : "Play"))
    {
        posePlaying = !posePlaying;
        posePreview = true;
        poseTime = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button("Next") || (keys && ImGui::IsKeyPressed(ImGuiKey_RightArrow)))
    {
        step(1);
    }
    ImGui::SameLine();
    if (ImGui::Button("Last"))
    {
        step(clip.last);
    }
    if (posePlaying)
    {
        poseTime += ImGui::GetIO().DeltaTime * 30;
        poseFrame = (poseFrame + int(poseTime)) % (clip.last + 1);
        poseTime -= int(poseTime);
    }
    if (ImGui::Checkbox("Preview", &posePreview))
    {
        posePlaying = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Fit view"))
    {
        fit = true;
    }
    auto* current = SelectedDocument();
    const bool compatible = current && PedPose::Compatible(*current);
    const bool editing = vertexEditor.move.enabled || (current && current->vertexPaintMode);
    if (!compatible)
    {
        ImGui::TextWrapped("Select a ped DFF with a skeleton.");
    }
    if (editing)
    {
        ImGui::TextWrapped("Finish vertex editing to preview or apply a pose.");
    }
    if (posePreview && compatible && !editing)
    {
        std::string error;
        if (PedPose::Preview(*current, clip, poseFrame, groundPose, posed.model, error))
        {
            if (fit || poseTarget != current)
            {
                camera.Frame(posed.model.bounds);
            }
            poseTarget = current;
            posed.showNightVertexColors = current->showNightVertexColors;
            posed.dynamicLighting = current->dynamicLighting;
        }
        else
        {
            poseTarget = nullptr;
            ImGui::TextWrapped("%s", error.c_str());
        }
    }
    else
    {
        poseTarget = nullptr;
    }
    ImGui::Separator();
    ImGui::TextWrapped("Apply creates a fixed object. Export to a new file to keep the original ped.");
    ImGui::BeginDisabled(editing);
    ImGui::BeginDisabled(!compatible);
    if (ImGui::Button("Apply to selected"))
    {
        ApplyPose(false, false);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Apply to all peds"))
    {
        ApplyPose(true, false);
    }
    ImGui::BeginDisabled(!current || current->beforePose.empty());
    if (ImGui::Button("Restore selected"))
    {
        ApplyPose(false, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Restore all peds"))
    {
        ApplyPose(true, true);
    }
    ImGui::EndDisabled();
    ImGui::End();
}
