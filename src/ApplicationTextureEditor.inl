#pragma once
void Application::ReleasePreview()
{
    if (!texturePreviewId)
    {
        return;
    }
#ifdef ODFF_DX9
    texturePreviewId->Release();
#else
    glDeleteTextures(1, &texturePreviewId);
#endif
    texturePreviewId = 0;
}

void Application::SelectTexture(std::size_t index)
{
    selectedTextureIndex = txd.textures.empty() ? 0 : std::min(index, txd.textures.size() - 1);
    textureNameInput.fill(0);
    texturePreviewMip = 0;
    texturePreviewDirty = true;
    if (!txd.textures.empty())
    {
        const TxdTextureInfo& texture = txd.textures[selectedTextureIndex];
        std::memcpy(textureNameInput.data(), texture.name.data(),
                    std::min(texture.name.size(), textureNameInput.size() - 1));
        textureResizeWidth = texture.width;
        textureResizeHeight = texture.height;
    }
}

void Application::RememberTextureEdit()
{
    textureUndo = std::make_unique<TxdData>(txd);
    textureReferenceUndo.clear();
}

void Application::TextureChanged()
{
    txdModified = true;
    projectDirty = true;
    texturePreviewDirty = true;
    renderer.InvalidateTextures();
    UpdateViewModeForTextureAvailability();
}

bool Application::SaveTxd()
{
    const auto path = FileDialog::SaveTxdFile(txd.sourcePath.empty() ? "textures.txd"
                                                                     : txd.sourcePath.filename().u8string());
    if (path.empty())
    {
        return false;
    }
    std::string error;
    if (!TxdReader::Save(txd, path, error))
    {
        ShowFileError("Could not export TXD: " + error);
        return false;
    }
    txdModified = false;
    projectDirty = true;
    SetStatus("Exported TXD: " + path.u8string());
    return true;
}

void Application::RefreshTexturePreview()
{
    if (!texturePreviewDirty)
    {
        return;
    }
    texturePreviewDirty = false;
    ReleasePreview();
    if (selectedTextureIndex >= txd.textures.size())
    {
        return;
    }
    const TxdTextureInfo& texture = txd.textures[selectedTextureIndex];
    if (texture.mipLevels.empty())
    {
        return;
    }
    texturePreviewMip = std::clamp(texturePreviewMip, 0, static_cast<int>(texture.mipLevels.size()) - 1);
    const TxdMipLevel& mip = texture.mipLevels[static_cast<std::size_t>(texturePreviewMip)];
    if (mip.width == 0 || mip.height == 0 ||
        mip.rgbaPixels.size() != static_cast<std::size_t>(mip.width) * mip.height * 4u)
    {
        return;
    }
    std::vector<std::uint8_t> pixels = mip.rgbaPixels;
    if (texturePreviewChannel != 0)
    {
        for (std::size_t offset = 0; offset < pixels.size(); offset += 4)
        {
            if (texturePreviewChannel == 2)
            {
                pixels[offset] = pixels[offset + 3];
                pixels[offset + 1] = pixels[offset + 3];
                pixels[offset + 2] = pixels[offset + 3];
            }
            pixels[offset + 3] = 255;
        }
    }
#ifdef ODFF_DX9
    texturePreviewId = renderer.CreatePreview(mip.width, mip.height, pixels);
#else
    GLint previousTexture = 0;
    GLint previousAlignment = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);
    glGenTextures(1, &texturePreviewId);
    glBindTexture(GL_TEXTURE_2D, texturePreviewId);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    constexpr GLint clampToEdge = 0x812F;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clampToEdge);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampToEdge);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, mip.width, mip.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 pixels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousTexture));
#endif
}

void Application::DrawTextureEditor()
{
    if (!textureEditorOpen)
    {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(1040.0f, 660.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(760.0f, 420.0f), ImVec2(FLT_MAX, FLT_MAX));
    if (!ImGui::Begin("TXD Editor", &textureEditorOpen))
    {
        ImGui::End();
        return;
    }
    auto tooltip = [](const char* text) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        {
            ImGui::SetTooltip("%s", text);
        }
    };
    if (ImGui::Button("Import TXD"))
    {
        const auto path = FileDialog::OpenTxdFile();
        if (!path.empty())
        {
            RequestWorkspaceAction(WorkspaceAction::ImportTxd, {path});
        }
    }
    tooltip("Open a texture dictionary for previewing and editing. A DFF is optional here.");
    ImGui::SameLine();
    if (ImGui::Button("Export TXD"))
    {
        SaveTxd();
    }
    ImGui::SameLine();
    if (ImGui::Button("Add Image"))
    {
        const auto path = FileDialog::OpenImageFile();
        if (!path.empty())
        {
            TxdMipLevel image;
            std::string error;
            TxdTextureInfo added;
            std::string baseName = path.stem().u8string();
            if (baseName.empty())
            {
                baseName = "texture";
            }
            if (baseName.size() > 22)
            {
                std::size_t length = 22;
                while (length > 0 && (static_cast<unsigned char>(baseName[length]) & 0xC0u) == 0x80u)
                {
                    --length;
                }
                baseName.resize(length);
            }
            added.name = baseName;
            unsigned int suffix = 1;
            auto exists = [&](const std::string& name) {
                return std::any_of(txd.textures.begin(), txd.textures.end(), [&](const TxdTextureInfo& item) {
                    return NormalizeTextureName(item.name) == NormalizeTextureName(name);
                });
            };
            while (exists(added.name))
            {
                const std::string ending = "_" + std::to_string(suffix++);
                std::size_t length = std::min(baseName.size(), 22u - ending.size());
                while (length > 0 && length < baseName.size() &&
                       (static_cast<unsigned char>(baseName[length]) & 0xC0u) == 0x80u)
                {
                    --length;
                }
                added.name = baseName.substr(0, length) + ending;
            }
            if (!TxdReader::LoadImageFile(path, image, error) ||
                !TxdReader::ReplaceImage(added, image, error))
            {
                ShowFileError(error);
            }
            else
            {
                RememberTextureEdit();
                txd.textures.push_back(std::move(added));
                SelectTexture(txd.textures.size() - 1);
                TextureChanged();
            }
        }
    }
    tooltip("Add a PNG, BMP or TGA image as a new texture.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!textureUndo);
    if (ImGui::Button("Undo TXD Edit"))
    {
        for (const DocumentTextureUndo& previous : textureReferenceUndo)
        {
            const bool stillOpen = std::any_of(documents.begin(), documents.end(),
                                               [&](const std::unique_ptr<ModelDocument>& document) {
                                                   return document.get() == previous.document;
                                               });
            if (!stillOpen)
            {
                continue;
            }
            ModelDocument& document = *previous.document;
            for (const MaterialReferenceUndo& reference : previous.materials)
            {
                if (reference.geometry >= document.model.geometries.size())
                {
                    continue;
                }
                auto& materials = document.model.geometries[reference.geometry].materials;
                if (reference.material >= materials.size())
                {
                    continue;
                }
                materials[reference.material].textureName = reference.textureName;
                materials[reference.material].maskName = reference.maskName;
            }
            document.textureNameChanges = previous.textureNameChanges;
            document.materialStateModified = previous.materialStateModified;
            document.hasUnsavedChanges = true;
        }
        textureReferenceUndo.clear();
        txd = std::move(*textureUndo);
        textureUndo.reset();
        SelectTexture(selectedTextureIndex);
        TextureChanged();
    }
    ImGui::EndDisabled();
    if (!txd.sourcePath.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s", txd.sourcePath.filename().u8string().c_str(), txdModified ? " *" : "");
    }
    ImGui::Separator();
    ImGui::BeginChild("TextureNames", ImVec2(190.0f, 0.0f), true);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##texture-search", "Search textures", textureSearch.data(),
                             textureSearch.size());
    const std::string filter = LowerAscii(textureSearch.data());
    for (std::size_t index = 0; index < txd.textures.size(); ++index)
    {
        const auto& item = txd.textures[index];
        if (!filter.empty() && LowerAscii(item.name).find(filter) == std::string::npos)
        {
            continue;
        }
        ImGui::PushID(static_cast<int>(index));
        if (ImGui::Selectable(item.name.c_str(), selectedTextureIndex == index))
        {
            SelectTexture(index);
        }
        if (!item.decodeError.empty())
        {
            tooltip(item.decodeError.c_str());
        }
        ImGui::PopID();
    }
    if (txd.textures.empty())
    {
        ImGui::TextDisabled("No textures.");
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("TexturePreview", ImVec2(-280.0f, 0.0f), true, ImGuiWindowFlags_HorizontalScrollbar);
    if (selectedTextureIndex >= txd.textures.size())
    {
        ImGui::TextDisabled("Import a TXD or add an image.");
        ImGui::EndChild();
        ImGui::End();
        return;
    }
    TxdTextureInfo& texture = txd.textures[selectedTextureIndex];
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::Combo("##preview-channel", &texturePreviewChannel, "RGBA\0RGB\0Alpha\0"))
    {
        texturePreviewDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Fit", &texturePreviewFit))
    {
        texturePreviewZoom = 1.0f;
    }
    if (!texturePreviewFit)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.0f);
        ImGui::SliderFloat("Zoom", &texturePreviewZoom, 0.1f, 8.0f, "%.1fx");
    }
    if (texture.mipLevels.size() > 1)
    {
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::SliderInt("Mip", &texturePreviewMip, 0, static_cast<int>(texture.mipLevels.size()) - 1))
        {
            texturePreviewDirty = true;
        }
    }
    RefreshTexturePreview();
    if (texturePreviewId != 0)
    {
        const TxdMipLevel& mip = texture.mipLevels[static_cast<std::size_t>(texturePreviewMip)];
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float scale = texturePreviewFit ? std::max(0.01f, std::min((available.x - 4.0f) / mip.width,
                                                                         (available.y - 4.0f) / mip.height))
                                              : texturePreviewZoom;
        const ImVec2 size(mip.width * scale, mip.height * scale);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 clipMin = draw->GetClipRectMin();
        const ImVec2 clipMax = draw->GetClipRectMax();
        for (float y = std::max(origin.y, clipMin.y); y < std::min(origin.y + size.y, clipMax.y); y += 16.0f)
        {
            for (float x = std::max(origin.x, clipMin.x); x < std::min(origin.x + size.x, clipMax.x);
                 x += 16.0f)
            {
                const int parity =
                    (static_cast<int>((x - origin.x) / 16.0f) + static_cast<int>((y - origin.y) / 16.0f)) & 1;
                draw->AddRectFilled(
                    ImVec2(x, y),
                    ImVec2(std::min(x + 16.0f, origin.x + size.x), std::min(y + 16.0f, origin.y + size.y)),
                    parity ? IM_COL32(65, 65, 65, 255) : IM_COL32(105, 105, 105, 255));
            }
        }
        ImGui::Image((ImTextureID)(intptr_t)texturePreviewId, size);
        if (ImGui::IsItemHovered())
        {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const int x = std::clamp(static_cast<int>((mouse.x - origin.x) / scale), 0,
                                     static_cast<int>(mip.width) - 1);
            const int y = std::clamp(static_cast<int>((mouse.y - origin.y) / scale), 0,
                                     static_cast<int>(mip.height) - 1);
            const std::size_t offset = (static_cast<std::size_t>(y) * mip.width + x) * 4;
            ImGui::SetTooltip("%d, %d\nRGBA: %u, %u, %u, %u", x, y, mip.rgbaPixels[offset],
                              mip.rgbaPixels[offset + 1], mip.rgbaPixels[offset + 2],
                              mip.rgbaPixels[offset + 3]);
        }
    }
    else
    {
        ImGui::TextWrapped("%s", texture.decodeError.empty() ? "This texture has no decoded image."
                                                             : texture.decodeError.c_str());
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("TextureControls", ImVec2(0.0f, 0.0f), true);
    ImGui::Text("%u x %u | %zu mip(s)", texture.width, texture.height, texture.mipLevels.size());
    ImGui::Text("Platform: %u", texture.platformId);
    ImGui::TextWrapped("%s", texture.sampCompatibility.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##texture-name", textureNameInput.data(), textureNameInput.size());
    if (ImGui::Button("Rename"))
    {
        const std::string newName = textureNameInput.data();
        std::string error;
        bool modelsReady = true;
        for (std::size_t index = 0; index < documents.size(); ++index)
        {
            if (!EnsureDocumentLoaded(index))
            {
                error = "Could not update material references in " + documents[index]->displayName;
                modelsReady = false;
                break;
            }
        }
        TxdData changed = txd;
        if (newName.size() > 22)
        {
            error = "Texture names must fit in 22 bytes for DFF export.";
        }
        if (!modelsReady || !error.empty() ||
            !TxdReader::RenameTexture(changed, selectedTextureIndex, newName, error))
        {
            ShowFileError(error);
        }
        else
        {
            const std::string previousName = texture.name;
            RememberTextureEdit();
            RememberMaterialReferences(previousName);
            txd = std::move(changed);
            RenameModelTextureReferences(previousName, newName);
            SelectTexture(selectedTextureIndex);
            TextureChanged();
        }
        ImGui::EndChild();
        ImGui::End();
        return;
    }
    tooltip("Rename the texture and update matching DFF material references. Up to 22 bytes.");
    ImGui::SameLine();
    if (ImGui::Button("Remove"))
    {
        RememberTextureEdit();
        txd.textures.erase(txd.textures.begin() + static_cast<std::ptrdiff_t>(selectedTextureIndex));
        SelectTexture(selectedTextureIndex);
        TextureChanged();
        ImGui::EndChild();
        ImGui::End();
        return;
    }
    if (ImGui::Button("Replace Image"))
    {
        const auto path = FileDialog::OpenImageFile();
        if (!path.empty())
        {
            TxdMipLevel image;
            TxdTextureInfo changed = texture;
            std::string error;
            if (!TxdReader::LoadImageFile(path, image, error) ||
                !TxdReader::ReplaceImage(changed, image, error))
            {
                ShowFileError(error);
            }
            else
            {
                RememberTextureEdit();
                texture = std::move(changed);
                SelectTexture(selectedTextureIndex);
                TextureChanged();
            }
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(texture.mipLevels.empty());
    if (ImGui::Button("Export Image"))
    {
        const auto path = FileDialog::SaveImageFile(texture.name + ".png");
        std::string error;
        if (!path.empty() && !TxdReader::SaveImage(texture.mipLevels.front(), path, error))
        {
            ShowFileError(error);
        }
    }
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::BeginDisabled(texture.mipLevels.empty());
    auto applyEdit = [&](auto operation) {
        TxdTextureInfo changed = texture;
        std::string error;
        if (!operation(changed, error))
        {
            ShowFileError(error);
        }
        else
        {
            RememberTextureEdit();
            texture = std::move(changed);
            SelectTexture(selectedTextureIndex);
            TextureChanged();
        }
    };
    ImGui::SetNextItemWidth(110.0f);
    ImGui::InputInt("Width", &textureResizeWidth);
    ImGui::SetNextItemWidth(110.0f);
    ImGui::InputInt("Height", &textureResizeHeight);
    if (ImGui::Button("Resize"))
    {
        if (textureResizeWidth < 1 || textureResizeHeight < 1 || textureResizeWidth > 65535 ||
            textureResizeHeight > 65535)
        {
            ShowFileError("Texture dimensions are outside the supported range.");
        }
        else
        {
            applyEdit([&](TxdTextureInfo& changed, std::string& error) {
                return TxdReader::Resize(changed, static_cast<std::uint16_t>(textureResizeWidth),
                                         static_cast<std::uint16_t>(textureResizeHeight), error);
            });
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Mipmaps"))
    {
        applyEdit([](TxdTextureInfo& changed, std::string& error) {
            return TxdReader::GenerateMipmaps(changed, error);
        });
    }
    tooltip("Rebuild the mip chain down to 1 x 1.");
    if (ImGui::Button("Flip X"))
    {
        applyEdit([](TxdTextureInfo& changed, std::string& error) {
            return TxdReader::Flip(changed, true, error);
        });
    }
    ImGui::SameLine();
    if (ImGui::Button("Flip Y"))
    {
        applyEdit([](TxdTextureInfo& changed, std::string& error) {
            return TxdReader::Flip(changed, false, error);
        });
    }
    ImGui::SameLine();
    if (ImGui::Button("Opaque"))
    {
        applyEdit(
            [](TxdTextureInfo& changed, std::string& error) { return TxdReader::SetOpaque(changed, error); });
    }
    tooltip("Set every pixel alpha to 255.");
    ImGui::ColorEdit4("Tint", textureTint.data(),
                      ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_PickerHueWheel);
    if (ImGui::Button("Apply Tint"))
    {
        applyEdit([&](TxdTextureInfo& changed, std::string& error) {
            return TxdReader::Tint(changed, textureTint, error);
        });
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    ImGui::End();
}
