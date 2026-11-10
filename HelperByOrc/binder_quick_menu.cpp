#include "binder_module_impl.h"

void BinderModule::Impl::CaptureQuickMenuConditionSnapshot() {
    bool sampCursorActive = false;
    if (sampApi) {
        sampCursorActive = sampApi->is_chat_opened() || sampApi->isDialogActive() || sampApi->IsSampCursorActive();
    }

    ConditionRuntimeContext rawContext{};
    rawContext.helperUiCursorActive = false;
    rawContext.gameWindowForeground = gameInputForeground_;

    const bool windowsCursorActive = IsWindowsCursorActiveForConditions(&rawContext);
    quickMenuSampCursorActiveAtOpen = sampCursorActive;
    quickMenuWindowsCursorActiveAtOpen = windowsCursorActive;

    debuglog::WriteInfo(
        "[ui] quickmenu condition snapshot sampCursor=%d windowsCursor=%d",
        sampCursorActive ? 1 : 0,
        windowsCursorActive ? 1 : 0);
}

void BinderModule::Impl::ClearQuickMenuConditionSnapshot() {
    quickMenuSampCursorActiveAtOpen.reset();
    quickMenuWindowsCursorActiveAtOpen.reset();
}

bool BinderModule::Impl::VisibleQuickMenuEntriesExist() const {
    const ConditionRuntimeContext context = MakeConditionContext(quickMenuOpen);
    return !BuildQuickMenuVisibilitySnapshot(context).visibleCategories.empty();
}

BinderModule::Impl::QuickMenuVisibilitySnapshot& BinderModule::Impl::BuildQuickMenuVisibilitySnapshot(
    const ConditionRuntimeContext& context) const {
    // Frame-local by design: runtime conditions may change between frames.
    QuickMenuVisibilitySnapshot& snapshot = quickMenuVisibilitySnapshot;
    snapshot.hotkeyVisibility.assign(hotkeys.size(), static_cast<std::int8_t>(-1));
    snapshot.visibleCategories.clear();
    snapshot.visibleCategories.reserve(categories.size());

    snapshot.liveFolders.clear();
    const auto collectLiveFolders = [&](const auto& self,
                                        const std::vector<std::unique_ptr<FolderNode>>& folders) -> void {
        for (const auto& folder : folders) {
            if (!folder) {
                continue;
            }
            snapshot.liveFolders.push_back(folder.get());
            self(self, folder->children);
        }
    };
    for (const BinderCategory& category : categories) {
        collectLiveFolders(collectLiveFolders, category.folders);
    }

    if (snapshot.liveFolders != snapshot.indexedFolders) {
        snapshot.indexedFolders = snapshot.liveFolders;
        snapshot.folderIndexByPointer.clear();
        snapshot.folderIndexByPointer.reserve(snapshot.indexedFolders.size());
        for (std::size_t index = 0; index < snapshot.indexedFolders.size(); ++index) {
            snapshot.folderIndexByPointer.try_emplace(snapshot.indexedFolders[index], index);
        }
    }
    snapshot.folderVisibility.assign(snapshot.indexedFolders.size(), static_cast<std::int8_t>(-1));
    snapshot.directoryVisibility.assign(snapshot.indexedFolders.size(), static_cast<std::int8_t>(-1));

    for (const BinderCategory& category : categories) {
        if (!category.quickMenu
            || ConditionsBlocked(category.conditions, category.conditionsCombine, sampApi, &context)) {
            continue;
        }
        if (QuickMenuDirectoryHasVisibleEntries(category, nullptr, context, snapshot)) {
            snapshot.visibleCategories.push_back(&category);
        }
    }
    return snapshot;
}

bool BinderModule::Impl::IsQuickMenuHotkeyVisible(
    const int index,
    const ConditionRuntimeContext& context,
    QuickMenuVisibilitySnapshot& snapshot) const {
    if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
        return false;
    }

    std::int8_t& cached = snapshot.hotkeyVisibility[static_cast<std::size_t>(index)];
    if (cached >= 0) {
        return cached != 0;
    }

    const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
    const bool visible = IsHotkeyEffectivelyEnabled(hotkey)
        && hotkey.quickMenu
        && !ConditionsBlocked(hotkey.conditions, hotkey.conditionsCombine, sampApi, &context);
    cached = visible ? 1 : 0;
    return visible;
}

bool BinderModule::Impl::IsQuickMenuFolderVisible(
    const FolderNode& folder,
    const ConditionRuntimeContext& context,
    QuickMenuVisibilitySnapshot& snapshot) const {
    const auto indexIt = snapshot.folderIndexByPointer.find(&folder);
    const std::size_t folderIndex = indexIt != snapshot.folderIndexByPointer.end()
        ? indexIt->second
        : snapshot.folderVisibility.size();
    if (folderIndex < snapshot.folderVisibility.size() && snapshot.folderVisibility[folderIndex] >= 0) {
        return snapshot.folderVisibility[folderIndex] != 0;
    }

    const bool visible = IsFolderEffectivelyEnabled(&folder)
        && folder.quickMenu
        && !ConditionsBlocked(folder.conditions, folder.conditionsCombine, sampApi, &context)
        && (!folder.parent || IsQuickMenuFolderVisible(*folder.parent, context, snapshot));
    if (folderIndex < snapshot.folderVisibility.size()) {
        snapshot.folderVisibility[folderIndex] = visible ? 1 : 0;
    }
    return visible;
}

bool BinderModule::Impl::QuickMenuDirectoryHasVisibleEntries(
    const BinderCategory& category,
    const FolderNode* folder,
    const ConditionRuntimeContext& context,
    QuickMenuVisibilitySnapshot& snapshot) const {
    const auto indexIt = folder ? snapshot.folderIndexByPointer.find(folder) : snapshot.folderIndexByPointer.end();
    const std::size_t folderIndex = indexIt != snapshot.folderIndexByPointer.end()
        ? indexIt->second
        : snapshot.directoryVisibility.size();
    if (folder) {
        if (folderIndex < snapshot.directoryVisibility.size()
            && snapshot.directoryVisibility[folderIndex] >= 0) {
            return snapshot.directoryVisibility[folderIndex] != 0;
        }
    }

    bool visible = false;
    const std::vector<ExplorerItem>& items = folder ? folder->items : category.rootItems;
    for (const ExplorerItem& item : items) {
        if (item.kind == ExplorerItemKind::Bind) {
            const int index = FindHotkeyIndexByOrderId(item.key);
            if (index >= 0 && hotkeys[static_cast<std::size_t>(index)].categoryId == category.id
                && IsQuickMenuHotkeyVisible(index, context, snapshot)) {
                visible = true;
                break;
            }
            continue;
        }

        FolderNode* child = FindFolderByNameInDirectory(
            category,
            const_cast<FolderNode*>(folder),
            item.key);
        if (child
            && IsQuickMenuFolderVisible(*child, context, snapshot)
            && QuickMenuDirectoryHasVisibleEntries(category, child, context, snapshot)) {
            visible = true;
            break;
        }
    }

    if (folderIndex < snapshot.directoryVisibility.size()) {
        snapshot.directoryVisibility[folderIndex] = visible ? 1 : 0;
    }
    return visible;
}

void BinderModule::Impl::CenterQuickMenuCursorOnGameWindow() {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const HWND hwnd = viewport ? reinterpret_cast<HWND>(viewport->PlatformHandle) : nullptr;
    if (hwnd == nullptr) {
        return;
    }

    RECT clientRect{};
    if (::GetClientRect(hwnd, &clientRect) == FALSE) {
        return;
    }

    POINT clientPoint{
        (clientRect.right - clientRect.left) / 2,
        (clientRect.bottom - clientRect.top) / 2,
    };
    POINT screenPoint = clientPoint;
    if (::ClientToScreen(hwnd, &screenPoint) == FALSE) {
        return;
    }

    if (::SetCursorPos(screenPoint.x, screenPoint.y) == FALSE) {
        debuglog::WriteError("[ui] quickmenu cursor center failed: hwnd=%p err=%lu", hwnd, ::GetLastError());
        return;
    }

    ImGui::GetIO().AddMousePosEvent(static_cast<float>(clientPoint.x), static_cast<float>(clientPoint.y));
    debuglog::WriteInfo(
        "[ui] quickmenu cursor centered hwnd=%p client=(%ld,%ld) screen=(%ld,%ld)",
        hwnd,
        clientPoint.x,
        clientPoint.y,
        screenPoint.x,
        screenPoint.y);
}

void BinderModule::Impl::ResetQuickMenuVisualState() {
    quickMenuFocusPending = false;
    quickMenuFocusReassertFrames = 0;
    quickMenuMouseEventPending = false;
    quickMenuMouseEventInside = false;
    quickMenuCloseAfterMouseFrame = false;
    quickMenuPressedRuntimeId = 0;
    quickMenuReleasedRuntimeId = 0;
    quickMenuHitItems.clear();
    quickMenuCategoryTabsRevisionSeen = std::numeric_limits<std::uint64_t>::max();
    quickMenuRenderedCategoryId.clear();
    quickMenuPos = ImVec2(0.0f, 0.0f);
}

void BinderModule::Impl::TrackQuickMenuMouseButton(UINT message, const ImVec2& clientPos) {
    const bool down = message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK;
    if ((!down && message != WM_LBUTTONUP) || ImGui::GetCurrentContext() == nullptr) {
        return;
    }

    std::uint64_t hitRuntimeId = 0;
    if (!quickMenuHitItems.empty()) {
        ImGuiContext& context = *ImGui::GetCurrentContext();
        ImGuiWindow* modal = ImGui::GetTopMostPopupModal();
        // Resolve the top window at the event's coordinates in the last drawn frame.
        // ImGui's hovered ID can lag behind the mouse or belong to a row that moved.
        for (int index = context.Windows.Size - 1; index >= 0; --index) {
            ImGuiWindow* window = context.Windows[index];
            if (!window->Active || window->Hidden || (window->Flags & ImGuiWindowFlags_NoMouseInputs)
                || !window->OuterRectClipped.Contains(clientPos)) {
                continue;
            }
            ImGuiWindow* focusedRoot = context.NavWindow ? context.NavWindow->RootWindow : nullptr;
            const bool sameCascade = focusedRoot
                && (focusedRoot->Flags & ImGuiWindowFlags_ChildMenu)
                && ImGui::IsWindowWithinBeginStackOf(focusedRoot, window->RootWindow);
            if ((!modal || ImGui::IsWindowWithinBeginStackOf(window, modal))
                && ImGui::IsWindowContentHoverable(
                    window, sameCascade ? ImGuiHoveredFlags_AllowWhenBlockedByPopup : ImGuiHoveredFlags_None)) {
                for (const QuickMenuHitItem& item : quickMenuHitItems) {
                    if (item.window == window && item.rect.Contains(clientPos)) {
                        hitRuntimeId = item.runtimeId;
                        break;
                    }
                }
            }
            break;
        }
    }

    if (down) {
        quickMenuPressedRuntimeId = hitRuntimeId;
    } else {
        if (hitRuntimeId == quickMenuPressedRuntimeId && hitRuntimeId != 0) {
            quickMenuReleasedRuntimeId = hitRuntimeId;
        } else if (quickMenuPressedRuntimeId != 0) {
            debuglog::WriteInfo(
                "[ui] quickmenu click canceled pressed=%llu released=%llu",
                static_cast<unsigned long long>(quickMenuPressedRuntimeId),
                static_cast<unsigned long long>(hitRuntimeId));
        }
        quickMenuPressedRuntimeId = 0;
    }
}

void BinderModule::Impl::UpdateQuickMenuState() {
    if (WantsInputCapture() || (waitForBindHotkeysRelease && !pressedKeys.empty())) {
        quickMenuOpen = false;
        quickMenuReopenBlocked = IsQuickMenuComboPressed();
        quickMenuToggleLatch = false;
        ResetQuickMenuVisualState();
        return;
    }

    if (IsMainWindowHotkeyPressed()) {
        quickMenuOpen = false;
        quickMenuToggleLatch = false;
        ResetQuickMenuVisualState();
        return;
    }

    const bool comboHeld = IsQuickMenuComboPressed();
    quickMenuCloseAfterMouseFrame = false;
    if (quickMenuReopenBlocked) {
        quickMenuOpen = false;
        if (!comboHeld) {
            quickMenuReopenBlocked = false;
            quickMenuToggleLatch = false;
            ResetQuickMenuVisualState();
        }
        return;
    }

    if (quickMenuActivationMode == QuickMenuActivationMode::Toggle) {
        if (comboHeld && !quickMenuToggleLatch) {
            quickMenuToggleLatch = true;
            quickMenuOpen = quickMenuOpen ? false : VisibleQuickMenuEntriesExist();
        } else if (!comboHeld) {
            quickMenuToggleLatch = false;
        }
    } else {
        if (comboHeld) {
            if (!quickMenuOpen) {
                quickMenuOpen = VisibleQuickMenuEntriesExist();
            }
        } else if (quickMenuOpen) {
            const bool mouseButtonHeld = IsQuickMenuMouseButtonHeld();
            quickMenuOpen = quickMenuMouseEventPending || mouseButtonHeld;
            quickMenuCloseAfterMouseFrame = quickMenuOpen && !mouseButtonHeld;
        }
    }

    if (!quickMenuOpen) {
        ResetQuickMenuVisualState();
    }
}

void BinderModule::Impl::DrawQuickMenu() {
    if (!quickMenuOpen) {
        return;
    }

    const ConditionRuntimeContext context = MakeConditionContext(true);
    QuickMenuVisibilitySnapshot& visibility = BuildQuickMenuVisibilitySnapshot(context);
    const std::vector<const BinderCategory*>& visibleCategories = visibility.visibleCategories;

    const auto hotkeyVisible = [&](const int index) {
        return IsQuickMenuHotkeyVisible(index, context, visibility);
    };
    const auto folderHasVisibleEntries = [&](const BinderCategory& category, const FolderNode& folder) {
        return IsQuickMenuFolderVisible(folder, context, visibility)
            && QuickMenuDirectoryHasVisibleEntries(category, &folder, context, visibility);
    };

    if (visibleCategories.empty()) {
        quickMenuOpen = false;
        ResetQuickMenuVisualState();
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const auto syncOsMouseToImGui = []() {
        ImGuiViewport* vp = ImGui::GetMainViewport();
        if (vp == nullptr || vp->PlatformHandle == nullptr) {
            return;
        }
        const HWND hwnd = reinterpret_cast<HWND>(vp->PlatformHandle);
        POINT pt{};
        if (::GetCursorPos(&pt) == FALSE || ::ScreenToClient(hwnd, &pt) == FALSE) {
            return;
        }
        ImGui::GetIO().AddMousePosEvent(static_cast<float>(pt.x), static_cast<float>(pt.y));
    };
    constexpr float kQuickMenuViewportWidthRatio = 0.24f;
    constexpr float kQuickMenuMaxWidth = 300.0f;
    constexpr float kQuickMenuViewportMargin = 24.0f;
    const float availableViewportWidth = std::max(
        1.0f,
        io.DisplaySize.x - ScaleUi(kQuickMenuViewportMargin * 2.0f));
    const float availableViewportHeight = std::max(
        1.0f,
        io.DisplaySize.y - ScaleUi(kQuickMenuViewportMargin * 2.0f));
    const float preferredWidth = quickMenuWidthMode == QuickMenuWidthMode::Fixed
        ? ScaleUi(static_cast<float>(kQuickMenuWidth))
        : std::clamp(
            io.DisplaySize.x * kQuickMenuViewportWidthRatio,
            ScaleUi(static_cast<float>(kQuickMenuWidth)),
            ScaleUi(kQuickMenuMaxWidth));
    const ImVec2 desiredQuickMenuSize(
        std::min(preferredWidth, availableViewportWidth),
        std::min(ScaleUi(static_cast<float>(kQuickMenuHeight)), availableViewportHeight));
    const bool viewportChanged = quickMenuViewportSize.x != io.DisplaySize.x
        || quickMenuViewportSize.y != io.DisplaySize.y;
    const bool desiredSizeChanged = quickMenuSize.x != desiredQuickMenuSize.x
        || quickMenuSize.y != desiredQuickMenuSize.y;
    if ((quickMenuPos.x == 0.0f && quickMenuPos.y == 0.0f)
        || viewportChanged
        || desiredSizeChanged) {
        quickMenuViewportSize = io.DisplaySize;
        quickMenuSize = desiredQuickMenuSize;
        quickMenuPos = ImVec2((io.DisplaySize.x - quickMenuSize.x) * 0.5f, (io.DisplaySize.y - quickMenuSize.y) * 0.5f);
    }

    const bool persistentOpen = quickMenuActivationMode == QuickMenuActivationMode::Toggle;
    bool windowOpen = true;
    quickMenuHitItems.clear();

    const auto recordQuickMenuHit = [&](const int index) {
        if (!ImGui::IsItemVisible()) {
            return;
        }
        ImGuiWindow* window = ImGui::GetCurrentWindowRead();
        ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        rect.Min.x = std::min(rect.Min.x, window->WorkRect.Min.x);
        rect.Max.x = std::max(rect.Max.x, window->WorkRect.Max.x);
        rect.Expand(ImVec2(ScaleUi(2.0f), 0.0f));
        rect.ClipWith(window->ClipRect);
        quickMenuHitItems.push_back({ rect, window, hotkeys[static_cast<std::size_t>(index)].runtimeId });
    };

    const auto closeQuickMenuForSelection = [&]() {
        quickMenuOpen = false;
        quickMenuReopenBlocked = true;
        ResetQuickMenuVisualState();
    };

    const auto hotkeyVisibleLabel = [&](const int index) {
        const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
        return BindIconGlyph(hotkey) + " "
            + BuildBindDisplayLabel(hotkey);
    };

    const auto hotkeyShortcut = [&](const int index) {
        const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
        return hotkey.keys.empty() ? std::string() : ::hotkeys::ToString(hotkey.keys, hotkey.hotkeyMode);
    };

    const auto labelWithId = [](std::string visible, const char* idPrefix, const std::string& id) {
        visible += "###";
        visible += idPrefix;
        visible += id;
        return visible;
    };
    const auto showClippedItemTooltip = [](
        const std::string_view fullLabel,
        const std::string_view visibleLabel,
        const std::string_view fullShortcut,
        const std::string_view visibleShortcut) {
        if ((fullLabel == visibleLabel && fullShortcut == visibleShortcut)
            || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            return;
        }

        ImGui::BeginTooltip();
        ImGui::TextUnformatted(fullLabel.data(), fullLabel.data() + fullLabel.size());
        if (!fullShortcut.empty()) {
            ImGui::TextDisabled(
                "%.*s",
                static_cast<int>(fullShortcut.size()),
                fullShortcut.data());
        }
        ImGui::EndTooltip();
    };

    const bool focusWarmup = quickMenuFocusPending || quickMenuFocusReassertFrames > 0;
    ImGui::SetNextWindowPos(quickMenuPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(quickMenuSize, ImGuiCond_Always);
    if (focusWarmup) {
        ImGui::SetNextWindowFocus();
    }
    const BinderListVisualStyle visual = BinderListStyleTokens();
    constexpr int kQuickMenuStyleVarCount = 8;
    constexpr int kQuickMenuStyleColorCount = 10;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ScaleUi(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ScaleUi(4.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ScaleUi(4.0f, 4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ScaleUi(7.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, ScaleUi(1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, ScaleUi(4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, ScaleUi(16.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, visual.panelBg);
    ImGui::PushStyleColor(ImGuiCol_Border, visual.panelBorder);
    ImGui::PushStyleColor(ImGuiCol_Separator, visual.separator);
    ImGui::PushStyleColor(ImGuiCol_Header, visual.rowSelected);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, visual.rowHover);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, visual.rowSelectedHover);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, WithAlpha(visual.panelBg, 0.30f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, WithAlpha(visual.panelBorder, 0.64f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, WithAlpha(visual.accent, 0.60f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, WithAlpha(visual.accent, 0.84f));
    ImGuiWindowFlags quickMenuFlags =
        ImGuiWindowFlags_NoTitleBar
        | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoScrollbar;
    if (!ImGui::Begin(kQuickMenuHostWindowId, nullptr, quickMenuFlags)) {
        ImGui::End();
        ImGui::PopStyleColor(kQuickMenuStyleColorCount);
        ImGui::PopStyleVar(kQuickMenuStyleVarCount);
        if (quickMenuFocusReassertFrames > 0) {
            --quickMenuFocusReassertFrames;
        }
        if (quickMenuFocusReassertFrames <= 0) {
            quickMenuFocusPending = false;
        }
        return;
    }
    if (focusWarmup) {
        ImGui::BringWindowToFocusFront(ImGui::GetCurrentWindow());
        syncOsMouseToImGui();
    }
    quickMenuPos = ImGui::GetWindowPos();
    quickMenuSize = ImGui::GetWindowSize();
    const bool quickMenuWindowHovered =
        ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const bool quickMenuWindowFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (quickMenuFocusPending && (quickMenuWindowHovered || quickMenuWindowFocused)) {
        quickMenuFocusPending = false;
    }
    if (quickMenuFocusReassertFrames > 0) {
        --quickMenuFocusReassertFrames;
    }
    if (quickMenuFocusReassertFrames <= 0) {
        quickMenuFocusPending = false;
    }

    const auto findVisibleCategoryById = [&](std::string_view id) -> const BinderCategory* {
        for (const BinderCategory* category : visibleCategories) {
            if (category != nullptr && category->id == id) {
                return category;
            }
        }
        return nullptr;
    };

    const BinderCategory* activeCategory = findVisibleCategoryById(quickMenuActiveCategoryId);
    if (activeCategory == nullptr) {
        activeCategory = visibleCategories.front();
        quickMenuActiveCategoryId = activeCategory->id;
    }

    bool categorySelectionConsumed = false;
    activeCategory = DrawQuickMenuCategoryNavigation(
        visibleCategories,
        activeCategory,
        visual,
        categorySelectionConsumed);
    if (activeCategory == nullptr) {
        activeCategory = visibleCategories.front();
        quickMenuActiveCategoryId = activeCategory->id;
    }

    if (persistentOpen
        && ImGui::Button(UiSettings::Instance().Text(UiText::Cancel))
        && !categorySelectionConsumed) {
        windowOpen = false;
    }

    const auto drawShortcutInLastItem = [&](const std::string& shortcut, const float rightX) {
        if (shortcut.empty()) {
            return;
        }

        const ImRect itemRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        const ImVec2 shortcutSize = ImGui::CalcTextSize(shortcut.c_str());
        const float shortcutX = std::max(itemRect.Min.x, rightX - shortcutSize.x - ScaleUi(3.0f));
        const float shortcutY = itemRect.Min.y + std::floor((itemRect.GetHeight() - shortcutSize.y) * 0.5f);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(shortcutX, shortcutY),
            ImGui::GetColorU32(visual.faintText),
            shortcut.c_str());
    };

    const auto drawQuickMenuRowSeparator = [&]() {
        ImGuiWindow* window = ImGui::GetCurrentWindowRead();
        if (window == nullptr || window->SkipItems) {
            return;
        }

        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float left = std::max(cursor.x + ScaleUi(22.0f), window->WorkRect.Min.x + ScaleUi(18.0f));
        const float right = window->WorkRect.Max.x - ScaleUi(7.0f);
        if (right <= left + ScaleUi(8.0f)) {
            return;
        }

        const float gap = std::max(ScaleUi(2.0f), ImGui::GetStyle().ItemSpacing.y);
        const float y = std::floor(cursor.y - gap * 0.5f) + 0.5f;
        window->DrawList->AddLine(
            ImVec2(left, y),
            ImVec2(right, y),
            ImGui::GetColorU32(WithAlpha(visual.separator, 0.56f)),
            std::max(1.0f, ScaleUi(1.0f)),
            ImDrawFlags_StrokeLegacy);
    };

    constexpr float kCascadePopupLabelMaxWidth = 320.0f;
    constexpr float kCascadePopupShortcutMaxWidth = 132.0f;

    const auto cascadePopupLabelMaxWidth = [&]() {
        return std::max(ScaleUi(96.0f), ScaleUi(kCascadePopupLabelMaxWidth));
    };

    const auto cascadePopupShortcut = [&](const std::string& shortcut) {
        return shortcut.empty()
            ? std::string()
            : EllipsizeText(shortcut, std::max(ScaleUi(48.0f), ScaleUi(kCascadePopupShortcutMaxWidth)));
    };

    const auto drawCascadeHotkey = [&](const int index, const char* idPrefix, const int depth) {
        const std::string shortcut = hotkeyShortcut(index);
        const float availableWidth = std::max(ScaleUi(32.0f), ImGui::GetContentRegionAvail().x);
        const std::string visibleShortcut = depth == 0
            ? (shortcut.empty()
                ? std::string()
                : EllipsizeText(shortcut, std::max(ScaleUi(48.0f), availableWidth * 0.42f)))
            : cascadePopupShortcut(shortcut);
        const float shortcutReserve = visibleShortcut.empty()
            ? 0.0f
            : ImGui::CalcTextSize(visibleShortcut.c_str()).x + ScaleUi(20.0f);
        const float labelMaxWidth = depth == 0
            ? std::max(ScaleUi(24.0f), availableWidth - shortcutReserve)
            : cascadePopupLabelMaxWidth();
        const float rightX = ImGui::GetCursorScreenPos().x + availableWidth;
        const std::string fullLabel = hotkeyVisibleLabel(index);
        const std::string visibleLabel = EllipsizeText(fullLabel, labelMaxWidth);
        const std::string label = labelWithId(
            visibleLabel,
            idPrefix,
            std::to_string(index));
        ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
        ImGui::MenuItem(label.c_str(), depth == 0 || visibleShortcut.empty() ? nullptr : visibleShortcut.c_str());
        ImGui::PopItemFlag();
        recordQuickMenuHit(index);
        showClippedItemTooltip(fullLabel, visibleLabel, shortcut, visibleShortcut);
        if (depth == 0) {
            drawShortcutInLastItem(visibleShortcut, rightX);
        }
    };

    const auto drawTreeHotkey = [&](const int index, const char* idPrefix) {
        const std::string shortcut = hotkeyShortcut(index);
        const float availableWidth = std::max(ScaleUi(32.0f), ImGui::GetContentRegionAvail().x);
        const std::string visibleShortcut = shortcut.empty()
            ? std::string()
            : EllipsizeText(shortcut, std::max(ScaleUi(48.0f), availableWidth * 0.42f));
        const float shortcutReserve = visibleShortcut.empty()
            ? 0.0f
            : ImGui::CalcTextSize(visibleShortcut.c_str()).x + ScaleUi(18.0f);
        const float labelMaxWidth = std::max(ScaleUi(24.0f), availableWidth - shortcutReserve);
        const float rightX = ImGui::GetCursorScreenPos().x + availableWidth;
        const std::string fullLabel = hotkeyVisibleLabel(index);
        const std::string visibleLabel = EllipsizeText(fullLabel, labelMaxWidth);
        const std::string label = labelWithId(
            visibleLabel,
            idPrefix,
            std::to_string(index));
        ImGui::Selectable(label.c_str(), false);
        recordQuickMenuHit(index);
        showClippedItemTooltip(fullLabel, visibleLabel, shortcut, visibleShortcut);
        drawShortcutInLastItem(visibleShortcut, rightX);
    };

    const auto drawCascadeDirectory = [&](auto&& self, const BinderCategory& category, FolderNode* folder, const char* idPrefix, const int depth) -> void {
        const std::vector<ExplorerItem>& items = folder ? folder->items : category.rootItems;
        bool rowDrawn = false;
        const auto drawSeparatorBeforeRow = [&]() {
            if (rowDrawn) {
                drawQuickMenuRowSeparator();
            }
            rowDrawn = true;
        };

        for (const ExplorerItem& item : items) {
            if (item.kind == ExplorerItemKind::Bind) {
                const int index = FindHotkeyIndexByOrderId(item.key);
                if (index >= 0 && hotkeys[static_cast<std::size_t>(index)].categoryId == category.id && hotkeyVisible(index)) {
                    drawSeparatorBeforeRow();
                    drawCascadeHotkey(index, idPrefix, depth);
                }
                continue;
            }

            FolderNode* child = FindFolderByNameInDirectory(category, folder, item.key);
            if (!child || !folderHasVisibleEntries(category, *child)) {
                continue;
            }
            drawSeparatorBeforeRow();
            const std::string path = category.id + "/" + JoinPath(BuildFolderPath(child));
            const float labelMaxWidth = depth == 0
                ? std::max(ScaleUi(24.0f), ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ScaleUi(8.0f))
                : cascadePopupLabelMaxWidth();
            const std::string fullLabel = FolderIconGlyph(*child) + " " + child->name;
            const std::string visibleLabel = EllipsizeText(fullLabel, labelMaxWidth);
            const std::string label = labelWithId(
                visibleLabel,
                "qm_folder_",
                path);
            const bool folderOpen = ImGui::BeginMenu(label.c_str());
            showClippedItemTooltip(fullLabel, visibleLabel, {}, {});
            if (folderOpen) {
                self(self, category, child, "qm_bind_", depth + 1);
                ImGui::EndMenu();
            }
        }
    };

    bool treeRowDrawn = false;
    const auto drawTreeDirectory = [&](auto&& self, const BinderCategory& category, FolderNode* folder, int depth) -> void {
        const std::vector<ExplorerItem>& items = folder ? folder->items : category.rootItems;
        const auto drawSeparatorBeforeRow = [&]() {
            if (treeRowDrawn) {
                drawQuickMenuRowSeparator();
            }
            treeRowDrawn = true;
        };

        for (const ExplorerItem& item : items) {
            if (item.kind == ExplorerItemKind::Bind) {
                const int index = FindHotkeyIndexByOrderId(item.key);
                if (index >= 0 && hotkeys[static_cast<std::size_t>(index)].categoryId == category.id && hotkeyVisible(index)) {
                    drawSeparatorBeforeRow();
                    drawTreeHotkey(index, "qm_tree_bind_");
                }
                continue;
            }

            FolderNode* child = FindFolderByNameInDirectory(category, folder, item.key);
            if (!child || !folderHasVisibleEntries(category, *child)) {
                continue;
            }
            drawSeparatorBeforeRow();
            const std::string path = category.id + "/" + JoinPath(BuildFolderPath(child));
            const float labelMaxWidth = std::max(ScaleUi(24.0f), ImGui::GetContentRegionAvail().x - ScaleUi(4.0f));
            const std::string fullLabel = FolderIconGlyph(*child) + " " + child->name;
            const std::string visibleLabel = EllipsizeText(fullLabel, labelMaxWidth);
            const std::string label = labelWithId(
                visibleLabel,
                "qm_tree_folder_",
                path);
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
            if (depth == 0) {
                flags |= ImGuiTreeNodeFlags_DefaultOpen;
            }
            const bool folderOpen = ImGui::TreeNodeEx(label.c_str(), flags);
            showClippedItemTooltip(fullLabel, visibleLabel, {}, {});
            if (folderOpen) {
                self(self, category, child, depth + 1);
                ImGui::TreePop();
            }
        }
    };

    ImGuiWindowFlags contentFlags = ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
    if (!quickMenuShowScrollbar) {
        contentFlags |= ImGuiWindowFlags_NoScrollbar;
    }
    const ImVec2 contentSize(0.0f, std::max(1.0f, ImGui::GetContentRegionAvail().y));
    if (ImGui::BeginChild("##quick_menu_content", contentSize, ImGuiChildFlags_None, contentFlags)) {
        if (quickMenuStyle == QuickMenuStyle::Cascade) {
            drawCascadeDirectory(drawCascadeDirectory, *activeCategory, nullptr, "qm_root_bind_", 0);
        } else {
            drawTreeDirectory(drawTreeDirectory, *activeCategory, nullptr, 0);
        }
    }
    ImGui::EndChild();

    const bool closeAfterMouseFrame = quickMenuCloseAfterMouseFrame;
    const bool mouseEventInside = quickMenuMouseEventInside;
    const bool comboHeldNow = IsQuickMenuComboPressed();
    const std::uint64_t releasedRuntimeId = std::exchange(quickMenuReleasedRuntimeId, 0);
    const bool manualHit = !categorySelectionConsumed && releasedRuntimeId != 0
        && std::any_of(quickMenuHitItems.begin(), quickMenuHitItems.end(), [&](const QuickMenuHitItem& item) {
            return item.runtimeId == releasedRuntimeId;
        });
    const int selectedHotkeyIndex = manualHit ? FindHotkeyIndexByRuntimeId(releasedRuntimeId) : -1;
    const bool imguiHovered = quickMenuWindowHovered || ImGui::IsAnyItemHovered();
    if (!categorySelectionConsumed
        && mouseEventInside
        && selectedHotkeyIndex < 0
        && (io.MouseClicked[0] || io.MouseReleased[0] || closeAfterMouseFrame)) {
        TraceQuickMenuInput(
            closeAfterMouseFrame ? "mouse_frame_no_selection" : "mouse_frame_pending",
            quickMenuPos,
            quickMenuSize,
            selectedHotkeyIndex,
            comboHeldNow,
            closeAfterMouseFrame,
            closeAfterMouseFrame,
            selectedHotkeyIndex,
            manualHit,
            imguiHovered);
    }

    if (persistentOpen && !windowOpen) {
        quickMenuOpen = false;
    }
    ImGui::End();
    ImGui::PopStyleColor(kQuickMenuStyleColorCount);
    ImGui::PopStyleVar(kQuickMenuStyleVarCount);

    if (persistentOpen && !windowOpen) {
        TraceQuickMenuInput(
            "cancel",
            quickMenuPos,
            quickMenuSize,
            selectedHotkeyIndex,
            comboHeldNow,
            false,
            true,
            selectedHotkeyIndex,
            manualHit,
            imguiHovered);
        closeQuickMenuForSelection();
        return;
    }
    if (selectedHotkeyIndex >= 0) {
        TraceQuickMenuInput(
            "selected",
            quickMenuPos,
            quickMenuSize,
            selectedHotkeyIndex,
            comboHeldNow,
            closeAfterMouseFrame,
            true,
            selectedHotkeyIndex,
            manualHit,
            imguiHovered);
        closeQuickMenuForSelection();
        TryEnqueueHotkey(selectedHotkeyIndex, 0, "quick_menu", "");
        return;
    }
    if (closeAfterMouseFrame) {
        quickMenuOpen = false;
        ResetQuickMenuVisualState();
        return;
    }

    quickMenuMouseEventPending = false;
    quickMenuMouseEventInside = false;
    quickMenuCloseAfterMouseFrame = false;
}
