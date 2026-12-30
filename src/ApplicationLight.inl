#pragma once

void Application::CreateLight()
{
    const auto* document = SelectedDocument();
    if (!document || !document->loaded || document->model.standaloneCol3)
    {
        return;
    }
    const auto& bounds = document->model.bounds;
    const float radius = std::max(bounds.Radius(), 0.1f);
    light.position = bounds.Center() + Vec3{0, 0, radius * 0.9f};
    light.range = radius * 4;
    light.source = Radiosity::Source::Both;
    SetStatus("Drag the light to move it. Hold Shift and drag up or down to change depth.");
}

void Application::DrawLight()
{
    auto* current = SelectedDocument();
    if (!current || !current->loaded || current->model.standaloneCol3)
    {
        lightOpen = false;
        lightDragging = false;
        return;
    }
    light.night = Scene::NightWeight(*current, effectPreview) >= 0.5f;
    if (light.source == Radiosity::Source::Model)
    {
        if (ImGui::Button("Create Light"))
        {
            CreateLight();
        }
    }
    else if (ImGui::Button("Remove Light"))
    {
        light.source = Radiosity::Source::Model;
        lightDragging = false;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(vertexEditor.move.enabled || current->vertexPaintMode || lightDragging ||
                         (poseOpen && posePreview && poseTarget == current));
    const bool bake = ImGui::Button("Bake Radiosity");
    ImGui::SameLine();
    ImGui::Checkbox("All models", &bakeAll);
    ImGui::SameLine();
    ImGui::BeginDisabled(!bakeAll && current->beforeBake.empty());
    const bool restore = ImGui::Button("Restore");
    ImGui::EndDisabled();
    if (bake || restore)
    {
        size_t count = 0, skipped = 0;
        for (size_t i = 0; i < documents.size(); ++i)
        {
            if (!bakeAll && i != selectedIndex)
            {
                continue;
            }
            auto& document = *documents[i];
            if (!EnsureDocumentLoaded(i) || document.model.standaloneCol3)
            {
                continue;
            }
            if (restore && document.beforeBake.empty())
            {
                continue;
            }
            const bool night = bake ? light.night : document.bakedNight;
            auto& meshes = document.model.geometries;
            light.spriteRange = std::max(document.model.bounds.Radius(), 0.1f);
            auto colors = bake ? Radiosity::Bake(document.model, light) : std::move(document.beforeBake);
            if (colors.empty() || colors.size() != meshes.size())
            {
                ++skipped;
                continue;
            }
            for (size_t g = 0; g < meshes.size(); ++g)
            {
                auto& mesh = meshes[g];
                auto& layer = night ? mesh.nightColors : mesh.colors;
                if (!bake || !colors[g].empty())
                {
                    layer.swap(colors[g]);
                }
                else
                {
                    colors[g] = layer;
                }
                if (!night)
                {
                    if (layer.empty())
                    {
                        mesh.flags &= ~8u;
                    }
                    else
                    {
                        mesh.flags |= 8u;
                    }
                }
            }
            if (bake)
            {
                document.beforeBake = std::move(colors);
                document.bakedNight = night;
            }
            else
            {
                document.beforeBake.clear();
            }
            document.vertexColorStateModified = true;
            document.hasUnsavedChanges = true;
            document.showNightVertexColors = document.vertexPaintNight = night;
            ++count;
        }
        if (count)
        {
            vertexEditor = {};
            projectDirty = true;
            viewMode = ViewMode::Solid;
            wireframe = false;
            if (effectPreview.useGameTime)
            {
                effectPreview.hour = current->showNightVertexColors ? 0.f : 12.f;
            }
        }
        if (bake && !count && skipped)
        {
            SetStatus("No active lights. Switch Day/Night or click Create Light.");
        }
        else
        {
            SetStatus(std::string(bake ? "Baked " : "Restored ") + std::to_string(count) + " DFFs. Skipped " +
                      std::to_string(skipped) + ".");
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Done"))
    {
        lightOpen = false;
        lightDragging = false;
    }
}

void Application::MoveLight(ImVec2 minimum, ImVec2 maximum)
{
    effectPreview.placedRange = 0;
    if (!lightOpen || light.source == Radiosity::Source::Model)
    {
        return;
    }
    const auto& io = ImGui::GetIO();
    const float height = maximum.y - minimum.y;
    const auto delta = light.position - camera.Position();
    const float depth = Dot(delta, camera.Forward());
    const auto* document = SelectedDocument();
    if (!document || depth < 0.001f || height <= 0 || vertexEditor.move.enabled ||
        document->vertexPaintMode || !ImGui::IsMouseDown(0))
    {
        lightDragging = false;
    }
    else
    {
        const float scale = height / (2 * depth * 0.52056705f);
        const float x = (minimum.x + maximum.x) * 0.5f + Dot(delta, camera.Right()) * scale - io.MousePos.x;
        const float y = (minimum.y + maximum.y) * 0.5f - Dot(delta, camera.Up()) * scale - io.MousePos.y;
        if (viewportHovered && ImGui::IsMouseClicked(0) && x * x + y * y < 256)
        {
            lightDragging = true;
        }
        else if (lightDragging)
        {
            if (io.KeyShift)
            {
                light.position += camera.Forward() * std::max(-depth * 0.8f, -io.MouseDelta.y / scale);
            }
            else
            {
                light.position +=
                    (camera.Right() * io.MouseDelta.x - camera.Up() * io.MouseDelta.y) * (1 / scale);
            }
        }
    }
    if (document && (document->beforeBake.empty() || lightDragging))
    {
        effectPreview.placedPosition = light.position;
        effectPreview.placedRange = light.range;
    }
}

void Application::DrawLightMarker(float left, float top, float right, float bottom)
{
    if (!lightOpen || light.source == Radiosity::Source::Model)
    {
        return;
    }
    const Vec3 delta = light.position - camera.Position();
    const float depth = Dot(delta, camera.Forward());
    if (depth <= 0.001f)
    {
        return;
    }
    const float scale = (bottom - top) / (2 * depth * 0.52056705f);
    const ImVec2 center((left + right) * 0.5f + Dot(delta, camera.Right()) * scale,
                        (top + bottom) * 0.5f - Dot(delta, camera.Up()) * scale);
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({left, top}, {right, bottom}, true);
    const auto color = ImGui::GetColorU32(ImVec4(light.rgb[0], light.rgb[1], light.rgb[2], 1));
    for (int radius = 32; radius > 4; radius -= 3)
    {
        draw->AddCircleFilled(center, float(radius), IM_COL32(255, 211, 124, 16));
    }
    draw->AddCircleFilled(center, 5, color);
    draw->AddCircle(center, 9, color, 24, 1.5f);
    draw->AddText({center.x + 12, center.y - 8}, color, "Light");
    draw->PopClipRect();
}
