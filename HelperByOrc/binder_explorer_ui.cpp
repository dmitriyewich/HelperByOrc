#include "binder_module_impl.h"

bool BinderModule::Impl::AcceptExplorerListDrop(
    const ImRect& rect,
    const ImGuiID id,
    FolderNode* target,
    const int insertIndex,
    const bool acceptFolderPayload,
    std::string_view bindSource,
    std::string_view folderSource) {
    const ImGuiPayload* activePayload = ActiveExplorerDragPayload();
    if (!activePayload || !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
        || !ImGui::BeginDragDropTargetCustom(rect, id)) {
        return false;
    }

    constexpr ImGuiDragDropFlags flags =
        ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
    bool preview = false;
    if (IsExplorerBindDragPayload(activePayload) && !bindSource.empty()) {
        const int index = *static_cast<const int*>(activePayload->Data);
        if (index >= 0 && index < static_cast<int>(hotkeys.size())) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kBindDragPayload, flags)) {
                preview = ImGui::IsMouseDown(ImGuiMouseButton_Left) || payload->IsDelivery();
                if (payload->IsDelivery()) {
                    MoveBindToExplorerDirectory(index, target, insertIndex, bindSource);
                }
            }
        }
    } else if (acceptFolderPayload) {
        int folderId = 0;
        bool noop = false;
        if (TryGetExplorerFolderDragId(activePayload, folderId)
            && CanMoveFolderToExplorerDirectory(folderId, target, insertIndex, &noop) && !noop) {
            folderDropTarget_ = FolderDropTarget{ target, insertIndex, folderSource };
            preview = true;
        }
    }
    ImGui::EndDragDropTarget();
    return preview;
}

namespace {
void ScrollExplorerRowIntoView(const ImRect& rowRect) {
    if (!ImGui::GetCurrentWindowRead()->ClipRect.Contains(rowRect)) {
        ImGui::SetScrollFromPosY(rowRect.GetCenter().y - ImGui::GetWindowPos().y, 0.5f);
    }
}
}

void BinderModule::Impl::DrawExplorerBreadcrumb() {
    UiSettings& ui = UiSettings::Instance();
    struct BreadcrumbCrumb {
        FolderNode* folder = nullptr;
        std::string label;
        bool current = false;
        bool ellipsis = false;
    };

    std::vector<FolderNode*> chain;
    for (FolderNode* folder = currentFolder; folder != nullptr; folder = folder->parent) {
        chain.push_back(folder);
    }
    std::reverse(chain.begin(), chain.end());

    std::string fullPath = ui.Text(UiText::BinderRootName);
    for (const FolderNode* folder : chain) {
        if (folder) {
            fullPath += " / " + folder->name;
        }
    }

    const BinderListVisualStyle& visual = BinderListStyleTokens();
    const float availableWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float barHeight = ImGui::GetFrameHeight();
    const float barPadX = ScaleUi(6.0f);
    const float chipPadX = ScaleUi(8.0f);
    const float chipGap = ScaleUi(4.0f);
    const float minChipWidth = ScaleUi(34.0f);
    const float maxChipWidth = ScaleUi(190.0f);
    const float separatorWidth = ImGui::CalcTextSize(ui_icons::ChevronRight).x + chipGap * 2.0f;

    std::vector<BreadcrumbCrumb> crumbs;
    crumbs.push_back(BreadcrumbCrumb{
        nullptr,
        std::string(ui_icons::House) + " " + ui.Text(UiText::BinderRootName),
        currentFolder == nullptr,
        false,
    });
    for (FolderNode* folder : chain) {
        if (!folder) {
            continue;
        }
        crumbs.push_back(BreadcrumbCrumb{
            folder,
            FolderIconGlyph(*folder) + " " + folder->name,
            folder == currentFolder,
            false,
        });
    }

    const auto naturalCrumbWidth = [&](const BreadcrumbCrumb& crumb) {
        return std::min(maxChipWidth, ImGui::CalcTextSize(crumb.label.c_str()).x + chipPadX * 2.0f);
    };

    float requiredWidth = barPadX * 2.0f;
    for (std::size_t i = 0; i < crumbs.size(); ++i) {
        requiredWidth += naturalCrumbWidth(crumbs[i]);
        if (i != 0) {
            requiredWidth += separatorWidth;
        }
    }

    std::vector<BreadcrumbCrumb> visibleCrumbs = crumbs;
    if (crumbs.size() > 3 && requiredWidth > availableWidth) {
        visibleCrumbs.clear();
        visibleCrumbs.push_back(crumbs.front());
        visibleCrumbs.push_back(BreadcrumbCrumb{ nullptr, "...", false, true });
        visibleCrumbs.insert(visibleCrumbs.end(), crumbs.end() - 2, crumbs.end());
    }

    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImRect barRect(start, ImVec2(start.x + availableWidth, start.y + barHeight));
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(barRect.Min, barRect.Max, ImGui::GetColorU32(visual.searchBg), ScaleUi(6.0f));
    drawList->AddRect(barRect.Min, barRect.Max, ImGui::GetColorU32(WithAlpha(visual.panelBorder, 0.28f)), ScaleUi(6.0f), 1.0f, ImDrawFlags_StrokeLegacy);

    ImGui::PushClipRect(barRect.Min, barRect.Max, true);
    float x = barRect.Min.x + barPadX;
    const float y = barRect.Min.y;
    for (std::size_t i = 0; i < visibleCrumbs.size(); ++i) {
        BreadcrumbCrumb& crumb = visibleCrumbs[i];
        if (i != 0) {
            const ImVec2 separatorSize = ImGui::CalcTextSize(ui_icons::ChevronRight);
            drawList->AddText(
                ImVec2(
                    std::floor(x + chipGap),
                    std::floor(barRect.Min.y + (barHeight - separatorSize.y) * 0.5f)),
                ImGui::GetColorU32(visual.faintText),
                ui_icons::ChevronRight);
            x += separatorWidth;
        }

        const std::size_t remainingCrumbs = visibleCrumbs.size() - i - 1;
        const float reservedForRest =
            remainingCrumbs == 0 ? 0.0f : remainingCrumbs * minChipWidth + remainingCrumbs * separatorWidth;
        const float remainingWidth = std::max(0.0f, barRect.Max.x - barPadX - x - reservedForRest);
        if (remainingWidth < minChipWidth) {
            break;
        }

        const float naturalWidth = naturalCrumbWidth(crumb);
        const float chipWidth = std::max(minChipWidth, std::min(naturalWidth, remainingWidth));
        const ImRect chipRect(ImVec2(x, y), ImVec2(x + chipWidth, y + ImGui::GetFrameHeight()));
        const std::string clippedLabel = EllipsizeText(
            crumb.label,
            std::max(0.0f, chipRect.GetWidth() - chipPadX * 2.0f));

        ImGui::SetCursorScreenPos(chipRect.Min);
        const std::string id = crumb.ellipsis
            ? "##binder_breadcrumb_ellipsis"
            : "##binder_breadcrumb_" + std::to_string(crumb.folder ? crumb.folder->id : 0);
        ImGui::InvisibleButton(id.c_str(), chipRect.GetSize());
        const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const bool held = ImGui::IsItemActive();
        if (!crumb.ellipsis && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            OpenFolder(crumb.folder, true);
        }

        ImVec4 chipBg = hovered ? visual.rowHover : WithAlpha(visual.rowHover, 0.0f);
        if (held) {
            chipBg = visual.rowSelectedHover;
        } else if (crumb.current) {
            chipBg = visual.rowSelected;
        }
        if (chipBg.w > 0.0f) {
            drawList->AddRectFilled(chipRect.Min, chipRect.Max, ImGui::GetColorU32(chipBg), ScaleUi(4.0f));
        }
        if (crumb.current) {
            drawList->AddRect(chipRect.Min, chipRect.Max, ImGui::GetColorU32(WithAlpha(visual.panelBorder, 0.34f)), ScaleUi(4.0f), 1.0f, ImDrawFlags_StrokeLegacy);
        }

        if (!crumb.ellipsis) {
            DrawExplorerDirectoryDropTarget(
                chipRect,
                crumb.folder,
                "explorer_breadcrumb_drop",
                true,
                true,
                true);
        }

        const ImVec4 textColor = crumb.current ? visual.headerText : visual.mutedText;
        const ImVec2 labelSize = ImGui::CalcTextSize(clippedLabel.c_str());
        drawList->AddText(
            ImVec2(
                std::floor(chipRect.Min.x + chipPadX),
                std::floor(chipRect.Min.y + (chipRect.GetHeight() - labelSize.y) * 0.5f)),
            ImGui::GetColorU32(textColor),
            clippedLabel.c_str());

        if (!ActiveExplorerDragPayload() && hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", fullPath.c_str());
        }
        x = chipRect.Max.x;
    }
    ImGui::PopClipRect();

    ImGui::SetCursorScreenPos(barRect.Min);
    ImGui::Dummy(barRect.GetSize());
}

void BinderModule::Impl::DrawExplorerToolbar() {
    UiSettings& ui = UiSettings::Instance();
    const ImGuiStyle& style = ImGui::GetStyle();
    const BinderListVisualStyle& visual = BinderListStyleTokens();
    const float buttonSide = ImGui::GetFrameHeight();
    const float itemGap = ScaleUi(4.0f);
    const float groupGap = ScaleUi(8.0f);
    const ImVec2 buttonSize(buttonSide, buttonSide);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float toolbarWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    ImGui::GetWindowDrawList()->AddRectFilled(
        start,
        ImVec2(start.x + toolbarWidth, start.y + buttonSide),
        ImGui::GetColorU32(WithAlpha(visual.searchBg, 0.72f)),
        ScaleUi(6.0f));
    ImGui::GetWindowDrawList()->AddRect(
        start,
        ImVec2(start.x + toolbarWidth, start.y + buttonSide),
        ImGui::GetColorU32(WithAlpha(visual.panelBorder, 0.22f)),
        ScaleUi(6.0f),
        ScaleUi(1.0f),
        ImDrawFlags_StrokeLegacy);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(itemGap, style.ItemSpacing.y));

    bool firstItem = true;
    const auto nextToolbarItem = [&](const float spacing) {
        if (firstItem) {
            firstItem = false;
            return;
        }
        ImGui::SameLine(0.0f, spacing);
    };

    const auto drawToolbarIconButton = [&](const char* icon, const char* id, const char* tooltip, const bool enabled) {
        nextToolbarItem(itemGap);
        return BinderListFlatIconButton(icon, id, tooltip, buttonSize, ImVec4(0.0f, 0.0f, 0.0f, -1.0f), enabled);
    };
    const auto drawToolbarTextButton = [&](const char* icon, const char* label, const char* id, const char* tooltip) {
        nextToolbarItem(itemGap);
        const float width = std::max(buttonSide, BinderListTextActionButtonWidth(icon, label));
        return BinderListTextActionButton(icon, label, id, tooltip, ImVec2(width, buttonSide));
    };

    const bool backDisabled = ActiveNavigationBackStack().empty();
    if (drawToolbarIconButton(ui_icons::ChevronLeft, "##binder_back", ui.Text(UiText::EditorBack), !backDisabled)) {
        NavigateBack();
    }

    const bool upDisabled = currentFolder == nullptr;
    if (drawToolbarIconButton(ui_icons::AngleUp, "##binder_up", ui.Text(UiText::BinderGoUp), !upDisabled)) {
        NavigateUp();
    }

    if (drawToolbarTextButton(ui_icons::Keyboard, ui.Text(UiText::AddBind), "##explorer_add_bind", ui.Text(UiText::BinderAddBindTooltip))) {
        StartEditing(-1, true);
    }

    if (drawToolbarTextButton(ui_icons::FolderPlus, ui.Text(UiText::FolderAdd), "##explorer_add_folder", ui.Text(UiText::BinderAddFolderTooltip))) {
        BeginInlineCreateFolder(currentFolder);
    }

    if (folderMoveUndo_) {
        if (drawToolbarIconButton(ui_icons::RotateLeft, "##explorer_folder_undo", ui.Text(UiText::UndoFolderMove), true)) {
            ApplyFolderMoveUndo();
        }
    }

    nextToolbarItem(groupGap);
    DrawBinderListSearchBox("##binder_explorer_search", ui.Text(UiText::BinderSearchGlobal), bindSearch);

    ImGui::PopStyleVar();

    DrawExplorerBreadcrumb();
}

void BinderModule::Impl::DrawExplorerInlineFolderEditContent(
    const ExplorerListLayout& layout,
    const ImRect& rowRect,
    const bool selected) {
    UiSettings& ui = UiSettings::Instance();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const BinderListVisualStyle& visual = BinderListStyleTokens();
    ImVec4 iconColor = selected ? visual.headerText : visual.mutedText;
    DrawCenteredIconGlyph(
        drawList,
        ui_icons::Folder,
        ImRect(ImVec2(layout.iconX, rowRect.Min.y), ImVec2(layout.iconX + layout.iconW, rowRect.Max.y)),
        ImGui::GetColorU32(iconColor));

    const float buttonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const ImVec2 buttonSize(buttonSide, buttonSide);
    const float buttonGap = ScaleUi(4.0f);
    const float actionGroupWidth = buttonSide * 2.0f + buttonGap;
    const float inputX = layout.nameX + ScaleUi(6.0f);
    const float inputY = rowRect.Min.y + std::floor(std::max(0.0f, (layout.rowHeight - ImGui::GetFrameHeight()) * 0.5f));
    const float inputMaxX = std::max(inputX + ScaleUi(48.0f), layout.actionsX - ScaleUi(8.0f));
    const float inputWidth = std::max(ScaleUi(48.0f), inputMaxX - inputX);

    constexpr char inputId[] = "##folder_inline_name";
    const bool escapePressed = ImGui::GetActiveID() == ImGui::GetID(inputId)
        && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (folderInlineEdit.focusPending) {
        ScrollExplorerRowIntoView(rowRect);
        ImGui::SetKeyboardFocusHere();
        folderInlineEdit.focusPending = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(inputX, inputY));
    ImGui::SetNextItemWidth(inputWidth);
    const bool submitted = InputTextString(
        inputId,
        folderInlineEdit.name,
        ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue,
        128);
    const bool deactivatedAfterEdit = ImGui::IsItemDeactivatedAfterEdit();

    ImGui::SetCursorScreenPos(ImVec2(
        std::floor(layout.actionsX + layout.actionsW - actionGroupWidth),
        std::floor(rowRect.Min.y + std::max(0.0f, (layout.rowHeight - buttonSide) * 0.5f))));
    const bool saveClicked = BinderListFlatIconButton(ui_icons::Check, "##folder_inline_save", ui.Text(UiText::Save), buttonSize, visual.enabled);
    const bool saveHeld = ImGui::IsItemActive();
    ImGui::SameLine(0.0f, buttonGap);
    const bool cancelClicked = BinderListFlatIconButton(ui_icons::Delete, "##folder_inline_cancel", ui.Text(UiText::Cancel), buttonSize, visual.danger);
    const bool cancelHeld = ImGui::IsItemActive();

    if (cancelClicked || escapePressed) {
        CancelInlineFolderEdit();
        return;
    }
    if (saveClicked || submitted || (deactivatedAfterEdit && !saveHeld && !cancelHeld)) {
        (void)CommitInlineFolderEdit();
    }
}

void BinderModule::Impl::DrawExplorerInlineFolderEditRow(
    const int rowIndex,
    const ExplorerListLayout& layout,
    const ImRect& rowRect) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    DrawBinderListRowBackground(drawList, rowRect, rowIndex, true, false);

    ImGui::PushID("folder_inline_create");
    DrawExplorerInlineFolderEditContent(layout, rowRect, true);
    ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
    ImGui::PopID();
}

void BinderModule::Impl::DrawExplorerFolderRow(
    FolderNode& folder,
    const int rowIndex,
    const ExplorerListLayout& layout,
    const ImRect& rowRect) {
    UiSettings& ui = UiSettings::Instance();
    const bool selected = IsExplorerFolderSelected(&folder);
    const BinderListVisualStyle& visual = BinderListStyleTokens();
    const bool folderEffectivelyEnabled = IsFolderEffectivelyEnabled(&folder);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
        && ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max);

    DrawBinderListRowBackground(drawList, rowRect, rowIndex, selected, hovered);
    if (!folderEffectivelyEnabled) {
        DrawBinderListDisabledFolderAccent(drawList, rowRect, visual, selected, hovered);
    }

    ImGui::PushID(folder.id);
    if (IsInlineRenamingFolder(&folder)) {
        DrawExplorerInlineFolderEditContent(layout, rowRect, true);
        ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
        ImGui::PopID();
        return;
    }

    ImGui::SetCursorScreenPos(rowRect.Min);
    const float rowHitWidth = std::max(1.0f, layout.actionsX - rowRect.Min.x - ScaleUi(4.0f));
    const bool clicked = ImGui::InvisibleButton(
        "##folder_row",
        ImVec2(rowHitWidth, layout.rowHeight),
        ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDoubleClick);
    const ImGuiID rowId = ImGui::GetItemID();
    if (clicked) {
        SelectExplorerFolder(&folder);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            OpenFolder(&folder, true);
        }
    }
    if (!ActiveExplorerDragPayload() && ImGui::OpenPopupOnItemClick("##binder_folder_actions")) {
        SelectExplorerFolder(&folder);
    }
    if (selected && explorerSelectionScrollPending) {
        ScrollExplorerRowIntoView(rowRect);
        explorerSelectionScrollPending = false;
    }

    if (CanStartOrContinueFolderDrag(rowId) && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
        const int folderId = folder.id;
        ImGui::SetDragDropPayload(kFolderDragPayload, &folderId, sizeof(folderId));
        ImGui::TextUnformatted(folder.name.c_str());
        ImGui::EndDragDropSource();
    }

    const FolderDropZone zone = ResolveFolderDropZone(rowRect);
    const bool into = zone == FolderDropZone::Into;
    const bool showDropPreview = AcceptExplorerListDrop(
        rowRect, rowId, into ? &folder : currentFolder,
        into ? static_cast<int>(folder.items.size()) : rowIndex + (zone == FolderDropZone::After ? 1 : 0),
        true, into ? "explorer_folder_drop" : "explorer_bind_reorder",
        into ? "explorer_folder_into" : "explorer_folder_reorder");

    const float textY = rowRect.Min.y + std::floor((layout.rowHeight - ImGui::GetTextLineHeight()) * 0.5f);
    ImVec4 iconColor = selected || hovered ? visual.headerText : visual.mutedText;
    if (!folderEffectivelyEnabled) {
        iconColor = BinderListDisabledFolderColor(visual, selected, hovered);
    }
    const std::string folderIcon = FolderIconGlyph(folder);
    DrawCenteredIconGlyph(
        drawList,
        folderIcon.c_str(),
        ImRect(ImVec2(layout.iconX, rowRect.Min.y), ImVec2(layout.iconX + layout.iconW, rowRect.Max.y)),
        ImGui::GetColorU32(iconColor));

    const bool hasConditions = HasSelectedCondition(folder.conditions);
    const std::string conditionMarker = std::string(ui_icons::Sliders);
    const std::string disabledMarker = std::string(ui_icons::ToggleOff);
    const ImVec2 conditionMarkerSize = hasConditions ? ImGui::CalcTextSize(conditionMarker.c_str()) : ImVec2(0.0f, 0.0f);
    const ImVec2 disabledMarkerSize = !folderEffectivelyEnabled ? ImGui::CalcTextSize(disabledMarker.c_str()) : ImVec2(0.0f, 0.0f);
    float markerReserve = 0.0f;
    if (!folderEffectivelyEnabled) {
        markerReserve += disabledMarkerSize.x + ScaleUi(12.0f);
    }
    if (hasConditions) {
        markerReserve += conditionMarkerSize.x + ScaleUi(12.0f);
    }
    const ImRect nameRect(
        ImVec2(layout.nameX, rowRect.Min.y),
        ImVec2(layout.actionsX - ScaleUi(8.0f), rowRect.Max.y));
    const std::string folderLabel = EllipsizeText(
        folder.name,
        std::max(0.0f, nameRect.GetWidth() - markerReserve));
    ImVec4 textColor = selected || hovered ? visual.headerText : visual.mutedText;
    if (!folderEffectivelyEnabled) {
        textColor = BinderListDisabledFolderColor(visual, selected, hovered);
    }
    ImGui::PushClipRect(nameRect.Min, nameRect.Max, true);
    drawList->AddText(
        ImVec2(nameRect.Min.x, textY),
        ImGui::GetColorU32(textColor),
        folderLabel.c_str());
    float markerX = nameRect.Max.x - ScaleUi(4.0f);
    if (hasConditions) {
        markerX -= conditionMarkerSize.x;
        DrawCenteredIconGlyph(
            drawList,
            conditionMarker.c_str(),
            ImRect(ImVec2(markerX, rowRect.Min.y), ImVec2(markerX + conditionMarkerSize.x, rowRect.Max.y)),
            ImGui::GetColorU32(visual.faintText));
        markerX -= ScaleUi(12.0f);
    }
    if (!folderEffectivelyEnabled) {
        markerX -= disabledMarkerSize.x;
        DrawCenteredIconGlyph(
            drawList,
            disabledMarker.c_str(),
            ImRect(ImVec2(markerX, rowRect.Min.y), ImVec2(markerX + disabledMarkerSize.x, rowRect.Max.y)),
            ImGui::GetColorU32(BinderListDisabledFolderColor(visual, selected, hovered)));
    }
    ImGui::PopClipRect();

    const float buttonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const ImVec2 buttonSize(buttonSide, buttonSide);
    ImGui::SetCursorScreenPos(ImVec2(
        std::floor(layout.actionsX + layout.actionsW - buttonSide),
        std::floor(rowRect.Min.y + std::max(0.0f, (layout.rowHeight - buttonSide) * 0.5f))));
    if (BinderListFlatIconButton(ui_icons::Bars, "##folder_actions", ui.Text(UiText::ColumnActions), buttonSize)) {
        ImGui::OpenPopup("##binder_folder_actions");
    }
    if (ImGui::BeginPopup("##binder_folder_actions")) {
        if (ImGui::MenuItem(ui.Text(UiText::BinderOpenFolder))) {
            OpenFolder(&folder, true);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem(ui.Text(folder.enabled ? UiText::FolderDisable : UiText::FolderEnable))) {
            folder.enabled = !folder.enabled;
            SaveConfig();
            ImGui::CloseCurrentPopup();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ui.Text(UiText::AddBind))) {
            OpenFolder(&folder, true);
            StartEditing(-1, true);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem(ui.Text(UiText::FolderAdd))) {
            OpenFolder(&folder, true);
            BeginInlineCreateFolder(&folder);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem(ui.Text(UiText::ActionMoveTo))) {
            SelectExplorerFolder(&folder);
            moveFolderTarget = folder.id;
            moveFolderPopupPending = true;
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem(ui.Text(UiText::FolderRename))) {
            SelectExplorerFolder(&folder);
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
        const bool canDelete = CanDeleteFolder(&folder);
        if (!canDelete) {
            ImGui::BeginDisabled();
        }
        if (ImGui::MenuItem(ui.Text(UiText::Delete)) && canDelete) {
            SelectExplorerFolder(&folder);
            folderDeleteTarget = &folder;
            folderDeletePopupPending = true;
            ImGui::CloseCurrentPopup();
        }
        if (!canDelete) {
            ImGui::EndDisabled();
        }
        ImGui::EndPopup();
    }
    if (showDropPreview) {
        ImGui::PushClipRect(rowRect.Min, rowRect.Max, true);
        DrawFolderDropPreview(rowRect, zone);
        ImGui::PopClipRect();
    }
    ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
    ImGui::PopID();
}

void BinderModule::Impl::DrawExplorerBindRow(
    const int index,
    const int rowIndex,
    const ExplorerListLayout& layout,
    const ImRect& rowRect,
    const bool acceptFolderPayload,
    const int visualRowIndex) {
    if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
        return;
    }

    HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
    UiSettings& ui = UiSettings::Instance();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float iconButtonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const ImVec2 iconButtonSize(iconButtonSide, iconButtonSide);
    const float actionButtonGap = ScaleUi(4.0f);
    const bool rowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
        && ImGui::IsMouseHoveringRect(rowRect.Min, rowRect.Max);
    const bool selected = IsExplorerBindSelected(index);
    const bool modernVisual = layout.modernVisual;
    const bool isRunning = IsHotkeyRunning(index);
    const bool isPaused = IsHotkeyPaused(index);
    const bool folderEnabled = IsHotkeyFolderEnabled(hotkey);
    const bool effectivelyEnabled = hotkey.enabled && folderEnabled;
    const bool disabledByFolder = hotkey.enabled && !folderEnabled;

    const int stripeIndex = visualRowIndex >= 0 ? visualRowIndex : rowIndex;
    if (modernVisual) {
        DrawBinderListRowBackground(drawList, rowRect, stripeIndex, selected, rowHovered);
    } else {
        ImVec4 rowBg = style.Colors[ImGuiCol_HeaderHovered];
        rowBg.w = rowHovered ? 0.14f : 0.0f;
        if (stripeIndex % 2 != 0 && !rowHovered && !selected) {
            rowBg = style.Colors[ImGuiCol_FrameBg];
            rowBg.w = 0.10f;
        }
        if (selected) {
            rowBg = style.Colors[ImGuiCol_HeaderActive];
            rowBg.w = 0.26f;
        }
        if (rowBg.w > 0.0f) {
            drawList->AddRectFilled(rowRect.Min, rowRect.Max, ImGui::GetColorU32(rowBg), ScaleUi(2.0f));
        }
        drawList->AddLine(
            ImVec2(rowRect.Min.x, rowRect.Max.y),
            rowRect.Max,
            ImGui::GetColorU32(ImGuiCol_Border, 0.24f),
            1.0f,
            ImDrawFlags_StrokeLegacy);
    }

    ImGui::PushID(hotkey.orderId.c_str());

    const ImRect rowHitRect(
        rowRect.Min,
        ImVec2(std::max(rowRect.Min.x + ScaleUi(1.0f), layout.actionsX - ScaleUi(4.0f)), rowRect.Max.y));
    ImGui::SetCursorScreenPos(rowHitRect.Min);
    const bool bindClicked = ImGui::InvisibleButton(
        "##bind_row",
        rowHitRect.GetSize(),
        ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDoubleClick);
    const ImGuiID rowId = ImGui::GetItemID();
    const bool bindHovered = ImGui::IsItemHovered();
    const bool showBindTooltip = !ActiveExplorerDragPayload() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort);
    if (bindClicked) {
        SelectExplorerBind(index);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            StartEditing(index, false);
        }
    }
    if (!ActiveExplorerDragPayload() && ImGui::OpenPopupOnItemClick("##binder_bind_actions")) {
        SelectExplorerBind(index);
    }
    if (selected && explorerSelectionScrollPending) {
        ScrollExplorerRowIntoView(rowRect);
        explorerSelectionScrollPending = false;
    }

    ImVec4 iconColor = style.Colors[effectivelyEnabled ? ImGuiCol_Text : ImGuiCol_TextDisabled];
    if (modernVisual) {
        const BinderListVisualStyle& visual = BinderListStyleTokens();
        iconColor = !effectivelyEnabled && !isRunning
            ? visual.faintText
            : isPaused
                ? visual.paused
                : isRunning
                    ? visual.running
                    : (selected || bindHovered ? visual.headerText : visual.mutedText);
    } else {
        iconColor.w = effectivelyEnabled ? 0.92f : 0.62f;
        if (selected || bindHovered) {
            iconColor.w = effectivelyEnabled ? 1.0f : 0.78f;
        }
    }
    const std::string bindIcon = BindIconGlyph(hotkey);
    DrawCenteredIconGlyph(
        drawList,
        bindIcon.c_str(),
        ImRect(ImVec2(layout.iconX, rowRect.Min.y), ImVec2(layout.iconX + layout.iconW, rowRect.Max.y)),
        ImGui::GetColorU32(iconColor));

    const ImRect bindRect(
        ImVec2(layout.nameX, rowRect.Min.y),
        ImVec2(layout.nameX + layout.nameW, rowRect.Max.y));
    const float bindPadX = 0.0f;
    const float textAvailableWidth = std::max(0.0f, bindRect.GetWidth() - bindPadX * 2.0f);
    const std::string displayLabel = BuildBindDisplayLabel(hotkey);
    const std::string bindTitle = "\xE2\x84\x96" + std::to_string(hotkey.number) + " " + displayLabel;
    const float launchGap = ScaleUi(6.0f);
    const float titleWidth = ImGui::CalcTextSize(bindTitle.c_str()).x;
    const float minLaunchWidth = ScaleUi(42.0f);
    const float remainingForLaunch = textAvailableWidth - titleWidth - launchGap;
    const bool drawLaunch = remainingForLaunch >= minLaunchWidth;
    const std::string launchLabel = drawLaunch
        ? EllipsizeText(" (" + BuildLaunchCellContent(hotkey).primary + ")", remainingForLaunch)
        : std::string{};
    const float launchWidth = drawLaunch ? ImGui::CalcTextSize(launchLabel.c_str()).x : 0.0f;
    const float titleMaxWidth = std::max(0.0f, textAvailableWidth - (drawLaunch ? launchWidth + launchGap : 0.0f));
    const std::string bindName = EllipsizeText(bindTitle, titleMaxWidth);
    ImVec4 bindNameColor = style.Colors[effectivelyEnabled ? ImGuiCol_Text : ImGuiCol_TextDisabled];
    bindNameColor.w = effectivelyEnabled ? 0.96f : 0.82f;
    ImVec4 launchTextColor = style.Colors[ImGuiCol_TextDisabled];
    launchTextColor.w = effectivelyEnabled ? 0.78f : 0.54f;
    if (modernVisual) {
        const BinderListVisualStyle& visual = BinderListStyleTokens();
        bindNameColor = !effectivelyEnabled ? WithAlpha(visual.mutedText, 0.64f) : visual.headerText;
        launchTextColor = !effectivelyEnabled ? WithAlpha(visual.faintText, 0.58f) : visual.faintText;
        if (!selected && !bindHovered && effectivelyEnabled) {
            bindNameColor.w = 0.92f;
        }
        if (selected || bindHovered) {
            bindNameColor.w = effectivelyEnabled ? 1.0f : 0.72f;
            launchTextColor.w = effectivelyEnabled ? 0.86f : 0.62f;
        }
    } else if (selected) {
        bindNameColor = style.Colors[ImGuiCol_Text];
        launchTextColor.w = 0.86f;
    } else if (bindHovered && effectivelyEnabled) {
        bindNameColor.w = 1.00f;
        launchTextColor.w = 0.88f;
    }

    ImGui::PushClipRect(bindRect.Min, bindRect.Max, true);
    const float textStartX = bindRect.Min.x + bindPadX;
    const float bindTextY = rowRect.Min.y + (rowRect.GetHeight() - ImGui::GetTextLineHeight()) * 0.5f;
    drawList->AddText(
        ImVec2(textStartX, bindTextY),
        ImGui::GetColorU32(bindNameColor),
        bindName.c_str());
    if (drawLaunch) {
        drawList->AddText(
            ImVec2(textStartX + ImGui::CalcTextSize(bindName.c_str()).x + launchGap, bindTextY),
            ImGui::GetColorU32(launchTextColor),
            launchLabel.c_str());
    }
    ImGui::PopClipRect();
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
        const int hotkeyIndex = index;
        ImGui::SetDragDropPayload(kBindDragPayload, &hotkeyIndex, sizeof(hotkeyIndex));
        ImGui::TextUnformatted(bindTitle.c_str());
        ImGui::EndDragDropSource();
    }

    const FolderDropZone zone = ImGui::GetIO().MousePos.y < rowRect.GetCenter().y
        ? FolderDropZone::Before : FolderDropZone::After;
    const bool showDropPreview = AcceptExplorerListDrop(
        rowRect, rowId, currentFolder, rowIndex + (zone == FolderDropZone::After ? 1 : 0),
        acceptFolderPayload, "explorer_bind_reorder", "explorer_folder_reorder");
    if (showBindTooltip) {
        std::vector<std::string> tooltipLines{
            ui.Format(UiText::BindListEntryFormat, hotkey.number, displayLabel.c_str()),
        };
        const std::vector<std::string> launchLabels = BuildLaunchLabels(hotkey);
        if (!launchLabels.empty()) {
            tooltipLines.push_back(JoinLaunchLabels(launchLabels, "\n"));
        }
        if (disabledByFolder) {
            tooltipLines.push_back(ui.Text(UiText::BindFolderDisabledTooltip));
        }
        ImGui::SetTooltip("%s", JoinLaunchLabels(tooltipLines, "\n").c_str());
    }

    const float actionGroupWidth = iconButtonSize.x * 5.0f + actionButtonGap * 4.0f;
    const auto drawActionButton = [&](const char* icon, const char* id, const char* tooltip, ImVec4 color = ImVec4(0.0f, 0.0f, 0.0f, -1.0f)) {
        return modernVisual
            ? BinderListFlatIconButton(icon, id, tooltip, iconButtonSize, color)
            : SmallIconActionButton(icon, id, tooltip, iconButtonSize);
    };
    ImGui::SetCursorScreenPos(ImVec2(
        std::floor(layout.actionsX + layout.actionsW - actionGroupWidth),
        std::floor(rowRect.Min.y + std::max(0.0f, (layout.rowHeight - iconButtonSize.y) * 0.5f))));
    if (drawActionButton(
            hotkey.enabled ? ui_icons::ToggleOn : ui_icons::ToggleOff,
            "##enabled",
            ui.Text(UiText::Enabled),
            hotkey.enabled ? BinderListStyleTokens().enabled : BinderListStyleTokens().faintText)) {
        hotkey.enabled = !hotkey.enabled;
        SaveConfig();
    }
    ImGui::SameLine(0.0f, actionButtonGap);
    if (!isRunning) {
        ImGui::BeginDisabled(!effectivelyEnabled);
        if (drawActionButton(ui_icons::Play, "##run", ui.Text(UiText::Run), BinderListStyleTokens().running)) {
            TryEnqueueHotkey(index, 0, "manual", "");
        }
        if (disabledByFolder && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", ui.Text(UiText::BindFolderDisabledTooltip));
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, actionButtonGap);
        ImGui::Dummy(iconButtonSize);
    } else if (isPaused) {
        if (drawActionButton(ui_icons::Play, "##resume", ui.Text(UiText::Resume), BinderListStyleTokens().running)) {
            ResumeHotkey(index);
        }
        ImGui::SameLine(0.0f, actionButtonGap);
        if (drawActionButton(ui_icons::Stop, "##stop", ui.Text(UiText::Stop), BinderListStyleTokens().danger)) {
            StopHotkey(index);
        }
    } else {
        if (drawActionButton(ui_icons::Pause, "##pause", ui.Text(UiText::Pause), BinderListStyleTokens().paused)) {
            PauseHotkey(index);
        }
        ImGui::SameLine(0.0f, actionButtonGap);
        if (drawActionButton(ui_icons::Stop, "##stop", ui.Text(UiText::Stop), BinderListStyleTokens().danger)) {
            StopHotkey(index);
        }
    }
    ImGui::SameLine(0.0f, actionButtonGap);
    if (drawActionButton(ui_icons::Edit, "##edit", ui.Text(UiText::Edit))) {
        SelectExplorerBind(index);
        StartEditing(index, false);
    }
    ImGui::SameLine(0.0f, actionButtonGap);
    if (drawActionButton(ui_icons::Bars, "##more", ui.Text(UiText::ColumnActions))) {
        ImGui::OpenPopup("##binder_bind_actions");
    }
    if (ImGui::BeginPopup("##binder_bind_actions")) {
        if (!hotkey.enabled) {
            ImGui::BeginDisabled();
        }
        if (ImGui::MenuItem(ui.Text(UiText::ShowInQuickMenu), nullptr, hotkey.quickMenu)) {
            hotkey.quickMenu = !hotkey.quickMenu;
            SaveConfig();
        }
        if (!hotkey.enabled) {
            ImGui::EndDisabled();
        }
        if (ImGui::MenuItem(ui.Text(UiText::ActionMoveTo))) {
            SelectExplorerBind(index);
            moveBindTarget = index;
            moveBindPopupPending = true;
        }
        if (ImGui::MenuItem(ui.Text(UiText::ActionDuplicate))) {
            SelectExplorerBind(index);
            DuplicateHotkeyAt(index);
        }
        if (ImGui::MenuItem(ui.Text(UiText::ActionBindLines))) {
            SelectExplorerBind(index);
            bindLinesTarget = index;
            bindLinesPopupPending = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ui.Text(UiText::Delete))) {
            SelectExplorerBind(index);
            bindDeleteTarget = index;
            bindDeletePopupPending = true;
        }
        ImGui::EndPopup();
    }

    if (showDropPreview) {
        ImGui::PushClipRect(rowRect.Min, rowRect.Max, true);
        DrawFolderDropPreview(rowRect, zone);
        ImGui::PopClipRect();
    }
    ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
    ImGui::PopID();
}

void BinderModule::Impl::DrawExplorerKeyboardShortcuts(const bool focused) {
    if (!focused || ActiveExplorerDragPayload() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)
        || folderInlineEdit.mode != FolderInlineEditMode::None) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !bindSearch.empty()) {
        bindSearch.clear();
        ImGui::ClearActiveID();
        return;
    }

    if (ImGui::GetActiveID() != 0 || ImGui::GetIO().WantTextInput) {
        return;
    }

    if (!Trim(bindSearch).empty()) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        MoveExplorerSelection(-1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        MoveExplorerSelection(1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        const int bindIndex = explorerSelection.kind == ExplorerSelectionKind::Bind
            ? FindHotkeyIndexByOrderId(explorerSelection.bindOrderId)
            : selectedBindIndex;
        if (bindIndex >= 0 && bindIndex < static_cast<int>(hotkeys.size())) {
            StartEditing(bindIndex, false);
        } else if (selectedFolder && selectedFolder != currentFolder) {
            OpenFolder(selectedFolder, true);
        }
    } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) {
        NavigateUp();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        const int bindIndex = explorerSelection.kind == ExplorerSelectionKind::Bind
            ? FindHotkeyIndexByOrderId(explorerSelection.bindOrderId)
            : selectedBindIndex;
        if (bindIndex >= 0 && bindIndex < static_cast<int>(hotkeys.size())) {
            bindDeleteTarget = bindIndex;
            bindDeletePopupPending = true;
        } else if (CanDeleteFolder(selectedFolder)) {
            folderDeleteTarget = selectedFolder;
            folderDeletePopupPending = true;
        }
    } else if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
        if (selectedFolder && selectedFolder != currentFolder) {
            BeginInlineRenameFolder(selectedFolder);
        }
    }
}

void BinderModule::Impl::DrawExplorerSearchResults() {
    const std::wstring query = binder_tags::FoldUtf8(Trim(bindSearch));
    if (query.empty()) {
        return;
    }
    UiSettings& ui = UiSettings::Instance();
    const BinderListVisualStyle& visual = BinderListStyleTokens();

    struct SearchResult {
        const BinderCategory* category;
        FolderNode* parent;
        FolderNode* folder;
        int bindIndex;
        ImGuiID id;
    };
    std::vector<SearchResult> results;
    for (const BinderCategory& category : categories) {
        if (binder_tags::FoldUtf8(category.name).find(query) != std::wstring::npos) {
            results.push_back({ &category, nullptr, nullptr, -1, ImHashStr(category.id.c_str(), 0, 1) });
        }
    }
    const auto collect = [&](auto&& self, const BinderCategory& category, FolderNode* parent, const std::string& path) -> void {
        const std::vector<ExplorerItem>& items = parent ? parent->items : category.rootItems;
        for (const ExplorerItem& item : items) {
            if (item.kind == ExplorerItemKind::Folder) {
                FolderNode* child = FindFolderByNameInDirectory(category, parent, item.key);
                if (!child) {
                    continue;
                }
                const std::string childPath = path.empty() ? child->name : path + '/' + child->name;
                if (binder_tags::FoldUtf8(category.name + " " + child->name + " " + childPath).find(query) != std::wstring::npos) {
                    results.push_back({ &category, parent, child, -1, ImHashData(&child->id, sizeof(child->id), 2) });
                }
                self(self, category, child, childPath);
            } else {
                const int index = FindHotkeyIndexByOrderId(item.key);
                if (index < 0) {
                    continue;
                }
                const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
                if (hotkey.categoryId == category.id
                    && binder_tags::FoldUtf8(category.name + " " + hotkey.label + " " + hotkey.command + " " + path).find(query) != std::wstring::npos) {
                    results.push_back({ &category, parent, nullptr, index, ImHashData(&hotkey.runtimeId, sizeof(hotkey.runtimeId), 3) });
                }
            }
        }
    };
    for (const BinderCategory& category : categories) {
        collect(collect, category, nullptr, {});
    }

    if (results.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, visual.faintText);
        ImGui::TextUnformatted(ui.Text(UiText::MiscVariablesCatalogEmpty));
        ImGui::PopStyleColor();
        return;
    }

    const auto openResult = [&](const SearchResult& result) {
        SelectCategory(result.category->id);
        bindSearch.clear();
        if (result.bindIndex >= 0) {
            OpenFolder(result.parent, true);
            SelectExplorerBind(result.bindIndex, true);
            StartEditing(result.bindIndex, false);
        } else {
            OpenFolder(result.folder, true);
        }
    };

    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, WithAlpha(visual.searchBg, 0.48f));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, visual.separator);
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, WithAlpha(visual.panelBorder, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, WithAlpha(visual.rowAlt, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, visual.rowAlt);
    ImGui::PushStyleColor(ImGuiCol_Header, visual.rowSelected);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, visual.rowHover);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, visual.rowSelectedHover);
    if (ImGui::BeginTable(
            "##binder_explorer_search_results",
            2,
            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
            ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnName), ImGuiTableColumnFlags_WidthStretch, 0.70f);
        ImGui::TableSetupColumn(ui.Text(UiText::Folder), ImGuiTableColumnFlags_WidthStretch, 0.30f);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImGuiStorage* storage = ImGui::GetStateStorage();
        const ImGuiID selectionKey = ImGui::GetID("##selected_search_result");
        const ImGuiID queryKey = ImGui::GetID("##search_result_query");
        const int queryHash = static_cast<int>(ImHashData(query.data(), query.size() * sizeof(wchar_t)));
        if (storage->GetInt(queryKey) != queryHash) {
            storage->SetInt(queryKey, queryHash);
            storage->SetInt(selectionKey, 0);
            ImGui::SetScrollY(0.0f);
        }
        ImGuiID selected = static_cast<ImGuiID>(storage->GetInt(selectionKey));
        int scrollToIndex = -1;
        const SearchResult* toOpen = nullptr;
        if (ImGui::IsWindowFocused() && ImGui::GetActiveID() == 0 && !ImGui::GetIO().WantTextInput
            && !ActiveExplorerDragPayload()
            && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
            const int move = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? -1 : ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : 0;
            const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
            if (move != 0 || enter) {
                const auto it = std::find_if(results.begin(), results.end(), [selected](const SearchResult& result) {
                    return selected == result.id;
                });
                if (move != 0) {
                    const int count = static_cast<int>(results.size());
                    scrollToIndex = it == results.end()
                        ? (move > 0 ? 0 : count - 1)
                        : std::clamp(static_cast<int>(it - results.begin()) + move, 0, count - 1);
                    selected = results[static_cast<std::size_t>(scrollToIndex)].id;
                    storage->SetInt(selectionKey, static_cast<int>(selected));
                } else if (it != results.end()) {
                    toOpen = &*it;
                }
            }
        }

        const float cellHeight = ImGui::GetFrameHeight();
        const float rowHeight = cellHeight + ImGui::GetStyle().CellPadding.y * 2.0f;
        const float padX = ScaleUi(4.0f);
        const auto drawCellText = [&](const ImRect& cell, const std::string& text, ImVec4 color) {
            const std::string clipped = EllipsizeText(text, std::max(0.0f, cell.GetWidth() - padX * 2.0f));
            ImGui::PushClipRect(cell.Min, cell.Max, true);
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(cell.Min.x + padX, cell.Min.y + std::floor((cell.GetHeight() - ImGui::GetTextLineHeight()) * 0.5f)),
                ImGui::GetColorU32(color), clipped.c_str());
            ImGui::PopClipRect();
            if (!ActiveExplorerDragPayload() && clipped != text && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::SetTooltip("%s", text.c_str());
            }
        };
        const auto selectResult = [&](const SearchResult& result) {
            selected = result.id;
            storage->SetInt(selectionKey, static_cast<int>(selected));
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                toOpen = &result;
            }
        };

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(results.size()), rowHeight);
        if (scrollToIndex >= 0) {
            clipper.IncludeItemByIndex(scrollToIndex);
        }
        while (!toOpen && clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd && !toOpen; ++i) {
                const SearchResult& result = results[static_cast<std::size_t>(i)];
                const bool inActiveCategory = result.category->id == ActiveCategory().id;
                const HotkeyEntry* hotkey = result.bindIndex >= 0 ? &hotkeys[static_cast<std::size_t>(result.bindIndex)] : nullptr;
                ImGui::PushID(static_cast<int>(result.id));
                ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);
                if (ImGui::TableSetColumnIndex(0)) {
                    const ImVec2 pos = ImGui::GetCursorScreenPos();
                    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                    const ImRect cell(pos, ImVec2(pos.x + width, pos.y + cellHeight));
                    if (ImGui::Selectable("##result", selected == result.id,
                            ImGuiSelectableFlags_AllowDoubleClick, cell.GetSize())) {
                        selectResult(result);
                    }
                    const std::string label = hotkey ? BindIconGlyph(*hotkey) + " " + BuildBindDisplayLabel(*hotkey)
                        : result.folder ? FolderIconGlyph(*result.folder) + " " + result.folder->name
                        : std::string(ui_icons::Folder) + " " + result.category->name;
                    drawCellText(cell, label, visual.headerText);
                    if (i == scrollToIndex) {
                        ScrollExplorerRowIntoView(cell);
                    }
                    if (inActiveCategory && (hotkey || (result.folder && CanStartOrContinueFolderDrag(ImGui::GetItemID())))
                        && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
                        if (result.folder) {
                            ImGui::SetDragDropPayload(kFolderDragPayload, &result.folder->id, sizeof(result.folder->id));
                        } else {
                            ImGui::SetDragDropPayload(kBindDragPayload, &result.bindIndex, sizeof(result.bindIndex));
                        }
                        ImGui::TextUnformatted(label.c_str());
                        ImGui::EndDragDropSource();
                    }
                    if (result.folder) {
                        DrawExplorerDirectoryDropTarget(
                            cell, result.folder, "explorer_search_folder_drop", inActiveCategory, false, true);
                    }
                }
                if (ImGui::TableSetColumnIndex(1)) {
                    const ImVec2 pos = ImGui::GetCursorScreenPos();
                    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                    const ImRect cell(pos, ImVec2(pos.x + width, pos.y + cellHeight));
                    if (ImGui::Selectable("##search_path_drop", selected == result.id,
                            ImGuiSelectableFlags_AllowDoubleClick, cell.GetSize())) {
                        selectResult(result);
                    }
                    const std::string path = result.parent
                        ? result.category->name + " / " + JoinPath(BuildFolderPath(result.parent))
                        : result.category->name;
                    drawCellText(cell, path, visual.faintText);
                    DrawExplorerDirectoryDropTarget(
                        cell, result.parent, "explorer_search_path_drop", inActiveCategory, false, true);
                }
                ImGui::PopID();
            }
        }
        clipper.End();
        ImGui::EndTable();
        if (toOpen) {
            openResult(*toOpen);
        }
    }
    ImGui::PopStyleColor(8);
}

void BinderModule::Impl::DrawExplorerEmptyAreaContextMenu(const char* popupId) {
    if (ImGui::BeginPopupContextItem(popupId)) {
        UiSettings& ui = UiSettings::Instance();
        if (ImGui::MenuItem(ui.Text(UiText::AddBind))) {
            StartEditing(-1, true);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem(ui.Text(UiText::FolderAdd))) {
            BeginInlineCreateFolder(currentFolder);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void BinderModule::Impl::DrawExplorerDirectory() {
    FolderNode* const directory = currentFolder;
    const std::vector<ExplorerItem>& items = ItemsForFolder(directory);
    const int itemCount = static_cast<int>(items.size());

    UiSettings& ui = UiSettings::Instance();
    const BinderListVisualStyle& visual = BinderListStyleTokens();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float iconButtonSide = std::ceil(ImGui::GetFrameHeight() - ScaleUi(1.0f));
    const float availableWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float columnGap = ScaleUi(8.0f);
    const float minNameWidth = ScaleUi(90.0f);

    ExplorerListLayout layout;
    layout.width = availableWidth;
    layout.rowHeight = std::max(ImGui::GetFrameHeight() + ScaleUi(2.0f), ScaleUi(28.0f));
    layout.headerHeight = std::max(ImGui::GetTextLineHeight() + ScaleUi(10.0f), ScaleUi(26.0f));
    layout.iconW = std::ceil(iconButtonSide + ScaleUi(18.0f));
    layout.actionsW = std::ceil(iconButtonSide * 5.0f + ScaleUi(4.0f) * 4.0f + ScaleUi(8.0f));
    layout.actionsW = std::max(1.0f, layout.actionsW);
    layout.modernVisual = true;

    layout.iconX = start.x;
    const float nameWidth = std::min(minNameWidth, std::max(1.0f, layout.width - layout.iconW - layout.actionsW - columnGap));
    layout.actionsX = std::max(start.x + layout.iconW + nameWidth + columnGap, start.x + layout.width - layout.actionsW);
    layout.nameX = layout.iconX + layout.iconW;
    layout.nameW = std::max(1.0f, layout.actionsX - layout.nameX - columnGap);

    const ImRect headerRect(start, ImVec2(start.x + layout.width, start.y + layout.headerHeight));
    drawList->AddLine(
        ImVec2(headerRect.Min.x, headerRect.Max.y),
        headerRect.Max,
        ImGui::GetColorU32(visual.separator),
        1.0f,
        ImDrawFlags_StrokeLegacy);

    const auto drawHeaderLabel = [&](const char* label, float x, float width, const char* tooltip, bool centered) {
        if (label == nullptr) {
            label = "";
        }
        const ImRect cell(ImVec2(x, headerRect.Min.y), ImVec2(x + width, headerRect.Max.y));
        const float padX = ScaleUi(6.0f);
        const std::string clipped = EllipsizeText(label, std::max(0.0f, cell.GetWidth() - padX * 2.0f));
        const ImVec2 labelSize = ImGui::CalcTextSize(clipped.c_str());
        const float textX = centered
            ? std::floor(cell.Min.x + std::max(0.0f, (cell.GetWidth() - labelSize.x) * 0.5f))
            : std::floor(cell.Min.x + padX);
        const float textY = std::floor(cell.Min.y + std::max(0.0f, (cell.GetHeight() - labelSize.y) * 0.5f));
        ImGui::PushClipRect(cell.Min, cell.Max, true);
        drawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(visual.faintText), clipped.c_str());
        ImGui::PopClipRect();
        if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsMouseHoveringRect(cell.Min, cell.Max, true)) {
            ImGui::SetTooltip("%s", tooltip);
        }
    };

    drawHeaderLabel("", layout.iconX, layout.iconW, nullptr, true);
    drawHeaderLabel(ui.Text(UiText::ColumnName), layout.nameX, layout.nameW, nullptr, false);
    drawHeaderLabel(ui.Text(UiText::ColumnActions), layout.actionsX, layout.actionsW, nullptr, true);

    ImGui::Dummy(ImVec2(layout.width, layout.headerHeight));

    ImGuiListClipper clipper;
    clipper.Begin(itemCount, layout.rowHeight);
    if (explorerSelectionScrollPending) {
        const int selectedIndex = FindExplorerSelectionIndex(items, directory);
        if (selectedIndex >= 0) {
            clipper.IncludeItemByIndex(selectedIndex);
        } else {
            explorerSelectionScrollPending = false;
        }
    }
    while (clipper.Step()) {
        for (int rowIndex = clipper.DisplayStart; rowIndex < clipper.DisplayEnd; ++rowIndex) {
            const ExplorerItem& item = items[static_cast<std::size_t>(rowIndex)];
            const ImVec2 rowPos = ImGui::GetCursorScreenPos();
            const ImRect rowRect(rowPos, ImVec2(rowPos.x + layout.width, rowPos.y + layout.rowHeight));
            if (item.kind == ExplorerItemKind::Folder) {
                if (FolderNode* folder = FindFolderByNameInDirectory(directory, item.key)) {
                    DrawExplorerFolderRow(*folder, rowIndex, layout, rowRect);
                }
            } else {
                const int index = FindHotkeyIndexByOrderId(item.key);
                if (index >= 0) {
                    DrawExplorerBindRow(index, rowIndex, layout, rowRect);
                }
            }
            if (directory != currentFolder || editor.active || static_cast<int>(items.size()) != itemCount) {
                clipper.End();
                ImGui::Dummy(ImVec2(0.0f, 0.0f));
                return;
            }
            ImGui::SetCursorScreenPos(ImVec2(rowRect.Min.x, rowRect.Max.y));
        }
    }

    const bool creating = folderInlineEdit.mode == FolderInlineEditMode::Create
        && folderInlineEdit.parent == directory;
    if (creating) {
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const ImRect rowRect(rowPos, ImVec2(rowPos.x + layout.width, rowPos.y + layout.rowHeight));
        DrawExplorerInlineFolderEditRow(static_cast<int>(items.size()), layout, rowRect);
    }

    const bool showEmptyMessage = items.empty() && !creating;
    const float bottomSlack = ImGui::GetStyle().ItemSpacing.y + ScaleUi(2.0f);
    const float availableHeight = ImGui::GetContentRegionAvail().y - bottomSlack;
    if (showEmptyMessage || availableHeight > ScaleUi(8.0f)) {
        const ImVec2 dropPos = ImGui::GetCursorScreenPos();
        const float dropHeight = showEmptyMessage ? std::max(layout.rowHeight, availableHeight) : availableHeight;
        const ImRect dropRect(dropPos, ImVec2(dropPos.x + layout.width, dropPos.y + dropHeight));
        ImGui::InvisibleButton("##explorer_empty_area_drop", dropRect.GetSize());
        const ImGuiID dropId = ImGui::GetItemID();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            ClearExplorerSelection();
        }
        DrawExplorerEmptyAreaContextMenu("##explorer_empty_area_context");
        if (showEmptyMessage) {
            drawList->AddText(
                ImVec2(dropRect.Min.x + ScaleUi(12.0f),
                    dropRect.Min.y + std::floor((layout.rowHeight - ImGui::GetTextLineHeight()) * 0.5f)),
                ImGui::GetColorU32(visual.faintText),
                ui.Text(UiText::BinderEmptyFolder));
        }
        if (AcceptExplorerListDrop(dropRect, dropId, directory, static_cast<int>(ItemsForFolder(directory).size()),
                true, "explorer_empty_drop", "explorer_empty_drop")) {
            DrawFolderDropPreview(dropRect, items.empty() ? FolderDropZone::Into : FolderDropZone::Before);
        }
    }

    // The custom list advances layout with SetCursorScreenPos(); commit the final
    // position even when the list overflows and no empty-area item is emitted.
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void BinderModule::Impl::DrawExplorerPane() {
    EnsureRootFolder();
    DrawExplorerToolbar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ScaleUi(2.0f));

    const bool searchActive = !Trim(bindSearch).empty();
    const bool wasEditing = folderInlineEdit.mode != FolderInlineEditMode::None;
    if (searchActive) {
        DrawExplorerSearchResults();
    } else {
        ImGui::PushID(ActiveCategory().id.c_str());
        ImGui::PushID(currentFolder ? currentFolder->id : 0);
        if (ImGui::BeginChild("##binder_explorer_directory", ImVec2(0.0f, 0.0f))) {
            DrawExplorerDirectory();
        }
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::PopID();
    }
    if (!wasEditing && !editor.active) {
        DrawExplorerKeyboardShortcuts(ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows));
    }

    DrawBindDeletePopup();
}
