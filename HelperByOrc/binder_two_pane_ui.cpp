#include "binder_module_impl.h"

namespace {

float TwoPaneRowHeight() {
    return std::max(ImGui::GetFrameHeight() + ScaleUi(2.0f), ScaleUi(28.0f));
}

float TwoPaneFolderIndent(const int depth, const float availableWidth) {
    return std::clamp(ScaleUi(16.0f) * static_cast<float>(std::max(depth - 1, 0)),
        0.0f, std::max(0.0f, availableWidth));
}

bool TwoPaneKeyboardFocused() {
    return ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)
        && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)
        && ImGui::GetDragDropPayload() == nullptr;
}

bool TwoPaneMouseOverPanel() {
    return ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
}

} // namespace

int BinderModule::Impl::FolderOrderIndex(FolderNode* folder) const {
    if (!folder) {
        return -1;
    }

    const std::vector<ExplorerItem>& items = ItemsForFolder(folder->parent);
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const ExplorerItem& item = items[static_cast<std::size_t>(i)];
        if (item.kind == ExplorerItemKind::Folder && item.key == folder->name) {
            return i;
        }
    }
    return -1;
}

void BinderModule::Impl::CollectTwoPaneFolderRows(
    FolderNode& folder,
    const int depth,
    std::wstring_view filter,
    std::vector<TwoPaneFolderRow>& rows) {
    const std::size_t rowIndex = rows.size();
    rows.push_back({ &folder, depth });

    const bool searchActive = !filter.empty();
    if (searchActive || folder.open) {
        for (const auto& child : folder.children) {
            if (child) {
                CollectTwoPaneFolderRows(*child, depth + 1, filter, rows);
            }
        }
        if (!searchActive && folderInlineEdit.mode == FolderInlineEditMode::Create
            && folderInlineEdit.parent == &folder) {
            rows.push_back({ &folder, depth + 1, true });
        }
    }
    if (searchActive && rows.size() == rowIndex + 1 && !TwoPaneFolderMatchesFilter(folder, filter)) {
        rows.pop_back();
    }
}

void BinderModule::Impl::DrawTwoPaneFolderKeyboardShortcuts(
    const std::vector<TwoPaneFolderRow>& rows,
    const float startY,
    const float rowHeight) {
    if (!TwoPaneKeyboardFocused() || folderInlineEdit.mode != FolderInlineEditMode::None) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !twoPaneFolderSearch.empty()) {
        twoPaneFolderSearch.clear();
        ImGui::ClearActiveID();
        return;
    }

    if (ImGui::GetActiveID() != 0) {
        return;
    }

    const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow);
    const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
    const bool back = ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    const bool remove = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
    const bool rename = ImGui::IsKeyPressed(ImGuiKey_F2, false);
    if (!(up || down || back || enter || remove || rename)) {
        return;
    }

    const auto findFolder = [&](const FolderNode* folder) {
        return std::find_if(rows.begin(), rows.end(), [&](const TwoPaneFolderRow& row) {
            return !row.inlineCreate && row.folder == folder;
        });
    };
    const auto navigate = [&](const int index) {
        FolderNode* folder = rows[static_cast<std::size_t>(index)].folder;
        if (currentFolder == folder) {
            return;
        }
        OpenFolder(folder, false);
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        const float rowY = startY + static_cast<float>(index) * rowHeight;
        if (rowY < window->ClipRect.Min.y || rowY + rowHeight > window->ClipRect.Max.y) {
            ImGui::SetScrollFromPosY(rowY + rowHeight * 0.5f - window->Pos.y, 0.50f);
        }
    };

    const auto selected = findFolder(currentFolder);
    if (up || down) {
        const int last = static_cast<int>(rows.size()) - 1;
        const int next = selected == rows.end()
            ? (up ? last : 0)
            : std::clamp(static_cast<int>(selected - rows.begin()) + (up ? -1 : 1), 0, last);
        navigate(next);
    } else if (back && currentFolder) {
        const auto parent = findFolder(currentFolder->parent);
        if (parent != rows.end()) {
            navigate(static_cast<int>(parent - rows.begin()));
        } else {
            NavigateUp();
        }
    } else if (selected != rows.end() && currentFolder) {
        if (enter && Trim(twoPaneFolderSearch).empty() && !currentFolder->children.empty()) {
            SetFolderOpenState(currentFolder, true);
        } else if (remove && CanDeleteFolder(currentFolder)) {
            folderDeleteTarget = currentFolder;
            folderDeletePopupPending = true;
        } else if (rename) {
            BeginInlineRenameFolder(currentFolder);
        }
    }
}

void BinderModule::Impl::DrawTwoPaneBindKeyboardShortcuts(const std::vector<TwoPaneBindRow>& rows) {
    if (!TwoPaneKeyboardFocused()) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !twoPaneBindSearch.empty()) {
        twoPaneBindSearch.clear();
        ImGui::ClearActiveID();
        return;
    }

    if (ImGui::GetActiveID() != 0) {
        return;
    }

    const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow);
    const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    const bool remove = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) {
        NavigateUp();
        return;
    }
    if (!(up || down || enter || remove) || rows.empty()) {
        return;
    }

    const int selectedIndex = explorerSelection.kind == ExplorerSelectionKind::Bind
        ? FindHotkeyIndexByOrderId(explorerSelection.bindOrderId)
        : selectedBindIndex;
    const auto selected = std::find_if(rows.begin(), rows.end(), [&](const TwoPaneBindRow& row) {
        return row.index == selectedIndex;
    });
    if (up || down) {
        const int last = static_cast<int>(rows.size()) - 1;
        const int next = selected == rows.end()
            ? (up ? last : 0)
            : std::clamp(static_cast<int>(selected - rows.begin()) + (up ? -1 : 1), 0, last);
        SelectExplorerBind(rows[static_cast<std::size_t>(next)].index, true);
    } else if (selected != rows.end()) {
        if (enter) {
            StartEditing(selected->index, false);
        } else if (remove) {
            bindDeleteTarget = selected->index;
            bindDeletePopupPending = true;
        }
    }
}

bool BinderModule::Impl::TwoPaneFolderMatchesFilter(const FolderNode& folder, std::wstring_view filter) const {
    const std::wstring hay = binder_tags::FoldUtf8(folder.name + " " + JoinPath(BuildFolderPath(&folder)));
    return hay.find(filter) != std::wstring::npos;
}

bool BinderModule::Impl::TwoPaneBindMatchesFilter(const HotkeyEntry& hotkey, std::wstring_view filter) const {
    if (filter.empty()) {
        return true;
    }

    const std::wstring hay = binder_tags::FoldUtf8(
        BuildBindDisplayLabel(hotkey) + " "
        + hotkey.command + " "
        + std::to_string(hotkey.number));
    return hay.find(filter) != std::wstring::npos;
}

void BinderModule::Impl::DrawTwoPaneFolderInlineEditRow(FolderNode* parent, const int depth, const int rowIndex) {
    if (folderInlineEdit.mode == FolderInlineEditMode::None) {
        return;
    }
    if (folderInlineEdit.mode == FolderInlineEditMode::Create && folderInlineEdit.parent != parent) {
        return;
    }
    if (folderInlineEdit.mode == FolderInlineEditMode::Rename
        && (!folderInlineEdit.target || folderInlineEdit.target->parent != parent)) {
        return;
    }

    UiSettings& ui = UiSettings::Instance();
    const float rowHeight = TwoPaneRowHeight();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 rowPos = ImGui::GetCursorScreenPos();
    const ImRect rowRect(rowPos, ImVec2(rowPos.x + width, rowPos.y + rowHeight));
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    DrawBinderListRowBackground(drawList, rowRect, rowIndex, true, false);

    const float arrowW = ScaleUi(18.0f);
    const float iconW = ScaleUi(22.0f);
    const float buttonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const ImVec2 buttonSize(buttonSide, buttonSide);
    const float buttonGap = ScaleUi(4.0f);
    const float actionGroupWidth = buttonSide * 2.0f + buttonGap;
    const float actionX = rowRect.Max.x - actionGroupWidth - ScaleUi(4.0f);
    const float inputMaxX = actionX - ScaleUi(6.0f);
    const float iconReserve = arrowW + iconW + ScaleUi(4.0f);
    const float indent = TwoPaneFolderIndent(depth, inputMaxX - rowRect.Min.x - iconReserve - ScaleUi(48.0f));
    const float inputX = std::max(rowRect.Min.x, std::min(rowRect.Min.x + indent + iconReserve, inputMaxX - ScaleUi(48.0f)));
    const float inputY = rowRect.Min.y + std::floor(std::max(0.0f, (rowHeight - ImGui::GetFrameHeight()) * 0.5f));
    const float inputWidth = std::max(1.0f, inputMaxX - inputX);

    if (inputX >= rowRect.Min.x + indent + iconReserve) {
        DrawCenteredIconGlyph(
            drawList,
            ui_icons::Folder,
            ImRect(
                ImVec2(rowRect.Min.x + indent + arrowW, rowRect.Min.y),
                ImVec2(rowRect.Min.x + indent + arrowW + iconW, rowRect.Max.y)),
            ImGui::GetColorU32(BinderListStyleTokens().headerText));
    }

    ImGui::PushID(folderInlineEdit.target ? folderInlineEdit.target->id : (parent ? parent->id : 0));
    ImGui::PushID(folderInlineEdit.mode == FolderInlineEditMode::Create ? "create" : "rename");
    if (folderInlineEdit.focusPending) {
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (rowRect.Min.y < window->ClipRect.Min.y || rowRect.Max.y > window->ClipRect.Max.y) {
            ImGui::SetScrollFromPosY(rowRect.GetCenter().y - window->Pos.y, 0.50f);
        }
        ImGui::SetKeyboardFocusHere();
        folderInlineEdit.focusPending = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(inputX, inputY));
    ImGui::SetNextItemWidth(inputWidth);
    const ImGuiID nameId = ImGui::GetID("##two_pane_folder_name");
    const bool nameWasActive = ImGui::GetActiveID() == nameId;
    const bool escapePressed = nameWasActive && ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, nameId);
    const bool submitted = InputTextString(
        "##two_pane_folder_name",
        folderInlineEdit.name,
        ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue,
        128);
    const bool deactivatedAfterEdit = ImGui::IsItemDeactivatedAfterEdit();

    ImGui::SetCursorScreenPos(ImVec2(
        std::floor(actionX),
        std::floor(rowRect.Min.y + std::max(0.0f, (rowHeight - buttonSide) * 0.5f))));
    const bool saveClicked = BinderListFlatIconButton(ui_icons::Check, "##save", ui.Text(UiText::Save), buttonSize, BinderListStyleTokens().enabled);
    const bool savePressed = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImGui::SameLine(0.0f, buttonGap);
    const bool cancelClicked = BinderListFlatIconButton(ui_icons::Delete, "##cancel", ui.Text(UiText::Cancel), buttonSize, BinderListStyleTokens().danger);
    const bool cancelPressed = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImGui::PopID();
    ImGui::PopID();

    if (cancelClicked || escapePressed) {
        CancelInlineFolderEdit();
    } else if (saveClicked || submitted || (deactivatedAfterEdit && !cancelPressed && !savePressed)) {
        (void)CommitInlineFolderEdit();
    }

    ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
}

void BinderModule::Impl::DrawTwoPaneRootRow() {
    UiSettings& ui = UiSettings::Instance();
    const float rowHeight = TwoPaneRowHeight();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 rowPos = ImGui::GetCursorScreenPos();
    const ImRect rowRect(rowPos, ImVec2(rowPos.x + width, rowPos.y + rowHeight));
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const bool selected = currentFolder == nullptr;
    const bool hovered = TwoPaneMouseOverPanel() && ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max, true);

    DrawBinderListRowBackground(drawList, rowRect, 0, selected, hovered);

    ImGui::PushID("two_pane_root");
    ImGui::SetCursorScreenPos(rowRect.Min);
    const bool clicked = ImGui::InvisibleButton("##row", rowRect.GetSize());
    if (clicked && currentFolder) {
        OpenFolder(nullptr, false);
    }

    std::optional<FolderDropZone> dropPreview{};
    ExplorerDirectoryDropStatus dropStatus = ExplorerDirectoryDropStatus::None;
    if (const ImGuiPayload* payload = ActiveExplorerDragPayload();
        IsExplorerBindDragPayload(payload) && hovered && ImGui::BeginDragDropTarget()) {
        dropStatus = CanDropExplorerPayloadToDirectory(payload, nullptr, true);
        if (dropStatus == ExplorerDirectoryDropStatus::Accept) {
            dropPreview = FolderDropZone::Into;
            if (const ImGuiPayload* accepted = ImGui::AcceptDragDropPayload(kBindDragPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
                accepted && accepted->IsDelivery()) {
                DropExplorerPayloadToTwoPaneDirectory(accepted, nullptr, std::nullopt, "explorer_two_pane_root_drop");
            }
        }
        ImGui::EndDragDropTarget();
    }

    const float iconW = ScaleUi(22.0f);
    const float textY = rowRect.Min.y + std::floor((rowHeight - ImGui::GetTextLineHeight()) * 0.5f);
    DrawCenteredIconGlyph(
        drawList,
        ui_icons::House,
        ImRect(rowRect.Min, ImVec2(rowRect.Min.x + iconW, rowRect.Max.y)),
        ImGui::GetColorU32(selected ? BinderListStyleTokens().headerText : BinderListStyleTokens().mutedText));
    const std::string label = EllipsizeText(ui.Text(UiText::BinderNoFolder), std::max(0.0f, rowRect.GetWidth() - iconW - ScaleUi(10.0f)));
    drawList->AddText(
        ImVec2(rowRect.Min.x + iconW + ScaleUi(4.0f), textY),
        ImGui::GetColorU32(selected ? BinderListStyleTokens().headerText : BinderListStyleTokens().mutedText),
        label.c_str());
    if (dropPreview) {
        DrawFolderDropPreview(rowRect, *dropPreview);
    } else if (hovered && dropStatus == ExplorerDirectoryDropStatus::Noop && ActiveExplorerDragPayload()) {
        ImGui::SetTooltip("%s", ui.Text(UiText::BinderDropCurrentFolder));
    }

    ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
    ImGui::PopID();
}

void BinderModule::Impl::DrawTwoPaneFolderNode(FolderNode& folder, const int depth, const int rowIndex, const bool searchActive) {
    const bool opened = searchActive || folder.open;
    if (IsInlineRenamingFolder(&folder)) {
        DrawTwoPaneFolderInlineEditRow(folder.parent, depth, rowIndex);
    } else {
        UiSettings& ui = UiSettings::Instance();
        const float rowHeight = TwoPaneRowHeight();
        const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const ImRect rowRect(rowPos, ImVec2(rowPos.x + width, rowPos.y + rowHeight));
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const bool selected = currentFolder == &folder;
        const bool hovered = TwoPaneMouseOverPanel() && ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max, true);
        const bool folderEffectivelyEnabled = IsFolderEffectivelyEnabled(&folder);
        const BinderListVisualStyle& visual = BinderListStyleTokens();
        const bool hasChildren = !folder.children.empty()
            || (folderInlineEdit.mode == FolderInlineEditMode::Create && folderInlineEdit.parent == &folder);

        DrawBinderListRowBackground(drawList, rowRect, rowIndex, selected, hovered);
        if (!folderEffectivelyEnabled) {
            DrawBinderListDisabledFolderAccent(drawList, rowRect, visual, selected, hovered);
        }

        const float arrowW = ScaleUi(18.0f);
        const float iconW = ScaleUi(22.0f);
        const float buttonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
        const ImVec2 buttonSize(buttonSide, buttonSide);
        const float actionX = rowRect.Max.x - buttonSide - ScaleUi(4.0f);
        const float indent = TwoPaneFolderIndent(depth, actionX - rowRect.Min.x - arrowW - iconW - ScaleUi(42.0f));
        const ImRect arrowRect(
            ImVec2(rowRect.Min.x + indent, rowRect.Min.y),
            ImVec2(rowRect.Min.x + indent + arrowW, rowRect.Max.y));

        ImGui::PushID(folder.id);
        ImGui::SetCursorScreenPos(rowRect.Min);
        const float rowHitWidth = std::max(1.0f, actionX - rowRect.Min.x - ScaleUi(4.0f));
        const bool clicked = ImGui::InvisibleButton("##row", ImVec2(rowHitWidth, rowHeight),
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        const ImGuiID rowId = ImGui::GetItemID();
        const bool rowItemHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const bool showTooltip = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort);
        const bool arrowHovered = hasChildren && !searchActive
            && ImGui::IsMouseHoveringRect(arrowRect.Min, arrowRect.Max, true);
        const bool rightReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Right);
        const bool contextClicked = clicked && rightReleased && !ActiveExplorerDragPayload();
        if (clicked && !rightReleased) {
            if (arrowHovered) {
                SetFolderOpenState(&folder, !folder.open);
            } else if (currentFolder != &folder) {
                OpenFolder(&folder, false);
            }
        }
        if (rowItemHovered && currentFolder == &folder && !arrowHovered && hasChildren && !searchActive
            && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            SetFolderOpenState(&folder, !folder.open);
        }

        if (!searchActive && CanStartOrContinueFolderDrag(rowId)
            && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
            const int folderId = folder.id;
            ImGui::SetDragDropPayload(kFolderDragPayload, &folderId, sizeof(folderId));
            ImGui::TextUnformatted(folder.name.c_str());
            ImGui::EndDragDropSource();
        }
        std::optional<FolderDropZone> dropPreview{};
        if (const ImGuiPayload* payload = ActiveExplorerDragPayload();
            payload && hovered && ImGui::BeginDragDropTargetCustom(rowRect, rowId)) {
            if (IsExplorerBindDragPayload(payload)) {
                if (CanDropExplorerPayloadToDirectory(payload, &folder, true) == ExplorerDirectoryDropStatus::Accept) {
                    dropPreview = FolderDropZone::Into;
                    if (const ImGuiPayload* accepted = ImGui::AcceptDragDropPayload(kBindDragPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
                        accepted && accepted->IsDelivery()) {
                        DropExplorerPayloadToTwoPaneDirectory(accepted, &folder, std::nullopt, "explorer_two_pane_folder_drop");
                    }
                }
            } else if (!searchActive) {
                int folderId = 0;
                if (TryGetExplorerFolderDragId(payload, folderId)) {
                    const FolderDropZone zone = ResolveFolderDropZone(rowRect);
                    FolderNode* dropTarget = zone == FolderDropZone::Into ? &folder : folder.parent;
                    const int orderIndex = zone == FolderDropZone::Into ? 0 : FolderOrderIndex(&folder);
                    const int dropInsertIndex = zone == FolderDropZone::Into
                        ? static_cast<int>(ItemsForFolder(&folder).size())
                        : orderIndex + (zone == FolderDropZone::After ? 1 : 0);
                    bool noop = false;
                    if (orderIndex >= 0
                        && CanMoveFolderToExplorerDirectory(folderId, dropTarget, dropInsertIndex, &noop) && !noop) {
                        folderDropTarget_ = FolderDropTarget{ dropTarget, dropInsertIndex, "explorer_two_pane_folder_drop" };
                        dropPreview = zone;
                    }
                }
            }
            ImGui::EndDragDropTarget();
        }

        const float textY = rowRect.Min.y + std::floor((rowHeight - ImGui::GetTextLineHeight()) * 0.5f);
        if (hasChildren) {
            DrawCenteredIconGlyph(
                drawList,
                opened ? ui_icons::AngleDown : ui_icons::ChevronRight,
                arrowRect,
                ImGui::GetColorU32(BinderListStyleTokens().faintText),
                std::floor(ImGui::GetFontSize() * 0.76f));
        }
        const ImRect iconRect(
            ImVec2(rowRect.Min.x + indent + arrowW, rowRect.Min.y),
            ImVec2(rowRect.Min.x + indent + arrowW + iconW, rowRect.Max.y));
        const std::string folderIcon = FolderIconGlyph(folder);
        ImVec4 iconColor = selected ? visual.headerText : visual.mutedText;
        if (!folderEffectivelyEnabled) {
            iconColor = BinderListDisabledFolderColor(visual, selected, hovered);
        }
        DrawCenteredIconGlyph(
            drawList,
            folderIcon.c_str(),
            iconRect,
            ImGui::GetColorU32(iconColor));

        const bool hasConditions = HasSelectedCondition(folder.conditions);
        const ImVec2 conditionMarkerSize = hasConditions ? ImGui::CalcTextSize(ui_icons::Sliders) : ImVec2(0.0f, 0.0f);
        const ImVec2 disabledMarkerSize = !folderEffectivelyEnabled ? ImGui::CalcTextSize(ui_icons::ToggleOff) : ImVec2(0.0f, 0.0f);
        float markerReserve = 0.0f;
        if (!folderEffectivelyEnabled) {
            markerReserve += disabledMarkerSize.x + ScaleUi(9.0f);
        }
        if (hasConditions) {
            markerReserve += conditionMarkerSize.x + ScaleUi(9.0f);
        }
        const float labelX = iconRect.Max.x + ScaleUi(4.0f);
        const float labelMaxX = std::max(labelX, actionX - ScaleUi(6.0f));
        const std::string label = EllipsizeText(folder.name, std::max(0.0f, labelMaxX - labelX - markerReserve));
        ImVec4 textColor = selected ? visual.headerText : visual.mutedText;
        if (!folderEffectivelyEnabled) {
            textColor = BinderListDisabledFolderColor(visual, selected, hovered);
        }
        ImGui::PushClipRect(ImVec2(labelX, rowRect.Min.y), ImVec2(labelMaxX, rowRect.Max.y), true);
        drawList->AddText(
            ImVec2(labelX, textY),
            ImGui::GetColorU32(textColor),
            label.c_str());
        float markerX = labelMaxX;
        if (hasConditions) {
            markerX -= conditionMarkerSize.x;
            DrawCenteredIconGlyph(
                drawList,
                ui_icons::Sliders,
                ImRect(ImVec2(markerX, rowRect.Min.y), ImVec2(markerX + conditionMarkerSize.x, rowRect.Max.y)),
                ImGui::GetColorU32(BinderListStyleTokens().faintText));
            markerX -= ScaleUi(9.0f);
        }
        if (!folderEffectivelyEnabled) {
            markerX -= disabledMarkerSize.x;
            DrawCenteredIconGlyph(
                drawList,
                ui_icons::ToggleOff,
                ImRect(ImVec2(markerX, rowRect.Min.y), ImVec2(markerX + disabledMarkerSize.x, rowRect.Max.y)),
                ImGui::GetColorU32(BinderListDisabledFolderColor(visual, selected, hovered)));
        }
        ImGui::PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(
            std::floor(actionX),
            std::floor(rowRect.Min.y + std::max(0.0f, (rowHeight - buttonSide) * 0.5f))));
        if (BinderListFlatIconButton(ui_icons::Bars, "##folder_actions", ui.Text(UiText::ColumnActions), buttonSize) || contextClicked) {
            ImGui::OpenPopup("##two_pane_folder_actions");
        }
        if (ImGui::BeginPopup("##two_pane_folder_actions")) {
            if (ImGui::MenuItem(ui.Text(UiText::BinderOpenFolder))) {
                OpenFolder(&folder, false);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(folder.enabled ? UiText::FolderDisable : UiText::FolderEnable))) {
                folder.enabled = !folder.enabled;
                SaveConfig();
                ImGui::CloseCurrentPopup();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ui.Text(UiText::AddBind))) {
                OpenFolder(&folder, false);
                StartEditing(-1, true);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(UiText::FolderAdd))) {
                OpenFolder(&folder, false);
                BeginInlineCreateFolder(&folder);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(UiText::ActionMoveTo))) {
                moveFolderTarget = folder.id;
                moveFolderPopupPending = true;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(UiText::FolderRename))) {
                BeginInlineRenameFolder(&folder);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(UiText::IconPickerTitle))) {
                folderIconTarget = &folder;
                folderIconPopupPending = true;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem(ui.Text(UiText::EditorOpenConditions))) {
                folderConditionsTarget = &folder;
                folderConditionsPopupPending = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ui.Text(UiText::Delete))) {
                folderDeleteTarget = &folder;
                folderDeletePopupPending = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (dropPreview) {
            DrawFolderDropPreview(rowRect, *dropPreview);
        }
        if (showTooltip && !ActiveExplorerDragPayload()) {
            const std::string path = JoinPath(BuildFolderPath(&folder));
            if (!path.empty() && (path != folder.name || label != folder.name)) {
                ImGui::SetTooltip("%s", path.c_str());
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
        ImGui::PopID();
    }
}

void BinderModule::Impl::DrawTwoPaneFolderPane() {
    UiSettings& ui = UiSettings::Instance();
    const std::size_t folderCount = CountFoldersRecursive(ActiveFolders());
    if (DrawTwoPanePaneHeader(
            ui.Text(UiText::ColumnFolders),
            folderCount,
            nullptr,
            ui_icons::FolderPlus,
            ui.Text(UiText::FolderAdd),
            "##two_pane_add_folder",
            ui.Text(UiText::BinderAddFolderTooltip))) {
        BeginInlineCreateFolder(currentFolder);
    }
    DrawBinderListSearchBox(
        "##binder_two_pane_folder_search",
        ui.Text(UiText::BinderSearchFolders),
        twoPaneFolderSearch);

    const std::wstring filter = binder_tags::FoldUtf8(Trim(twoPaneFolderSearch));
    std::vector<TwoPaneFolderRow> rows;
    rows.push_back({ nullptr, 0 });
    if (filter.empty() && folderInlineEdit.mode == FolderInlineEditMode::Create && !folderInlineEdit.parent) {
        rows.push_back({ nullptr, 1, true });
    }
    for (const auto& folder : ActiveFolders()) {
        if (folder) {
            CollectTwoPaneFolderRows(*folder, 1, filter, rows);
        }
    }

    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float rowHeight = TwoPaneRowHeight();
    int draggedFolder = 0;
    const bool folderDrag = filter.empty() && TryGetExplorerFolderDragId(ActiveExplorerDragPayload(), draggedFolder);
    const float gap = folderDrag ? ScaleUi(5.0f) : 0.0f;
    const float rowPitch = rowHeight + gap;
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), rowPitch);
    if (folderInlineEdit.mode != FolderInlineEditMode::None) {
        const auto editRow = std::find_if(rows.begin(), rows.end(), [&](const TwoPaneFolderRow& row) {
            return row.inlineCreate || (row.folder && IsInlineRenamingFolder(row.folder));
        });
        if (editRow != rows.end()) {
            clipper.IncludeItemByIndex(static_cast<int>(editRow - rows.begin()));
        }
    }

    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const TwoPaneFolderRow& row = rows[static_cast<std::size_t>(i)];
            if (row.inlineCreate) {
                DrawTwoPaneFolderInlineEditRow(row.folder, row.depth, i);
            } else if (row.folder) {
                DrawTwoPaneFolderNode(*row.folder, row.depth, i, !filter.empty());
            } else {
                DrawTwoPaneRootRow();
            }
            const float nextY = start.y + static_cast<float>(i + 1) * rowPitch;
            if (folderDrag && !row.inlineCreate) {
                const ImRect rect(ImVec2(start.x, nextY - gap), ImVec2(start.x + width, nextY));
                ImGui::PushID(row.folder ? row.folder->id : 0);
                const ImGuiID id = ImGui::GetID("##two_pane_folder_gap");
                ImGui::PopID();
                if (TwoPaneMouseOverPanel() && ImGui::IsMouseHoveringRect(rect.Min, rect.Max, true)) {
                    const int orderIndex = row.folder ? FolderOrderIndex(row.folder) : -1;
                    if (AcceptExplorerListDrop(rect, id, row.folder ? row.folder->parent : nullptr,
                            orderIndex + 1, true, {}, "explorer_two_pane_folder_gap")) {
                        DrawFolderDropPreview(rect, FolderDropZone::Before);
                    }
                }
            }
            ImGui::SetCursorScreenPos(ImVec2(start.x, nextY));
        }
    }
    if (folderDrag) {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float height = ImGui::GetContentRegionAvail().y - ImGui::GetStyle().ItemSpacing.y;
        if (height > ScaleUi(8.0f)) {
            const ImRect rect(pos, ImVec2(pos.x + width, pos.y + height));
            if (AcceptExplorerListDrop(rect, ImGui::GetID("##two_pane_root_folder_drop"), nullptr,
                    static_cast<int>(ActiveRootItems().size()), true, {}, "explorer_two_pane_root_drop")) {
                DrawFolderDropPreview(rect, FolderDropZone::Before);
            }
        }
    }
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    DrawTwoPaneFolderKeyboardShortcuts(rows, start.y, rowPitch);
}

void BinderModule::Impl::DrawTwoPaneBindDirectory() {
    std::vector<TwoPaneBindRow> rows;
    {
        const std::vector<ExplorerItem>& items = ItemsForFolder(currentFolder);
        const std::wstring filter = binder_tags::FoldUtf8(Trim(twoPaneBindSearch));
        const std::vector<std::string> folderPath = CurrentFolderPath();
        const std::string& categoryId = ActiveCategory().id;
        rows.reserve(items.size());
        for (int orderIndex = 0; orderIndex < static_cast<int>(items.size()); ++orderIndex) {
            const ExplorerItem& item = items[static_cast<std::size_t>(orderIndex)];
            if (item.kind != ExplorerItemKind::Bind) {
                continue;
            }
            const int index = FindHotkeyIndexByOrderId(item.key);
            if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
                continue;
            }
            const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
            if (hotkey.categoryId == categoryId && hotkey.folderPath == folderPath && TwoPaneBindMatchesFilter(hotkey, filter)) {
                rows.push_back({ index, orderIndex });
            }
        }
    }

    UiSettings& ui = UiSettings::Instance();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float iconButtonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const float availableWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float columnGap = ScaleUi(8.0f);

    ExplorerListLayout layout;
    layout.width = availableWidth;
    layout.rowHeight = TwoPaneRowHeight();
    layout.headerHeight = std::max(ImGui::GetTextLineHeight() + ScaleUi(7.0f), ScaleUi(23.0f));
    layout.actionsW = std::ceil(iconButtonSide * 5.0f + ScaleUi(4.0f) * 4.0f + ScaleUi(8.0f));
    layout.iconW = std::min(std::ceil(iconButtonSide + ScaleUi(18.0f)), std::max(0.0f, layout.width - layout.actionsW - columnGap));
    layout.modernVisual = true;
    layout.iconX = start.x;
    layout.actionsX = start.x + layout.width - layout.actionsW;
    layout.nameX = layout.iconX + layout.iconW;
    layout.nameW = std::max(1.0f, layout.actionsX - layout.nameX - columnGap);

    const ImRect headerRect(start, ImVec2(start.x + layout.width, start.y + layout.headerHeight));
    drawList->AddLine(
        ImVec2(headerRect.Min.x, headerRect.Max.y),
        headerRect.Max,
        ImGui::GetColorU32(BinderListStyleTokens().separator),
        1.0f,
        ImDrawFlags_StrokeLegacy);

    const auto drawHeaderLabel = [&](const char* label, float x, float width, bool centered) {
        const ImRect cell(ImVec2(x, headerRect.Min.y), ImVec2(x + width, headerRect.Max.y));
        const float padX = ScaleUi(6.0f);
        const std::string clipped = EllipsizeText(label ? label : "", std::max(0.0f, cell.GetWidth() - padX * 2.0f));
        const ImVec2 labelSize = ImGui::CalcTextSize(clipped.c_str());
        const float textX = centered
            ? std::floor(cell.Min.x + std::max(0.0f, (cell.GetWidth() - labelSize.x) * 0.5f))
            : std::floor(cell.Min.x + padX);
        const float textY = std::floor(cell.Min.y + std::max(0.0f, (cell.GetHeight() - labelSize.y) * 0.5f));
        ImGui::PushClipRect(cell.Min, cell.Max, true);
        drawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(BinderListStyleTokens().faintText), clipped.c_str());
        ImGui::PopClipRect();
    };

    drawHeaderLabel(ui.Text(UiText::ColumnName), layout.nameX, layout.nameW, false);
    drawHeaderLabel(ui.Text(UiText::ColumnActions), layout.actionsX, layout.actionsW, true);
    ImGui::Dummy(ImVec2(layout.width, layout.headerHeight));

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), layout.rowHeight);
    if (explorerSelectionScrollPending && explorerSelection.kind == ExplorerSelectionKind::Bind) {
        const int index = FindHotkeyIndexByOrderId(explorerSelection.bindOrderId);
        const auto selected = std::find_if(rows.begin(), rows.end(), [&](const TwoPaneBindRow& row) {
            return row.index == index;
        });
        if (selected != rows.end()) {
            clipper.IncludeItemByIndex(static_cast<int>(selected - rows.begin()));
        }
    }

    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const TwoPaneBindRow& row = rows[static_cast<std::size_t>(i)];
            const ImVec2 rowPos = ImGui::GetCursorScreenPos();
            const ImRect rowRect(rowPos, ImVec2(rowPos.x + layout.width, rowPos.y + layout.rowHeight));
            DrawExplorerBindRow(row.index, row.orderIndex, layout, rowRect, false, i);
        }
    }

    const auto drawAppendDropTarget = [&](const char* id, const ImRect& rect, const FolderDropZone zone) {
        ImGui::InvisibleButton(id, rect.GetSize());
        const ImGuiPayload* payload = ActiveExplorerDragPayload();
        if (!IsExplorerBindDragPayload(payload) || !TwoPaneMouseOverPanel() || !ImGui::BeginDragDropTarget()) {
            return;
        }
        if (CanDropExplorerPayloadToDirectory(payload, currentFolder, false) == ExplorerDirectoryDropStatus::Accept) {
            const int index = *static_cast<const int*>(payload->Data);
            const std::vector<ExplorerItem>& items = ItemsForFolder(currentFolder);
            const bool noop = !items.empty() && items.back().kind == ExplorerItemKind::Bind
                && items.back().key == hotkeys[static_cast<std::size_t>(index)].orderId;
            if (!noop) {
                DrawFolderDropPreview(rect, zone);
                if (const ImGuiPayload* accepted = ImGui::AcceptDragDropPayload(kBindDragPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
                    accepted && accepted->IsDelivery()) {
                    MoveBindToExplorerDirectory(index, currentFolder, static_cast<int>(items.size()), "explorer_two_pane_bind_drop");
                }
            }
        }
        ImGui::EndDragDropTarget();
    };

    if (rows.empty()) {
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const ImRect emptyRect(rowPos, ImVec2(rowPos.x + layout.width, rowPos.y + layout.rowHeight));
        const float textY = emptyRect.Min.y + std::floor((layout.rowHeight - ImGui::GetTextLineHeight()) * 0.5f);
        drawList->AddText(
            ImVec2(emptyRect.Min.x + ScaleUi(12.0f), textY),
            ImGui::GetColorU32(BinderListStyleTokens().faintText),
            ui.Text(UiText::BinderEmptyBinds));
        ImGui::SetCursorScreenPos(emptyRect.Min);
        drawAppendDropTarget("##two_pane_empty_binds_drop", emptyRect, FolderDropZone::Into);
        ImGui::SetCursorScreenPos(ImVec2(emptyRect.Min.x, emptyRect.Max.y));
    }

    const float remainingHeight = ImGui::GetContentRegionAvail().y;
    const float bottomSlack = ImGui::GetStyle().ItemSpacing.y + ScaleUi(2.0f);
    if (remainingHeight > ScaleUi(8.0f) + bottomSlack) {
        const ImVec2 dropPos = ImGui::GetCursorScreenPos();
        const float dropHeight = std::max(ScaleUi(8.0f), remainingHeight - bottomSlack);
        const ImRect dropRect(dropPos, ImVec2(dropPos.x + layout.width, dropPos.y + dropHeight));
        drawAppendDropTarget("##two_pane_bind_empty_area_drop", dropRect, FolderDropZone::Before);
    }

    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    DrawTwoPaneBindKeyboardShortcuts(rows);
}

void BinderModule::Impl::DrawTwoPaneBindPane() {
    UiSettings& ui = UiSettings::Instance();
    const std::string folderLabel = currentFolder ? JoinPath(BuildFolderPath(currentFolder)) : ui.Text(UiText::BinderNoFolder);
    const std::vector<ExplorerItem>& items = ItemsForFolder(currentFolder);
    const std::size_t bindCount = static_cast<std::size_t>(std::count_if(items.begin(), items.end(), [](const ExplorerItem& item) {
        return item.kind == ExplorerItemKind::Bind;
    }));

    if (DrawTwoPanePaneHeader(
            ui.Text(UiText::ColumnBinds),
            bindCount,
            folderLabel.c_str(),
            ui_icons::Keyboard,
            ui.Text(UiText::AddBind),
            "##two_pane_add_bind",
            ui.Text(UiText::BinderAddBindTooltip))) {
        StartEditing(-1, true);
    }
    DrawBinderListSearchBox(
        "##binder_two_pane_bind_search",
        ui.Text(UiText::BinderSearchBinds),
        twoPaneBindSearch);
    DrawTwoPaneBindDirectory();
}

void BinderModule::Impl::DrawTwoPaneBinder() {
    EnsureRootFolder();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float gap = style.ItemSpacing.x;
    const float availableWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float availableHeight = std::max(1.0f, ImGui::GetContentRegionAvail().y);
    const float minLeft = ScaleUi(180.0f);
    const float minRight = ScaleUi(280.0f);
    const float maxLeft = ScaleUi(340.0f);
    float leftWidth = std::clamp(availableWidth * 0.25f, minLeft, maxLeft);
    if (availableWidth - leftWidth - gap < minRight) {
        leftWidth = std::max(ScaleUi(140.0f), availableWidth - minRight - gap);
    }
    const float maxUsableLeft = std::max(ScaleUi(140.0f), availableWidth - gap - ScaleUi(140.0f));
    leftWidth = std::clamp(leftWidth, ScaleUi(140.0f), maxUsableLeft);
    const float rightWidth = std::max(1.0f, availableWidth - leftWidth - gap);

    if (BeginTwoPanePanel("##binder_two_pane_folders", ImVec2(leftWidth, availableHeight))) {
        DrawTwoPaneFolderPane();
    }
    EndTwoPanePanel();
    ImGui::SameLine(0.0f, gap);
    if (BeginTwoPanePanel("##binder_two_pane_binds", ImVec2(rightWidth, availableHeight))) {
        DrawTwoPaneBindPane();
    }
    EndTwoPanePanel();

    DrawBindDeletePopup();
}
