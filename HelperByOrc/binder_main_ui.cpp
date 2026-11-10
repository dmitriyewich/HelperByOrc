#include "binder_module_impl.h"

void BinderModule::Impl::DrawCategoryTabs() {
    EnsureCategories();
    UiSettings& ui = UiSettings::Instance();
    struct PendingCategoryMove {
        std::string categoryId;
        int offset = 0;
    };
    std::optional<PendingCategoryMove> pendingMove;
    struct PendingCategoryDrop {
        std::string categoryId;
        int bindIndex;
    };
    std::optional<PendingCategoryDrop> pendingDrop;
    const std::string requestedCategoryId = categoryTabSelectionTargetId;
    const bool dragging = ActiveExplorerDragPayload() != nullptr;

    const std::string tabBarId = "##binder_category_tabs_" + std::to_string(categoryTabOrderRevision);
    if (!ImGui::BeginTabBar(tabBarId.c_str(), ImGuiTabBarFlags_FittingPolicyScroll)) {
        return;
    }

    for (std::size_t i = 0; i < categories.size(); ++i) {
        BinderCategory& category = categories[i];
        const std::string categoryId = category.id;
        ImGuiTabItemFlags flags = ImGuiTabItemFlags_NoPushId;
        if (requestedCategoryId == categoryId || (dragging && activeCategoryId == categoryId)) {
            flags |= ImGuiTabItemFlags_SetSelected;
        }
        const std::string label = category.name + "###binder_category_" + categoryId;
        const bool tabOpen = ImGui::BeginTabItem(label.c_str(), nullptr, flags);
        if (tabOpen && (!dragging || activeCategoryId == categoryId)
            && (requestedCategoryId.empty() || requestedCategoryId == categoryId)) {
            SelectCategory(categoryId);
            categoryTabSelectionTargetId.clear();
        }

        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload =
                    ImGui::AcceptDragDropPayload(kBindDragPayload)) {
                if (payload->Data != nullptr && payload->DataSize == sizeof(int)) {
                    pendingDrop = PendingCategoryDrop{ categoryId, *static_cast<const int*>(payload->Data) };
                }
            }
            int folderId = 0;
            if (TryGetExplorerFolderDragId(ActiveExplorerDragPayload(), folderId)) {
                bool noop = false;
                if (categoryId != activeCategoryId
                    || (CanMoveFolderToExplorerDirectory(folderId, nullptr, static_cast<int>(ActiveRootItems().size()), &noop) && !noop)) {
                    folderDropTarget_ = FolderDropTarget{ nullptr, 0, "category_tab_drop", categoryId };
                    ImGui::SetTooltip("%s", category.name.c_str());
                }
            }
            ImGui::EndDragDropTarget();
        }

        const std::string contextId = "##binder_category_context_" + categoryId;
        if (!dragging && ImGui::BeginPopupContextItem(contextId.c_str())) {
            if (ImGui::MenuItem(ui.Text(UiText::FolderRename))) {
                BeginRenameCategory(categoryId);
            }
            if (ImGui::MenuItem(ui.Text(UiText::ShowInQuickMenu), nullptr, category.quickMenu)) {
                category.quickMenu = !category.quickMenu;
                SaveConfig();
            }
            if (ImGui::MenuItem(ui.Text(UiText::CategoryQuickMenuConditions))) {
                categoryConditionsTargetId = categoryId;
                categoryConditionsPopupPending = true;
            }
            ImGui::Separator();
            const bool canMoveLeft = i > 0;
            if (!canMoveLeft) {
                ImGui::BeginDisabled();
            }
            if (ImGui::MenuItem(ui.Text(UiText::CategoryMoveLeft)) && canMoveLeft) {
                pendingMove = PendingCategoryMove{ categoryId, -1 };
            }
            if (!canMoveLeft) {
                ImGui::EndDisabled();
            }
            const bool canMoveRight = i + 1 < categories.size();
            if (!canMoveRight) {
                ImGui::BeginDisabled();
            }
            if (ImGui::MenuItem(ui.Text(UiText::CategoryMoveRight)) && canMoveRight) {
                pendingMove = PendingCategoryMove{ categoryId, 1 };
            }
            if (!canMoveRight) {
                ImGui::EndDisabled();
            }
            ImGui::Separator();
            const bool canDelete = categories.size() > 1;
            if (!canDelete) {
                ImGui::BeginDisabled();
            }
            if (ImGui::MenuItem(ui.Text(UiText::Delete)) && canDelete) {
                categoryDeleteTargetId = categoryId;
                categoryDeleteMoveTargetId.clear();
                for (const BinderCategory& target : categories) {
                    if (target.id != categoryId) {
                        categoryDeleteMoveTargetId = target.id;
                        break;
                    }
                }
                categoryDeletePopupPending = true;
            }
            if (!canDelete) {
                ImGui::EndDisabled();
            }
            ImGui::EndPopup();
        }

        if (tabOpen) {
            ImGui::EndTabItem();
        }
    }

    if (ImGui::TabItemButton("+##binder_add_category", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip)) {
        BinderCategory category = MakeDefaultCategory();
        category.name = NextCategoryName();
        const std::string id = category.id;
        categories.push_back(std::move(category));
        ++categoryTabOrderRevision;
        SelectCategory(id);
        BeginRenameCategory(id);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::CategoryAdd));
    }

    ImGui::EndTabBar();
    if (pendingDrop) {
        MoveBindToCategoryRoot(pendingDrop->bindIndex, pendingDrop->categoryId, "category_tab_drop");
    }
    if (pendingMove) {
        MoveCategoryByOffset(pendingMove->categoryId, pendingMove->offset);
    }
}

void BinderModule::Impl::DrawCategoryPopups() {
    UiSettings& ui = UiSettings::Instance();

    if (!categoryConditionsTargetId.empty()) {
        BinderCategory* category = FindCategoryById(categoryConditionsTargetId);
        if (category) {
            if (DrawConditionFlagsPopup(
                    "##binder_category_conditions",
                    categoryConditionsPopupPending,
                    UiText::CategoryConditions,
                    category->conditions,
                    &category->conditionsCombine)) {
                SaveConfig();
            }
            if (!categoryConditionsPopupPending && !ImGui::IsPopupOpen("##binder_category_conditions")) {
                categoryConditionsTargetId.clear();
            }
        } else {
            categoryConditionsPopupPending = false;
            categoryConditionsTargetId.clear();
        }
    }

    if (categoryRenamePopupPending) {
        ImGui::OpenPopup("##binder_category_rename");
        categoryRenamePopupPending = false;
    }
    if (ImGui::BeginPopupModal("##binder_category_rename", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        BinderCategory* category = FindCategoryById(categoryRenameTargetId);
        if (!category) {
            categoryRenameTargetId.clear();
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }

        ImGui::TextUnformatted(ui.Text(UiText::CategoryRenameTitle));
        ImGui::Separator();
        InputTextString("##binder_category_name", categoryRenameBuffer, ImGuiInputTextFlags_AutoSelectAll, 128);
        bool save = ImGui::Button(ui.Text(UiText::Save));
        ImGui::SameLine();
        const bool cancel = ImGui::Button(ui.Text(UiText::Cancel));
        if (ImGui::Shortcut(ImGuiKey_Enter, ImGuiInputFlags_RouteFocused | ImGuiInputFlags_RouteOverActive)) {
            save = true;
        }
        if (save) {
            const std::string name = SanitizeFolderName(categoryRenameBuffer);
            if (name.empty()) {
                Notify(NotificationGroup::Validation, NotificationSeverity::Error, ui.Text(UiText::ValidationCategoryNameRequired), 2200.0);
                categoryRenamePopupPending = true;
            } else if (!CategoryNameUnique(name, category)) {
                Notify(NotificationGroup::Validation, NotificationSeverity::Error, ui.Text(UiText::ValidationCategoryNameUnique), 2200.0);
                categoryRenamePopupPending = true;
            } else {
                category->name = name;
                categoryRenameTargetId.clear();
                SaveConfig();
                ImGui::CloseCurrentPopup();
            }
        } else if (cancel) {
            categoryRenameTargetId.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (categoryDeletePopupPending) {
        ImGui::OpenPopup("##binder_category_delete");
        categoryDeletePopupPending = false;
    }
    if (ImGui::BeginPopupModal("##binder_category_delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        BinderCategory* category = FindCategoryById(categoryDeleteTargetId);
        if (!category || categories.size() <= 1) {
            categoryDeleteTargetId.clear();
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }

        ImGui::TextWrapped("%s", ui.Text(UiText::DeleteCategoryQuestion));
        ImGui::TextDisabled("%s", category->name.c_str());
        ImGui::Spacing();
        if (ImGui::BeginCombo(
                ui.Text(UiText::CategoryMoveContentsTarget),
                FindCategoryById(categoryDeleteMoveTargetId) ? FindCategoryById(categoryDeleteMoveTargetId)->name.c_str() : "")) {
            for (const BinderCategory& target : categories) {
                if (target.id == category->id) {
                    continue;
                }
                const bool selected = target.id == categoryDeleteMoveTargetId;
                ImGui::PushID(target.id.c_str());
                const std::string label = target.name + "###move_contents";
                if (ImGui::Selectable(label.c_str(), selected)) {
                    categoryDeleteMoveTargetId = target.id;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }

        if (ImGui::Button(ui.Text(UiText::Cancel))) {
            categoryDeleteTargetId.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(ui.Text(UiText::DeleteCategoryMoveContents))) {
            DeleteCategory(categoryDeleteTargetId, categoryDeleteMoveTargetId, false);
            categoryDeleteTargetId.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(ui.Text(UiText::DeleteCategoryAll))) {
            DeleteCategory(categoryDeleteTargetId, {}, true);
            categoryDeleteTargetId.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void BinderModule::Impl::DeleteFolderFromList(FolderNode* folder, const bool keepContents) {
    if (keepContents) {
        NormalizeExplorerOrders();
    }
    FolderNode* parent = folder->parent;
    auto& siblings = parent ? parent->children : ActiveFolders();
    const std::vector<std::string> removedPath = BuildFolderPath(folder);
    const ExplorerItem removedItem{ ExplorerItemKind::Folder, folder->name };
    const std::vector<ExplorerItem> beforeItems = ItemsForFolder(parent);
    const auto willDelete = [folder, keepContents](const FolderNode* node) {
        return keepContents ? node == folder : IsUnderOrEqual(folder, node);
    };
    const bool currentRemoved = willDelete(currentFolder);
    const bool selectionRemoved = willDelete(selectedFolder);
    if (willDelete(folderConditionsTarget)) {
        folderConditionsTarget = nullptr;
        folderConditionsPopupPending = false;
    }
    if (willDelete(folderIconTarget)) {
        folderIconTarget = nullptr;
        folderIconPopupPending = false;
    }
    if (willDelete(folderInlineEdit.target) || willDelete(folderInlineEdit.parent)) {
        CancelInlineFolderEdit();
    }
    if (folderMoveUndo_
        && (willDelete(FindFolderByIdR(ActiveFolders(), folderMoveUndo_->nodeId))
            || willDelete(FindFolderByIdR(ActiveFolders(), folderMoveUndo_->oldListParentId)))) {
        folderMoveUndo_.reset();
    }

    auto& history = ActiveNavigationBackStack();
    RemoveFolderFromParentOrder(folder);
    if (keepContents) {
        std::unordered_map<std::string, std::string> promotedNames;
        promotedNames.reserve(folder->children.size());
        siblings.reserve(siblings.size() + folder->children.size());
        for (auto& child : folder->children) {
            if (!child) {
                continue;
            }
            const std::string oldName = child->name;
            for (int suffix = 2; !FolderNameUnique(siblings, child->name, folder); ++suffix) {
                child->name = oldName + " " + std::to_string(suffix);
            }
            promotedNames.try_emplace(oldName, child->name);
            child->parent = parent;
            siblings.push_back(std::move(child));
        }

        // Match the original path once, including when a promoted child takes the removed folder's name.
        const auto remapPromotedPath = [&](std::vector<std::string>& path) {
            if (!PathStartsWith(path, removedPath)) {
                return;
            }
            const std::size_t childIndex = removedPath.size();
            if (path.size() > childIndex) {
                const auto child = promotedNames.find(path[childIndex]);
                if (child == promotedNames.end()) {
                    return;
                }
                path[childIndex] = child->second;
            }
            path.erase(path.begin() + (childIndex - 1));
        };
        const std::string& categoryId = ActiveCategory().id;
        for (HotkeyEntry& hotkey : hotkeys) {
            if (hotkey.categoryId == categoryId) {
                remapPromotedPath(hotkey.folderPath);
            }
        }
        for (auto& path : history) {
            remapPromotedPath(path);
        }

        auto& parentItems = ItemsForFolder(parent);
        parentItems.reserve(parentItems.size() + folder->items.size());
        for (ExplorerItem& item : folder->items) {
            if (item.kind == ExplorerItemKind::Folder) {
                const auto child = promotedNames.find(item.key);
                if (child == promotedNames.end()) {
                    continue;
                }
                item.key = child->second;
            }
            parentItems.push_back(std::move(item));
        }
    } else {
        DeleteHotkeysFromFolderPath(removedPath);
        std::erase_if(history, [&](const auto& path) { return PathStartsWith(path, removedPath); });
    }

    if (currentRemoved) {
        currentFolder = parent;
    }
    if (selectionRemoved) {
        ClearExplorerSelection();
    }
    std::erase_if(siblings, [folder](const auto& item) { return item.get() == folder; });
    if ((currentRemoved || selectionRemoved) && currentFolder == parent) {
        SelectExplorerNeighborAfterRemoval(parent, removedItem, beforeItems);
    }
    debuglog::WriteInfo("[binder] folder deleted path=%s keepContents=%d", JoinPath(removedPath).c_str(), keepContents ? 1 : 0);
    SaveConfig();
}

void BinderModule::Impl::DrawFolderPopups() {
    UiSettings& ui = UiSettings::Instance();

    const std::string iconPickerPopup = std::string(ui.Text(UiText::IconPickerTitle)) + "##binder_folder_icon_picker";
    if (folderIconPopupPending) {
        icon_picker::OpenPopup(iconPickerPopup.c_str());
        folderIconPopupPending = false;
    }
    std::string selectedIconId;
    if (icon_picker::DrawPopup(iconPickerState, icon_picker::Options{ iconPickerPopup.c_str(), ImVec2(560.0f, 460.0f) }, selectedIconId)) {
        if (folderIconTarget) {
            folderIconTarget->iconId = icon_registry::NormalizeIconId(selectedIconId);
            SaveConfig();
        }
    }
    if (!ImGui::IsPopupOpen(iconPickerPopup.c_str())) {
        folderIconTarget = nullptr;
    }

    if (folderConditionsTarget) {
        if (DrawConditionFlagsPopup(
                "##binder_folder_conditions",
                folderConditionsPopupPending,
                UiText::FolderConditions,
                folderConditionsTarget->conditions,
                &folderConditionsTarget->conditionsCombine)) {
            SaveConfig();
        }
        if (!folderConditionsPopupPending && !ImGui::IsPopupOpen("##binder_folder_conditions")) {
            folderConditionsTarget = nullptr;
        }
    } else {
        folderConditionsPopupPending = false;
    }

    if (folderDeletePopupPending) {
        ImGui::OpenPopup("##binder_folder_delete");
        folderDeletePopupPending = false;
    }
    if (!ImGui::BeginPopupModal("##binder_folder_delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    if (!CanDeleteFolder(folderDeleteTarget)) {
        folderDeleteTarget = nullptr;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::TextWrapped("%s", ui.Text(UiText::DeleteFolderMoveBindsQuestion));
    ImGui::TextDisabled("%s", folderDeleteTarget->name.c_str());
    const bool cancel = ImGui::Button(ui.Text(UiText::Cancel));
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    const bool keepContents = ImGui::Button(ui.Text(UiText::DeleteFolderMoveContentsHere));
    ImGui::SameLine();
    const bool deleteAll = ImGui::Button(ui.Text(UiText::DeleteFolderAll));
    if (keepContents || deleteAll) {
        DeleteFolderFromList(folderDeleteTarget, keepContents);
    }
    if (cancel || keepContents || deleteAll) {
        folderDeleteTarget = nullptr;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void BinderModule::Impl::DrawBindDeletePopup() {
    if (bindDeletePopupPending) {
        ImGui::OpenPopup("##binder_bind_delete");
        bindDeletePopupPending = false;
    }

    if (ImGui::BeginPopupModal("##binder_bind_delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("%s", UiSettings::Instance().Text(UiText::DeleteSelectedBindQuestion));
        if (bindDeleteTarget >= 0 && bindDeleteTarget < static_cast<int>(hotkeys.size())) {
            ImGui::TextDisabled("%s", hotkeys[static_cast<std::size_t>(bindDeleteTarget)].label.c_str());
        }
        if (ImGui::Button(UiSettings::Instance().Text(UiText::Cancel))) {
            bindDeleteTarget = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button(UiSettings::Instance().Text(UiText::Delete))) {
            if (bindDeleteTarget >= 0 && bindDeleteTarget < static_cast<int>(hotkeys.size())) {
                const HotkeyEntry& target = hotkeys[static_cast<std::size_t>(bindDeleteTarget)];
                const ExplorerItem removedItem{ ExplorerItemKind::Bind, target.orderId };
                const std::vector<ExplorerItem> beforeItems = ItemsForFolder(currentFolder);
                const bool removedFromCurrentDirectory =
                    target.categoryId == ActiveCategory().id && target.folderPath == CurrentFolderPath();
                RemoveBindFromExplorerOrders(target.orderId);
                StopHotkey(bindDeleteTarget);
                hotkeys.erase(hotkeys.begin() + bindDeleteTarget);
                RefreshNumbers();
                SaveConfig();
                if (removedFromCurrentDirectory) {
                    SelectExplorerNeighborAfterRemoval(currentFolder, removedItem, beforeItems);
                } else if (explorerSelection.kind == ExplorerSelectionKind::Bind
                    && explorerSelection.bindOrderId == removedItem.key) {
                    ClearExplorerSelection();
                }
            }
            bindDeleteTarget = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void BinderModule::Impl::DrawMoveBindPopup() {
    if (moveBindPopupPending) {
        ImGui::OpenPopup("##binder_move_bind");
        moveBindPopupPending = false;
    }

    if (!ImGui::BeginPopupModal("##binder_move_bind", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    UiSettings& ui = UiSettings::Instance();
    HotkeyEntry* hotkey = nullptr;
    if (moveBindTarget >= 0 && moveBindTarget < static_cast<int>(hotkeys.size())) {
        hotkey = &hotkeys[static_cast<std::size_t>(moveBindTarget)];
    }

    ImGui::TextUnformatted(ui.Text(UiText::ActionMoveTo));
    ImGui::Separator();

    if (!hotkey) {
        moveBindTarget = -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::TextDisabled("%s", ui.Format(UiText::BindListEntryFormat, hotkey->number, BuildBindDisplayLabel(*hotkey).c_str()).c_str());
    ImGui::Spacing();

    const BinderCategory* targetCategory = nullptr;
    const FolderNode* targetFolder = nullptr;
    const auto drawFolderNode = [&](auto&& self, const BinderCategory& category, const FolderNode& folder) -> void {
        ImGui::PushID(folder.id);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
        if (folder.children.empty()) {
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        }

        const std::string folderLabel = FormatFolderLabel(folder.name);
        const bool opened = ImGui::TreeNodeEx("##move_folder_node", flags, "%s", folderLabel.c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            targetCategory = &category;
            targetFolder = &folder;
        }

        if (opened && !(flags & ImGuiTreeNodeFlags_NoTreePushOnOpen)) {
            for (const auto& child : folder.children) {
                if (child) {
                    self(self, category, *child);
                }
            }
            ImGui::TreePop();
        }

        ImGui::PopID();
    };

    if (ImGui::BeginChild("##binder_move_bind_folders", ScaleUi(360.0f, 240.0f), ImGuiChildFlags_Borders)) {
        for (const BinderCategory& category : categories) {
            ImGui::PushID(category.id.c_str());
            const std::string categoryLabel = std::string(ui_icons::Folder) + " " + category.name;
            const bool opened = ImGui::TreeNodeEx(
                "##move_bind_category", ImGuiTreeNodeFlags_DefaultOpen, "%s", categoryLabel.c_str());
            if (opened) {
                const std::string rootLabel = std::string(ui_icons::Folder) + " " + ui.Text(UiText::BinderNoFolder) + "##move_bind_root";
                const bool rootSelected = hotkey->categoryId == category.id && hotkey->folderPath.empty();
                if (ImGui::Selectable(rootLabel.c_str(), rootSelected, ImGuiSelectableFlags_SpanAvailWidth)) {
                    targetCategory = &category;
                    targetFolder = nullptr;
                }
                for (const auto& folder : category.folders) {
                    if (folder) {
                        drawFolderNode(drawFolderNode, category, *folder);
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    if (targetCategory) {
        const auto targetPath = FolderPathForDirectory(targetFolder);
        SelectCategory(targetCategory->id);
        MoveBindToFolderPath(moveBindTarget, targetPath, "move_popup");
        moveBindTarget = -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::Separator();
    if (ImGui::Button(ui.Text(UiText::Cancel))) {
        moveBindTarget = -1;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void BinderModule::Impl::DrawMoveFolderPopup() {
    if (moveFolderPopupPending) {
        ImGui::OpenPopup("##binder_move_folder");
        moveFolderPopupPending = false;
    }

    if (!ImGui::BeginPopupModal("##binder_move_folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    UiSettings& ui = UiSettings::Instance();
    FolderNode* moving = FindFolderByIdR(ActiveFolders(), moveFolderTarget);

    ImGui::TextUnformatted(ui.Text(UiText::ActionMoveTo));
    ImGui::Separator();

    if (!moving) {
        moveFolderTarget = -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    const std::string activeCategoryIdAtOpen = ActiveCategory().id;
    const std::string movingLabel = FormatFolderPathLabel(BuildFolderPath(moving));
    ImGui::TextDisabled("%s", movingLabel.c_str());
    ImGui::Spacing();

    const BinderCategory* targetCategory = nullptr;
    const FolderNode* targetFolder = nullptr;
    const auto drawFolderNode = [&](auto&& self, const BinderCategory& category, const FolderNode& folder) -> void {
        ImGui::PushID(folder.id);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
        if (folder.children.empty()) {
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        }

        const bool blocked = category.id == activeCategoryIdAtOpen && IsUnderOrEqual(moving, &folder);
        if (blocked) {
            ImGui::BeginDisabled();
        }
        const std::string folderLabel = FormatFolderLabel(folder.name);
        const bool opened = ImGui::TreeNodeEx("##move_folder_node", flags, "%s", folderLabel.c_str());
        const bool clicked = ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen();
        if (blocked) {
            ImGui::EndDisabled();
        }
        if (clicked && !blocked) {
            targetCategory = &category;
            targetFolder = &folder;
        }

        if (opened && !(flags & ImGuiTreeNodeFlags_NoTreePushOnOpen)) {
            for (const auto& child : folder.children) {
                if (child) {
                    self(self, category, *child);
                }
            }
            ImGui::TreePop();
        }

        ImGui::PopID();
    };

    if (ImGui::BeginChild("##binder_move_folder_targets", ScaleUi(360.0f, 240.0f), ImGuiChildFlags_Borders)) {
        for (const BinderCategory& category : categories) {
            ImGui::PushID(category.id.c_str());
            const std::string categoryLabel = std::string(ui_icons::Folder) + " " + category.name;
            const bool opened = ImGui::TreeNodeEx(
                "##move_folder_category", ImGuiTreeNodeFlags_DefaultOpen, "%s", categoryLabel.c_str());
            if (opened) {
                const std::string rootLabel = std::string(ui_icons::Folder) + " " + ui.Text(UiText::BinderRootName) + "##move_folder_root";
                if (ImGui::Selectable(rootLabel.c_str(), false, ImGuiSelectableFlags_SpanAvailWidth)) {
                    targetCategory = &category;
                    targetFolder = nullptr;
                }
                for (const auto& folder : category.folders) {
                    if (folder) {
                        drawFolderNode(drawFolderNode, category, *folder);
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    if (targetCategory) {
        const auto targetPath = FolderPathForDirectory(targetFolder);
        if (MoveFolderToCategoryDirectory(moveFolderTarget, targetCategory->id, targetPath, "move_folder_popup")) {
            moveFolderTarget = -1;
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        if (targetCategory->id != activeCategoryIdAtOpen) {
            Notify(NotificationGroup::Validation, NotificationSeverity::Error, ui.Text(UiText::ToastFolderMoveInvalid), 2200.0);
        }
    }

    ImGui::Separator();
    if (ImGui::Button(ui.Text(UiText::Cancel))) {
        moveFolderTarget = -1;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void BinderModule::Impl::DrawBindLinesPopup() {
    if (bindLinesPopupPending) {
        ImGui::OpenPopup("##binder_bind_lines");
        bindLinesPopupPending = false;
    }

    if (!ImGui::BeginPopupModal("##binder_bind_lines", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    UiSettings& ui = UiSettings::Instance();
    ImGui::TextUnformatted(ui.Text(UiText::BindLinesTitle));
    ImGui::Separator();

    HotkeyEntry* hotkey = nullptr;
    if (bindLinesTarget >= 0 && bindLinesTarget < static_cast<int>(hotkeys.size())) {
        hotkey = &hotkeys[static_cast<std::size_t>(bindLinesTarget)];
    }

    if (!hotkey) {
        bindLinesTarget = -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::TextDisabled("%s", ui.Format(UiText::BindListEntryFormat, hotkey->number, BuildBindDisplayLabel(*hotkey).c_str()).c_str());
    ImGui::Spacing();

    if (hotkey->messages.empty()) {
        ImGui::TextDisabled("%s", ui.Text(UiText::BindLinesEmpty));
    } else if (ImGui::BeginTable(
                   "##binder_bind_lines_table",
                   4,
                   ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                   ScaleUi(760.0f, 260.0f))) {
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnText), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnDelay), ImGuiTableColumnFlags_WidthFixed, ScaleUi(90.0f));
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnMethod), ImGuiTableColumnFlags_WidthFixed, ScaleUi(150.0f));
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnActions), ImGuiTableColumnFlags_WidthFixed, ScaleUi(95.0f));
        ImGui::TableHeadersRow();

        for (std::size_t i = 0; i < hotkey->messages.size(); ++i) {
            const HotkeyMessage& message = hotkey->messages[i];
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(i));

            ImGui::TableSetColumnIndex(0);
            ImGui::TextWrapped("%s", message.text.c_str());

            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", message.intervalMs);

            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(SendMethodLabel(message.method));

            ImGui::TableSetColumnIndex(3);
            if (ImGui::Button(ui.Text(UiText::Send))) {
                DoSend(message.text, message.method);
            }

            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::Button(ui.Text(UiText::Cancel))) {
        bindLinesTarget = -1;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void BinderModule::Impl::DrawCapturePopup(bool insideEditorPopup) {
    if (insideEditorPopup != CaptureUsesEditorPopup()) {
        return;
    }

    const HotkeyMode captureDisplayMode =
        captureTarget == CaptureTarget::BindHotkey && editor.active ? editor.draft.hotkeyMode : HotkeyMode::ModifierTrigger;

    hotkeys::DrawCapturePopupModal(
        "##binder_capture_popup",
        capturePopupState,
        capture,
        [this](const std::vector<UINT>& keys) {
            if (ApplyCapturedKeys(keys)) {
                capturePopupInEditor = false;
                return true;
            }
            return false;
        },
        true,
        captureDisplayMode,
        {},
        [this]() {
            captureTarget = CaptureTarget::None;
            captureHotkeyIndex = -1;
            capturePopupInEditor = false;
        });

    if (!capture.Active()) {
        capturePopupInEditor = false;
    }
}

void BinderModule::Impl::DrawSettingsSection(bool includeHeader) {
    EnsureInitialized();

    UiSettings& ui = UiSettings::Instance();
    if (includeHeader) {
        ImGui::SeparatorText(ui.Text(UiText::QuickMenuWindowTitle));
    }
    ImGui::Text("%s", ui.Format(UiText::QuickMenuFormat, QuickMenuHotkeyText().c_str()).c_str());
    ImGui::SameLine();
    if (ImGui::Button(ui.Text(UiText::ChangeQuickMenuHotkey))) {
        BeginCapture(CaptureTarget::QuickMenuHotkey);
    }

    const QuickMenuActivationMode quickModes[] = { QuickMenuActivationMode::Hold, QuickMenuActivationMode::Toggle };
    const char* quickModeLabels[] = {
        QuickMenuModeLabel(QuickMenuActivationMode::Hold),
        QuickMenuModeLabel(QuickMenuActivationMode::Toggle),
    };
    int quickMode = quickMenuActivationMode == QuickMenuActivationMode::Toggle ? 1 : 0;
    ImGui::SetNextItemWidth(ScaleUi(180.0f));
    if (ImGui::Combo(ui.Text(UiText::QuickMenuMode), &quickMode, quickModeLabels, IM_ARRAYSIZE(quickModeLabels))) {
        quickMenuActivationMode = quickModes[quickMode];
        SaveConfig();
    }

    const QuickMenuStyle quickStyles[] = { QuickMenuStyle::Tree, QuickMenuStyle::Cascade };
    const char* quickStyleLabels[] = {
        ui.Text(UiText::QuickMenuStyleTree),
        ui.Text(UiText::QuickMenuStyleCascade),
    };
    int quickStyle = quickMenuStyle == QuickMenuStyle::Cascade ? 1 : 0;
    ImGui::SetNextItemWidth(ScaleUi(180.0f));
    if (ImGui::Combo(ui.Text(UiText::QuickMenuStyle), &quickStyle, quickStyleLabels, IM_ARRAYSIZE(quickStyleLabels))) {
        quickMenuStyle = quickStyles[quickStyle];
        ResetQuickMenuVisualState();
        SaveConfig();
    }

    const QuickMenuCategoryLayout quickCategoryLayouts[] = {
        QuickMenuCategoryLayout::TitleSelector,
        QuickMenuCategoryLayout::TextTabs,
        QuickMenuCategoryLayout::Carousel,
    };
    const char* quickCategoryLayoutLabels[] = {
        ui.Text(UiText::QuickMenuCategoryLayoutTitleSelector),
        ui.Text(UiText::QuickMenuCategoryLayoutTextTabs),
        ui.Text(UiText::QuickMenuCategoryLayoutCarousel),
    };
    int quickCategoryLayout = static_cast<int>(quickMenuCategoryLayout);
    ImGui::SetNextItemWidth(ScaleUi(180.0f));
    if (ImGui::Combo(
            ui.Text(UiText::QuickMenuCategoryLayout),
            &quickCategoryLayout,
            quickCategoryLayoutLabels,
            IM_ARRAYSIZE(quickCategoryLayoutLabels))) {
        quickMenuCategoryLayout = quickCategoryLayouts[quickCategoryLayout];
        ResetQuickMenuVisualState();
        SaveConfig();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::QuickMenuCategoryLayoutHint));
    }

    const QuickMenuWidthMode quickWidthModes[] = {
        QuickMenuWidthMode::Adaptive,
        QuickMenuWidthMode::Fixed,
    };
    const char* quickWidthLabels[] = {
        ui.Text(UiText::QuickMenuWidthAdaptive),
        ui.Text(UiText::QuickMenuWidthFixed),
    };
    int quickWidthMode = quickMenuWidthMode == QuickMenuWidthMode::Fixed ? 1 : 0;
    ImGui::SetNextItemWidth(ScaleUi(180.0f));
    if (ImGui::Combo(
            ui.Text(UiText::QuickMenuWidth),
            &quickWidthMode,
            quickWidthLabels,
            IM_ARRAYSIZE(quickWidthLabels))) {
        quickMenuWidthMode = quickWidthModes[quickWidthMode];
        ResetQuickMenuVisualState();
        SaveConfig();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::QuickMenuWidthHint));
    }

    if (ImGui::Checkbox(ui.Text(UiText::QuickMenuShowScrollbar), &quickMenuShowScrollbar)) {
        SaveConfig();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::QuickMenuShowScrollbarHint));
    }
}

void BinderModule::Impl::DrawBinderSettingsSection(bool includeHeader) {
    EnsureInitialized();

    UiSettings& ui = UiSettings::Instance();
    if (includeHeader) {
        ImGui::SeparatorText(ui.Text(UiText::SettingsSectionBinder));
    }
    ImGui::TextWrapped("%s", ui.Text(UiText::SettingsBinderIntro));
    ImGui::Spacing();

    const BindListStyle bindStyles[] = { BindListStyle::Explorer, BindListStyle::TwoPane };
    const char* bindStyleLabels[] = {
        ui.Text(UiText::SettingsBinderListStyleExplorer),
        ui.Text(UiText::SettingsBinderListStyleTwoPane),
    };
    int bindStyle = bindListStyle == BindListStyle::TwoPane ? 1 : 0;
    ImGui::SetNextItemWidth(ScaleUi(180.0f));
    if (ImGui::Combo(ui.Text(UiText::SettingsBinderListStyle), &bindStyle, bindStyleLabels, IM_ARRAYSIZE(bindStyleLabels))) {
        bindListStyle = bindStyles[bindStyle];
        SaveConfig();
    }

    if (ImGui::Checkbox(ui.Text(UiText::SettingsBinderSaveLastOpenFolder), &saveLastOpenFolder)) {
        SaveConfig();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::SettingsBinderSaveLastOpenFolderHint));
    }

    if (ImGui::Checkbox(ui.Text(UiText::SettingsBinderSaveFolderOpenState), &saveFolderOpenState)) {
        SaveConfig();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::SettingsBinderSaveFolderOpenStateHint));
    }

    int timeoutSeconds = textConfirmationWaitTimeoutMs / 1000;
    ImGui::SetNextItemWidth(ScaleUi(150.0f));
    if (ImGui::DragInt(
            ui.Text(UiText::SettingsBinderTextConfirmationTimeoutSec),
            &timeoutSeconds,
            0.2f,
            kMinTextConfirmationWaitTimeoutMs / 1000,
            kMaxTextConfirmationWaitTimeoutMs / 1000)) {
        timeoutSeconds = std::clamp(
            timeoutSeconds,
            kMinTextConfirmationWaitTimeoutMs / 1000,
            kMaxTextConfirmationWaitTimeoutMs / 1000);
        const int timeoutMs = timeoutSeconds * 1000;
        if (textConfirmationWaitTimeoutMs != timeoutMs) {
            textConfirmationWaitTimeoutMs = timeoutMs;
            SaveConfig();
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", ui.Text(UiText::SettingsBinderTextConfirmationTimeoutHint));
    }
}

void BinderModule::Impl::ApplyFolderDrop() {
    if (!folderDropTarget_ || !gameInputForeground_ || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        return;
    }
    const ImGuiPayload* payload = ActiveExplorerDragPayload();
    int folderId = 0;
    if (!TryGetExplorerFolderDragId(payload, folderId)) {
        return;
    }
    const FolderDropTarget target = std::move(*folderDropTarget_);
    folderDropTarget_.reset();
    if (!target.categoryId.empty()) {
        MoveFolderToCategoryRoot(folderId, target.categoryId, target.source);
    } else if (StartsWith(target.source, "explorer_two_pane")) {
        DropExplorerPayloadToTwoPaneDirectory(payload, target.folder, target.insertIndex, target.source);
    } else if (StartsWith(target.source, "explorer_breadcrumb") || StartsWith(target.source, "explorer_search")) {
        DropExplorerPayloadToDirectory(payload, target.folder, target.source);
    } else {
        MoveFolderToExplorerDirectory(folderId, target.folder, target.insertIndex, target.source, true);
    }
    ImGui::ClearDragDrop();
}

void BinderModule::Impl::DrawMainTab() {
    EnsureInitialized();

    if (editor.active) {
        DrawEditor();
        DrawCategoryPopups();
        DrawFolderPopups();
        DrawMoveBindPopup();
        DrawMoveFolderPopup();
        return;
    }

    folderDropTarget_.reset();
    ImGui::SeparatorText(UiSettings::Instance().Text(UiText::BinderSectionTitle));
    DrawCategoryTabs();
    if (bindListStyle == BindListStyle::TwoPane) {
        DrawTwoPaneBinder();
    } else {
        DrawExplorerPane();
    }
    ApplyFolderDrop();

    DrawCategoryPopups();
    DrawFolderPopups();
    DrawEditor();
    DrawMoveBindPopup();
    DrawMoveFolderPopup();
}

void BinderModule::Impl::DrawOverlay() {
    DrawQuickMenu();
    DrawInputDialog();
    DrawCapturePopup(false);
    DrawBindLinesPopup();
}
