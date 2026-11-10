#include "binder_module_impl.h"

#include <unordered_set>

namespace {

int FindExplorerItemIndex(
    const std::vector<ExplorerItem>& items, ExplorerItemKind kind, std::string_view key) {
    const auto found = std::find_if(items.begin(), items.end(), [&](const ExplorerItem& item) {
        return item.kind == kind && item.key == key;
    });
    return found == items.end() ? -1 : static_cast<int>(std::distance(items.begin(), found));
}

int ExplorerInsertionSlot(int size, int oldIndex, int insertIndex) {
    insertIndex = std::clamp(insertIndex, 0, size);
    return insertIndex - (oldIndex >= 0 && oldIndex < insertIndex ? 1 : 0);
}

bool IsSameExplorerInsertion(int size, int oldIndex, int insertIndex) {
    return oldIndex >= 0 && oldIndex == ExplorerInsertionSlot(size, oldIndex, insertIndex);
}

int FolderVectorIndexForOrder(const std::vector<ExplorerItem>& items, int index) {
    const auto end = items.begin() + std::clamp(index, 0, static_cast<int>(items.size()));
    return static_cast<int>(std::count_if(items.begin(), end, [](const ExplorerItem& item) {
        return item.kind == ExplorerItemKind::Folder;
    }));
}

void SyncFolderOrder(const std::vector<ExplorerItem>& items, std::vector<std::unique_ptr<FolderNode>>& children) {
    if (children.size() < 2) {
        return;
    }

    auto child = children.begin();
    for (const ExplorerItem& item : items) {
        if (item.kind == ExplorerItemKind::Folder) {
            if (child == children.end() || !*child || (*child)->name != item.key) {
                break;
            }
            ++child;
        }
    }
    if (child == children.end()) {
        return;
    }

    // Folder paths key children by name. Preserve the existing owner for ambiguous legacy paths.
    std::unordered_map<std::string_view, std::size_t> positions;
    positions.reserve(children.size());
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (!children[i] || !positions.emplace(children[i]->name, i).second) {
            return;
        }
    }

    std::size_t slot = 0;
    for (const ExplorerItem& item : items) {
        if (item.kind != ExplorerItemKind::Folder) {
            continue;
        }
        std::size_t& position = positions.at(item.key);
        if (position != slot) {
            positions.at(children[slot]->name) = position;
            std::swap(children[slot], children[position]);
            position = slot;
        }
        ++slot;
    }
}

} // namespace

std::string BinderModule::Impl::AllocateCategoryId() {
    std::string id;
    do {
        if (nextCategoryId == 0) {
            nextCategoryId = 1;
        }
        id = "category-" + std::to_string(nextCategoryId++);
    } while (FindCategoryById(id));
    return id;
}

BinderCategory BinderModule::Impl::MakeDefaultCategory() {
    BinderCategory category;
    category.id = AllocateCategoryId();
    category.name = UiSettings::Instance().Text(UiText::BinderDefaultRootFolder);
    category.conditions.assign(static_cast<std::size_t>(ConditionId::Count), false);
    return category;
}

void BinderModule::Impl::EnsureCategories() {
    if (categories.empty()) {
        categories.push_back(MakeDefaultCategory());
    }

    if (!FindCategoryById(activeCategoryId)) {
        activeCategoryId = categories.front().id;
    }
}

BinderCategory* BinderModule::Impl::FindCategoryById(std::string_view id) {
    for (BinderCategory& category : categories) {
        if (category.id == id) {
            return &category;
        }
    }
    return nullptr;
}

const BinderCategory* BinderModule::Impl::FindCategoryById(std::string_view id) const {
    for (const BinderCategory& category : categories) {
        if (category.id == id) {
            return &category;
        }
    }
    return nullptr;
}

BinderCategory& BinderModule::Impl::ActiveCategory() {
    if (BinderCategory* category = FindCategoryById(activeCategoryId)) {
        return *category;
    }
    EnsureCategories();
    return categories.front();
}

const BinderCategory& BinderModule::Impl::ActiveCategory() const {
    if (const BinderCategory* category = FindCategoryById(activeCategoryId)) {
        return *category;
    }
    return categories.front();
}

std::vector<std::unique_ptr<FolderNode>>& BinderModule::Impl::ActiveFolders() {
    return ActiveCategory().folders;
}

const std::vector<std::unique_ptr<FolderNode>>& BinderModule::Impl::ActiveFolders() const {
    return ActiveCategory().folders;
}

std::vector<ExplorerItem>& BinderModule::Impl::ActiveRootItems() {
    return ActiveCategory().rootItems;
}

const std::vector<ExplorerItem>& BinderModule::Impl::ActiveRootItems() const {
    return ActiveCategory().rootItems;
}

std::vector<std::vector<std::string>>& BinderModule::Impl::ActiveNavigationBackStack() {
    return ActiveCategory().navigationBackStack;
}

const std::vector<std::vector<std::string>>& BinderModule::Impl::ActiveNavigationBackStack() const {
    return ActiveCategory().navigationBackStack;
}

void BinderModule::Impl::SelectCategory(std::string_view categoryId) {
    if (categoryId == activeCategoryId || !FindCategoryById(categoryId)) {
        return;
    }

    if (BinderCategory* previous = FindCategoryById(activeCategoryId)) {
        previous->lastOpenFolderPath = CurrentFolderPath();
    }

    CancelInlineFolderEdit();
    folderDeleteTarget = nullptr;
    folderDeletePopupPending = false;
    folderConditionsTarget = nullptr;
    folderConditionsPopupPending = false;
    folderIconTarget = nullptr;
    folderIconPopupPending = false;
    moveFolderTarget = -1;
    moveFolderPopupPending = false;
    folderMoveUndo_.reset();
    activeCategoryId = std::string(categoryId);
    currentFolder = nullptr;
    if (BinderCategory* category = FindCategoryById(activeCategoryId)) {
        if (!category->lastOpenFolderPath.empty()) {
            currentFolder = FindFolderByPath(category->folders, category->lastOpenFolderPath);
            if (!currentFolder) {
                category->lastOpenFolderPath.clear();
            }
        }
    }
    ClearExplorerSelection();
    categoryTabSelectionTargetId = activeCategoryId;
    SaveConfig();
}

std::string BinderModule::Impl::NextCategoryName() const {
    const std::string baseName = UiSettings::Instance().Text(UiText::BinderNewCategory);
    std::string name = baseName;
    for (int suffix = 2; !CategoryNameUnique(name); ++suffix) {
        name = baseName + " " + std::to_string(suffix);
    }
    return name;
}

bool BinderModule::Impl::CategoryNameUnique(std::string_view name, const BinderCategory* ignoredCategory) const {
    for (const BinderCategory& category : categories) {
        if (&category == ignoredCategory) {
            continue;
        }
        if (binder_tags::EqualNoCaseUtf8(category.name, name)) {
            return false;
        }
    }
    return true;
}

void BinderModule::Impl::BeginRenameCategory(std::string_view categoryId) {
    BinderCategory* category = FindCategoryById(categoryId);
    if (!category) {
        return;
    }
    categoryRenameTargetId = category->id;
    categoryRenameBuffer = category->name;
    categoryRenamePopupPending = true;
}

bool BinderModule::Impl::MoveCategoryByOffset(std::string_view categoryId, int offset) {
    if (offset == 0) {
        return false;
    }
    const auto it = std::find_if(categories.begin(), categories.end(), [&](const BinderCategory& category) {
        return category.id == categoryId;
    });
    if (it == categories.end()) {
        return false;
    }
    const int index = static_cast<int>(std::distance(categories.begin(), it));
    const int target = std::clamp(index + offset, 0, static_cast<int>(categories.size()) - 1);
    if (target == index) {
        return false;
    }
    std::iter_swap(categories.begin() + index, categories.begin() + target);
    categoryTabSelectionTargetId = std::string(categoryId);
    ++categoryTabOrderRevision;
    debuglog::WriteInfo(
        "[binder] category moved id=%.*s from=%d to=%d",
        static_cast<int>(categoryId.size()),
        categoryId.data(),
        index,
        target);
    SaveConfig();
    return true;
}

void BinderModule::Impl::MoveCategoryContents(BinderCategory& from, BinderCategory& to) {
    NormalizeExplorerOrders();
    std::vector<ExplorerItem> movedOrder;
    movedOrder.reserve(from.rootItems.size());

    const auto findRootFolderByName = [](std::vector<std::unique_ptr<FolderNode>>& roots, std::string_view name) {
        return std::find_if(roots.begin(), roots.end(), [&](const std::unique_ptr<FolderNode>& folder) {
            return folder && folder->name == name;
        });
    };

    for (const ExplorerItem& item : from.rootItems) {
        if (item.kind == ExplorerItemKind::Bind) {
            const int index = FindHotkeyIndexByOrderId(item.key);
            if (index >= 0 && hotkeys[static_cast<std::size_t>(index)].categoryId == from.id) {
                hotkeys[static_cast<std::size_t>(index)].categoryId = to.id;
                movedOrder.push_back(item);
            }
            continue;
        }

        auto folderIt = findRootFolderByName(from.folders, item.key);
        if (folderIt == from.folders.end()) {
            continue;
        }

        FolderNode* folder = folderIt->get();
        const std::vector<std::string> oldPath = BuildFolderPath(folder);
        const std::string baseName = folder->name;
        std::string newName = baseName;
        for (int suffix = 2; !FolderNameUnique(to.folders, newName, nullptr); ++suffix) {
            newName = baseName + " " + std::to_string(suffix);
        }
        folder->name = newName;
        folder->parent = nullptr;
        const std::vector<std::string> newPath{ newName };
        for (HotkeyEntry& hotkey : hotkeys) {
            if (hotkey.categoryId == from.id && PathStartsWith(hotkey.folderPath, oldPath)) {
                hotkey.categoryId = to.id;
                hotkey.folderPath = ReplacePathPrefix(hotkey.folderPath, oldPath, newPath);
            }
        }

        to.folders.push_back(std::move(*folderIt));
        from.folders.erase(folderIt);
        movedOrder.push_back(ExplorerItem{ ExplorerItemKind::Folder, newName });
    }

    for (HotkeyEntry& hotkey : hotkeys) {
        if (hotkey.categoryId == from.id) {
            hotkey.categoryId = to.id;
            if (hotkey.folderPath.empty() && !hotkey.orderId.empty()) {
                movedOrder.push_back(ExplorerItem{ ExplorerItemKind::Bind, hotkey.orderId });
            }
        }
    }

    to.rootItems.insert(to.rootItems.end(), movedOrder.begin(), movedOrder.end());
    from.rootItems.clear();
    from.folders.clear();
}

void BinderModule::Impl::DeleteCategory(
    std::string_view categoryId,
    std::string_view moveTargetId,
    const bool deleteContents) {
    if (categories.size() <= 1) {
        Notify(
            NotificationGroup::Validation,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::CategoryCannotDeleteLast),
            2200.0);
        return;
    }

    auto sourceIt = std::find_if(categories.begin(), categories.end(), [&](const BinderCategory& category) {
        return category.id == categoryId;
    });
    if (sourceIt == categories.end()) {
        return;
    }

    if (!deleteContents) {
        BinderCategory* target = FindCategoryById(moveTargetId);
        if (!target || target->id == sourceIt->id) {
            return;
        }
        MoveCategoryContents(*sourceIt, *target);
    } else {
        std::vector<std::uint64_t> runtimeIds;
        for (const HotkeyEntry& hotkey : hotkeys) {
            if (hotkey.categoryId == sourceIt->id) {
                runtimeIds.push_back(hotkey.runtimeId);
            }
        }
        for (const std::uint64_t runtimeId : runtimeIds) {
            StopHotkeyByRuntimeId(runtimeId);
        }
        hotkeys.erase(
            std::remove_if(hotkeys.begin(), hotkeys.end(), [&](const HotkeyEntry& hotkey) {
                return hotkey.categoryId == sourceIt->id;
            }),
            hotkeys.end());
        RefreshNumbers();
    }

    const bool deletingActive = sourceIt->id == activeCategoryId;
    const std::string fallbackId = !deleteContents && !moveTargetId.empty()
        ? std::string(moveTargetId)
        : (sourceIt == categories.begin() ? (sourceIt + 1)->id : (sourceIt - 1)->id);
    categories.erase(sourceIt);
    ++categoryTabOrderRevision;
    if (deletingActive) {
        SelectCategory(fallbackId);
    }
    categoryTabSelectionTargetId = activeCategoryId;
    ClearExplorerSelection();
    NormalizeExplorerOrders();
    SaveConfig();
}

std::uint64_t BinderModule::Impl::AllocateHotkeyRuntimeId() {
    return nextHotkeyRuntimeId++;
}

std::string BinderModule::Impl::AllocateHotkeyOrderId() {
    std::string id;
    do {
        if (nextHotkeyOrderId == 0) {
            nextHotkeyOrderId = 1;
        }
        id = "bind-" + std::to_string(nextHotkeyOrderId++);
    } while (FindHotkeyIndexByOrderId(id) >= 0);
    return id;
}

FolderNode* BinderModule::Impl::EnsureRootFolder() {
    EnsureCategories();
    return ActiveFolders().empty() ? nullptr : ActiveFolders().front().get();
}

bool BinderModule::Impl::NormalizeLegacyRootFolderName() {
    BinderCategory& category = ActiveCategory();
    FolderNode* root = category.folders.empty() ? nullptr : category.folders.front().get();
    if (!root) {
        return false;
    }

    const std::string desiredName = UiSettings::Instance().Text(UiText::BinderDefaultRootFolder);
    if (root->name == desiredName
        || !IsLegacyRootFolderName(root->name)
        || !FolderNameUnique(category.folders, desiredName, root)) {
        return false;
    }

    const std::string oldName = root->name;
    const auto oldPath = BuildFolderPath(root);
    root->name = desiredName;
    const auto newPath = BuildFolderPath(root);
    RemapHotkeysFolderPrefix(oldPath, newPath);
    if (PathStartsWith(category.lastOpenFolderPath, oldPath)) {
        category.lastOpenFolderPath = ReplacePathPrefix(category.lastOpenFolderPath, oldPath, newPath);
    }
    for (ExplorerItem& item : category.rootItems) {
        if (item.kind == ExplorerItemKind::Folder && item.key == oldName) {
            item.key = desiredName;
        }
    }
    return true;
}

HotkeyEntry BinderModule::Impl::MakeDefaultHotkey() {
    HotkeyEntry hotkey;
    hotkey.label = UiSettings::Instance().Text(UiText::BinderDefaultHotkey);
    hotkey.hotkeyMode = HotkeyMode::ModifierTrigger;
    hotkey.messages.push_back(HotkeyMessage{ "", 0, 2 });
    hotkey.conditions.assign(static_cast<std::size_t>(ConditionId::Count), false);
    hotkey.repeatIntervalMs = kDefaultRepeatIntervalMs;
    hotkey.textConfirmation = TextConfirmation{};
    hotkey.runtimeId = AllocateHotkeyRuntimeId();
    hotkey.orderId = AllocateHotkeyOrderId();
    hotkey.categoryId = ActiveCategory().id;
    return hotkey;
}

void BinderModule::Impl::RefreshNumbers() {
    hotkeyIndexByOrderId.clear();
    hotkeyIndexByOrderId.reserve(hotkeys.size());
    for (std::size_t index = 0; index < hotkeys.size(); ++index) {
        HotkeyEntry& hotkey = hotkeys[index];
        hotkey.number = static_cast<int>(index) + 1;
        if (!hotkey.orderId.empty()) {
            hotkeyIndexByOrderId.try_emplace(hotkey.orderId, static_cast<int>(index));
        }
    }
}

std::vector<ExplorerItem>& BinderModule::Impl::ItemsForFolder(FolderNode* folder) {
    return folder ? folder->items : ActiveRootItems();
}

const std::vector<ExplorerItem>& BinderModule::Impl::ItemsForFolder(const FolderNode* folder) const {
    return folder ? folder->items : ActiveRootItems();
}

std::vector<std::string> BinderModule::Impl::FolderPathForDirectory(const FolderNode* folder) const {
    return folder ? BuildFolderPath(folder) : std::vector<std::string>{};
}

std::vector<std::string> BinderModule::Impl::CurrentFolderPath() const {
    return FolderPathForDirectory(currentFolder);
}

void BinderModule::Impl::ClearExplorerSelection() {
    explorerSelection = {};
    explorerSelectionScrollPending = false;
    selectedFolder = nullptr;
    selectedBindIndex = -1;
}

void BinderModule::Impl::SelectExplorerFolder(FolderNode* folder, const bool scrollIntoView) {
    if (!folder) {
        ClearExplorerSelection();
        return;
    }

    explorerSelection.kind = ExplorerSelectionKind::Folder;
    explorerSelection.folderId = folder->id;
    explorerSelection.bindOrderId.clear();
    explorerSelectionScrollPending = explorerSelectionScrollPending || scrollIntoView;
    selectedFolder = folder;
    selectedBindIndex = -1;
}

void BinderModule::Impl::SelectExplorerBind(const int index, const bool scrollIntoView) {
    if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
        ClearExplorerSelection();
        return;
    }

    explorerSelection.kind = ExplorerSelectionKind::Bind;
    explorerSelection.folderId = 0;
    explorerSelection.bindOrderId = hotkeys[static_cast<std::size_t>(index)].orderId;
    explorerSelectionScrollPending = explorerSelectionScrollPending || scrollIntoView;
    selectedFolder = nullptr;
    selectedBindIndex = index;
}

void BinderModule::Impl::SelectExplorerItem(
    const ExplorerItem& item,
    FolderNode* directory,
    const bool scrollIntoView) {
    if (item.kind == ExplorerItemKind::Folder) {
        SelectExplorerFolder(FindFolderByNameInDirectory(directory, item.key), scrollIntoView);
        return;
    }

    SelectExplorerBind(FindHotkeyIndexByOrderId(item.key), scrollIntoView);
}

bool BinderModule::Impl::IsExplorerFolderSelected(const FolderNode* folder) const {
    return folder != nullptr
        && explorerSelection.kind == ExplorerSelectionKind::Folder
        && explorerSelection.folderId == folder->id;
}

bool BinderModule::Impl::IsExplorerBindSelected(const int index) const {
    return index >= 0
        && index < static_cast<int>(hotkeys.size())
        && explorerSelection.kind == ExplorerSelectionKind::Bind
        && explorerSelection.bindOrderId == hotkeys[static_cast<std::size_t>(index)].orderId;
}

bool BinderModule::Impl::IsFolderEffectivelyEnabled(const FolderNode* folder) const {
    for (const FolderNode* current = folder; current != nullptr; current = current->parent) {
        if (!current->enabled) {
            return false;
        }
    }
    return true;
}

bool BinderModule::Impl::IsFolderPathEnabled(
    const BinderCategory& category,
    const std::vector<std::string>& path) const {
    if (path.empty()) {
        return true;
    }

    const FolderNode* folder = FindFolderByPath(category.folders, path);
    return !folder || IsFolderEffectivelyEnabled(folder);
}

bool BinderModule::Impl::IsHotkeyFolderEnabled(const HotkeyEntry& hotkey) const {
    if (hotkey.folderPath.empty()) {
        return true;
    }

    const BinderCategory* category = FindCategoryById(hotkey.categoryId);
    return !category || IsFolderPathEnabled(*category, hotkey.folderPath);
}

bool BinderModule::Impl::IsHotkeyEffectivelyEnabled(const HotkeyEntry& hotkey) const {
    return hotkey.enabled && IsHotkeyFolderEnabled(hotkey);
}

bool BinderModule::Impl::IsHotkeyEffectivelyEnabled(const int index) const {
    return index >= 0
        && index < static_cast<int>(hotkeys.size())
        && IsHotkeyEffectivelyEnabled(hotkeys[static_cast<std::size_t>(index)]);
}

bool BinderModule::Impl::IsExplorerSelectionVisibleInFolder(const ExplorerSelection& selection, FolderNode* directory) {
    if (selection.kind == ExplorerSelectionKind::None) {
        return true;
    }

    const std::vector<ExplorerItem>& items = ItemsForFolder(directory);
    if (selection.kind == ExplorerSelectionKind::Bind) {
        return std::any_of(items.begin(), items.end(), [&](const ExplorerItem& item) {
            return item.kind == ExplorerItemKind::Bind && item.key == selection.bindOrderId;
        });
    }

    FolderNode* folder = FindFolderByIdR(ActiveFolders(), selection.folderId);
    if (!folder || folder->parent != directory) {
        return false;
    }
    return std::any_of(items.begin(), items.end(), [&](const ExplorerItem& item) {
        return item.kind == ExplorerItemKind::Folder && item.key == folder->name;
    });
}

int BinderModule::Impl::FindExplorerSelectionIndex(
    const std::vector<ExplorerItem>& items,
    FolderNode* directory) const {
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const ExplorerItem& item = items[static_cast<std::size_t>(i)];
        if (item.kind == ExplorerItemKind::Folder) {
            const FolderNode* folder = FindFolderByNameInDirectory(directory, item.key);
            if (IsExplorerFolderSelected(folder)) {
                return i;
            }
            continue;
        }

        if (explorerSelection.kind == ExplorerSelectionKind::Bind && explorerSelection.bindOrderId == item.key) {
            return i;
        }
    }
    return -1;
}

void BinderModule::Impl::MoveExplorerSelection(const int delta) {
    if (delta == 0) {
        return;
    }

    const std::vector<ExplorerItem>& items = ItemsForFolder(currentFolder);
    if (items.empty()) {
        ClearExplorerSelection();
        return;
    }

    int index = FindExplorerSelectionIndex(items, currentFolder);
    if (index < 0) {
        index = delta > 0 ? 0 : static_cast<int>(items.size()) - 1;
    } else {
        index = std::clamp(index + delta, 0, static_cast<int>(items.size()) - 1);
    }

    SelectExplorerItem(items[static_cast<std::size_t>(index)], currentFolder, true);
}

void BinderModule::Impl::SelectExplorerNeighborAfterRemoval(
    FolderNode* directory,
    const ExplorerItem& removedItem,
    const std::vector<ExplorerItem>& beforeItems) {
    const std::vector<ExplorerItem>& afterItems = ItemsForFolder(directory);
    if (afterItems.empty()) {
        ClearExplorerSelection();
        return;
    }

    int removedIndex = -1;
    for (int i = 0; i < static_cast<int>(beforeItems.size()); ++i) {
        const ExplorerItem& item = beforeItems[static_cast<std::size_t>(i)];
        if (item.kind == removedItem.kind && item.key == removedItem.key) {
            removedIndex = i;
            break;
        }
    }

    if (removedIndex < 0) {
        removedIndex = 0;
    }
    const int nextIndex = std::clamp(removedIndex, 0, static_cast<int>(afterItems.size()) - 1);
    SelectExplorerItem(afterItems[static_cast<std::size_t>(nextIndex)], directory, true);
}

FolderNode* BinderModule::Impl::FindFolderByNameInDirectory(FolderNode* folder, std::string_view name) const {
    return FindFolderByNameInDirectory(ActiveCategory(), folder, name);
}

FolderNode* BinderModule::Impl::FindFolderByNameInDirectory(
    const BinderCategory& category,
    FolderNode* folder,
    std::string_view name) const {
    const auto& children = folder ? folder->children : category.folders;
    for (const auto& child : children) {
        if (child && child->name == name) {
            return child.get();
        }
    }
    return nullptr;
}

void BinderModule::Impl::OpenFolder(FolderNode* folder, const bool pushHistory) {
    if (currentFolder == folder) {
        return;
    }
    CancelInlineFolderEdit();
    if (pushHistory) {
        auto& navigationBackStack = ActiveNavigationBackStack();
        navigationBackStack.push_back(CurrentFolderPath());
        if (navigationBackStack.size() > 64) {
            navigationBackStack.erase(navigationBackStack.begin());
        }
    }
    currentFolder = folder;
    ActiveCategory().lastOpenFolderPath = CurrentFolderPath();
    ClearExplorerSelection();
    if (saveLastOpenFolder) {
        SaveConfig();
    }
}

void BinderModule::Impl::QueueFolderOpenStateSave() {
    if (saveFolderOpenState) {
        SaveConfig();
    }
}

void BinderModule::Impl::SetFolderOpenState(FolderNode* folder, const bool open) {
    if (!folder || folder->open == open) {
        return;
    }

    folder->open = open;
    QueueFolderOpenStateSave();
}

void BinderModule::Impl::NavigateUp() {
    if (!currentFolder) {
        return;
    }
    OpenFolder(currentFolder->parent, true);
}

void BinderModule::Impl::NavigateBack() {
    auto& navigationBackStack = ActiveNavigationBackStack();
    while (!navigationBackStack.empty()) {
        auto path = std::move(navigationBackStack.back());
        navigationBackStack.pop_back();
        FolderNode* folder = path.empty() ? nullptr : FindFolderByPath(ActiveFolders(), path);
        if ((path.empty() || folder) && folder != currentFolder) {
            OpenFolder(folder, false);
            return;
        }
    }
}

void BinderModule::Impl::NormalizeExplorerOrders() {
    EnsureCategories();
    using DirectoryBinds = std::map<std::vector<std::string>, std::vector<std::string_view>>;
    std::unordered_map<std::string_view, DirectoryBinds> bindsByDirectory;
    for (const HotkeyEntry& hotkey : hotkeys) {
        bindsByDirectory[hotkey.categoryId][hotkey.folderPath].push_back(hotkey.orderId);
    }

    const auto normalizeDirectory = [&](auto&& self, DirectoryBinds& dirs, std::vector<std::string>& path,
                                        std::vector<ExplorerItem>& items, auto& children) -> void {
        std::unordered_set<std::string_view> missingFolders;
        for (const auto& child : children) {
            if (child) {
                missingFolders.insert(child->name);
            }
        }

        const auto directoryBinds = dirs.find(path);
        std::unordered_set<std::string_view> missingBinds;
        if (directoryBinds != dirs.end()) {
            const auto& orderIds = directoryBinds->second;
            missingBinds.insert(orderIds.begin(), orderIds.end());
        }

        items.erase(std::remove_if(items.begin(), items.end(), [&](const ExplorerItem& item) {
            auto& missing = item.kind == ExplorerItemKind::Folder ? missingFolders : missingBinds;
            return missing.erase(item.key) == 0;
        }), items.end());
        for (const auto& child : children) {
            if (child && missingFolders.erase(child->name)) {
                items.push_back(ExplorerItem{ ExplorerItemKind::Folder, child->name });
            }
        }
        if (directoryBinds != dirs.end()) {
            for (const std::string_view orderId : directoryBinds->second) {
                if (missingBinds.erase(orderId)) {
                    items.push_back(ExplorerItem{ ExplorerItemKind::Bind, std::string(orderId) });
                }
            }
            dirs.erase(directoryBinds);
        }

        SyncFolderOrder(items, children);
        for (const auto& child : children) {
            if (child) {
                path.push_back(child->name);
                self(self, dirs, path, child->items, child->children);
                path.pop_back();
            }
        }
    };

    std::vector<std::string> path;
    for (BinderCategory& category : categories) {
        normalizeDirectory(normalizeDirectory, bindsByDirectory[category.id], path, category.rootItems, category.folders);
    }
    for (const auto& [categoryId, dirs] : bindsByDirectory) {
        if (!dirs.empty()) {
            debuglog::WriteError(
                "[binder][config] invalid explorer folders category=%.*s count=%llu",
                static_cast<int>(categoryId.size()),
                categoryId.data(),
                static_cast<unsigned long long>(dirs.size()));
        }
    }
}

void BinderModule::Impl::RemoveBindFromExplorerOrders(const std::string& orderId) {
    const int index = FindHotkeyIndexByOrderId(orderId);
    if (index < 0) {
        return;
    }

    const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(index)];
    BinderCategory* category = FindCategoryById(hotkey.categoryId);
    if (!category) {
        return;
    }
    FolderNode* folder = hotkey.folderPath.empty() ? nullptr : FindFolderByPath(category->folders, hotkey.folderPath);
    auto& items = folder ? folder->items : category->rootItems;
    std::erase_if(items, [&](const ExplorerItem& item) {
        return item.kind == ExplorerItemKind::Bind && item.key == orderId;
    });
}

void BinderModule::Impl::RemoveFolderFromParentOrder(FolderNode* folder) {
    if (!folder) {
        return;
    }
    auto& items = ItemsForFolder(folder->parent);
    items.erase(
        std::remove_if(items.begin(), items.end(), [&](const ExplorerItem& item) {
            return item.kind == ExplorerItemKind::Folder && item.key == folder->name;
        }),
        items.end());
}

bool BinderModule::Impl::InsertExplorerItem(FolderNode* folder, ExplorerItem item, int index) {
    if (item.key.empty()) {
        return false;
    }
    auto& items = ItemsForFolder(folder);
    items.erase(
        std::remove_if(items.begin(), items.end(), [&](const ExplorerItem& existing) {
            return existing.kind == item.kind && existing.key == item.key;
        }),
        items.end());
    index = std::clamp(index, 0, static_cast<int>(items.size()));
    items.insert(items.begin() + index, std::move(item));
    return true;
}

void BinderModule::Impl::AppendExplorerItemIfMissing(FolderNode* folder, ExplorerItem item) {
    const auto& items = ItemsForFolder(folder);
    const bool exists = std::any_of(items.begin(), items.end(), [&](const ExplorerItem& existing) {
        return existing.kind == item.kind && existing.key == item.key;
    });
    if (!exists) {
        InsertExplorerItem(folder, std::move(item), static_cast<int>(items.size()));
    }
}

bool BinderModule::Impl::MoveBindToExplorerDirectory(
    const int hotkeyIndex,
    FolderNode* targetFolder,
    std::optional<int> insertIndex,
    std::string_view source) {
    if (hotkeyIndex < 0 || hotkeyIndex >= static_cast<int>(hotkeys.size())) {
        return false;
    }

    HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(hotkeyIndex)];
    const std::string& orderId = hotkey.orderId;
    const auto& targetItems = ItemsForFolder(targetFolder);
    const std::string& categoryId = ActiveCategory().id;
    std::vector<std::string> targetPath = FolderPathForDirectory(targetFolder);
    const bool followMove = !StartsWith(source, "explorer_");
    const bool sameDirectory = hotkey.categoryId == categoryId && hotkey.folderPath == targetPath;
    const int oldIndex = sameDirectory ? FindExplorerItemIndex(targetItems, ExplorerItemKind::Bind, orderId) : -1;
    const int size = static_cast<int>(targetItems.size());
    const int requestedIndex = insertIndex.value_or(size);
    if (IsSameExplorerInsertion(size, oldIndex, requestedIndex) || (oldIndex >= 0 && !insertIndex && followMove)) {
        if (followMove) {
            OpenFolder(targetFolder, true);
            SelectExplorerBind(hotkeyIndex, true);
        }
        return true;
    }

    RemoveBindFromExplorerOrders(orderId);
    hotkey.categoryId = categoryId;
    hotkey.folderPath = std::move(targetPath);
    InsertExplorerItem(
        targetFolder,
        ExplorerItem{ ExplorerItemKind::Bind, orderId },
        ExplorerInsertionSlot(size, oldIndex, requestedIndex));
    if (followMove) {
        OpenFolder(targetFolder, true);
    }
    if (currentFolder == targetFolder) {
        SelectExplorerBind(hotkeyIndex, true);
    } else if (targetFolder && targetFolder->parent == currentFolder) {
        SelectExplorerFolder(targetFolder, true);
    } else {
        ClearExplorerSelection();
    }

    debuglog::WriteInfo(
        "[binder] bind moved index=%d source=%.*s folder=%s",
        hotkeyIndex,
        static_cast<int>(source.size()),
        source.data(),
        JoinPath(hotkey.folderPath).c_str());
    SaveConfig();
    return true;
}

bool BinderModule::Impl::MoveBindToCategoryRoot(
    const int hotkeyIndex,
    std::string_view targetCategoryId,
    std::string_view source) {
    if (hotkeyIndex < 0 || hotkeyIndex >= static_cast<int>(hotkeys.size())) {
        return false;
    }

    BinderCategory* targetCategory = FindCategoryById(targetCategoryId);
    if (!targetCategory) {
        return false;
    }
    if (targetCategory->id == ActiveCategory().id) {
        return MoveBindToExplorerDirectory(hotkeyIndex, nullptr, std::nullopt, source);
    }

    HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(hotkeyIndex)];
    const std::string& orderId = hotkey.orderId;

    RemoveBindFromExplorerOrders(orderId);
    hotkey.categoryId = targetCategory->id;
    hotkey.folderPath.clear();
    targetCategory->rootItems.push_back(ExplorerItem{ ExplorerItemKind::Bind, orderId });
    ClearExplorerSelection();

    debuglog::WriteInfo(
        "[binder] bind moved index=%d source=%.*s category=%s folder=<root>",
        hotkeyIndex,
        static_cast<int>(source.size()),
        source.data(),
        targetCategory->id.c_str());
    SaveConfig();
    return true;
}

bool BinderModule::Impl::CanMoveFolderToExplorerDirectory(
    const int folderId,
    FolderNode* targetFolder,
    const int insertIndex,
    bool* noop) {
    if (noop) {
        *noop = false;
    }

    FolderListPos from;
    if (!FindFolderListPos(ActiveFolders(), nullptr, folderId, from)) {
        return false;
    }
    FolderNode* moving = (*from.list)[static_cast<std::size_t>(from.index)].get();
    if (!moving) {
        return false;
    }

    FolderListPos dest{ targetFolder ? &targetFolder->children : &ActiveFolders(), 0, targetFolder };
    if (!IsValidFolderDropTarget(from, dest, nullptr)) {
        return false;
    }
    if (noop && moving->parent == targetFolder) {
        const auto& items = ItemsForFolder(targetFolder);
        const int oldIndex = FindExplorerItemIndex(items, ExplorerItemKind::Folder, moving->name);
        *noop = IsSameExplorerInsertion(static_cast<int>(items.size()), oldIndex, insertIndex);
    }
    return true;
}

bool BinderModule::Impl::MoveFolderToExplorerDirectory(
    const int folderId,
    FolderNode* targetFolder,
    int insertIndex,
    std::string_view source,
    const bool recordUndo) {
    FolderListPos from;
    if (!FindFolderListPos(ActiveFolders(), nullptr, folderId, from)) {
        return false;
    }
    FolderNode* moving = (*from.list)[static_cast<std::size_t>(from.index)].get();
    if (!moving) {
        return false;
    }

    const auto& targetOrder = ItemsForFolder(targetFolder);
    FolderListPos dest{ targetFolder ? &targetFolder->children : &ActiveFolders(),
        FolderVectorIndexForOrder(targetOrder, insertIndex), targetFolder };

    bool noop = false;
    if (!IsValidFolderDropTarget(from, dest, &noop)) {
        debuglog::WriteError(
            "[binder] explorer folder move rejected id=%d source=%.*s",
            folderId,
            static_cast<int>(source.size()),
            source.data());
        Notify(
            NotificationGroup::Validation,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::ToastFolderMoveInvalid),
            2200.0);
        return false;
    }

    FolderNode* oldParent = moving->parent;
    const std::string folderName = moving->name;
    const auto& oldItems = ItemsForFolder(oldParent);
    const int oldOrderIndex = FindExplorerItemIndex(oldItems, ExplorerItemKind::Folder, folderName);
    const int size = static_cast<int>(targetOrder.size());
    const int targetOldIndex = oldParent == targetFolder ? oldOrderIndex : -1;
    const bool followMove = !StartsWith(source, "explorer_");
    if (oldParent == targetFolder && (followMove || IsSameExplorerInsertion(size, targetOldIndex, insertIndex))) {
        if (followMove) {
            OpenFolder(targetFolder, true);
            SelectExplorerFolder(moving, true);
        }
        return true;
    }
    insertIndex = ExplorerInsertionSlot(size, targetOldIndex, insertIndex);

    RemoveFolderFromParentOrder(moving);
    if (!noop) {
        const bool reparented = oldParent != targetFolder;
        const std::vector<std::string> oldPath = reparented ? BuildFolderPath(moving) : std::vector<std::string>{};
        const int targetIndex = ExplorerInsertionSlot(
            static_cast<int>(dest.list->size()), reparented ? -1 : from.index, dest.index);
        std::unique_ptr<FolderNode> extracted = std::move((*from.list)[static_cast<std::size_t>(from.index)]);
        from.list->erase(from.list->begin() + from.index);
        moving->parent = targetFolder;
        dest.list->insert(dest.list->begin() + targetIndex, std::move(extracted));
        if (reparented) {
            RemapHotkeysFolderPrefix(oldPath, BuildFolderPath(moving));
            ExpandFolderBranch(targetFolder);
        }
    }

    InsertExplorerItem(targetFolder, ExplorerItem{ ExplorerItemKind::Folder, folderName }, insertIndex);
    if (recordUndo) {
        folderMoveUndo_ = FolderMoveUndo{ folderId, oldParent ? oldParent->id : -1, oldOrderIndex };
    }
    if (followMove) {
        OpenFolder(targetFolder, true);
    }
    if (currentFolder == targetFolder) {
        SelectExplorerFolder(moving, true);
    } else if (targetFolder && targetFolder->parent == currentFolder) {
        SelectExplorerFolder(targetFolder, true);
    } else {
        ClearExplorerSelection();
    }
    debuglog::WriteInfo(
        "[binder] explorer folder moved id=%d source=%.*s",
        folderId,
        static_cast<int>(source.size()),
        source.data());
    SaveConfig();
    return true;
}

bool BinderModule::Impl::MoveFolderToCategoryRoot(
    const int folderId,
    std::string_view targetCategoryId,
    std::string_view source) {
    BinderCategory& sourceCategory = ActiveCategory();
    BinderCategory* targetCategory = FindCategoryById(targetCategoryId);
    if (!targetCategory) {
        return false;
    }
    if (targetCategory->id == sourceCategory.id) {
        return MoveFolderToExplorerDirectory(
            folderId,
            nullptr,
            static_cast<int>(sourceCategory.rootItems.size()),
            source,
            true);
    }

    FolderListPos from;
    if (!FindFolderListPos(sourceCategory.folders, nullptr, folderId, from)) {
        return false;
    }

    FolderNode* moving = (*from.list)[static_cast<std::size_t>(from.index)].get();
    if (!moving) {
        return false;
    }

    const std::vector<std::string> oldPath = BuildFolderPath(moving);
    const std::string baseName = moving->name;
    std::string newName = baseName;
    for (int suffix = 2; !FolderNameUnique(targetCategory->folders, newName, nullptr); ++suffix) {
        newName = baseName + " " + std::to_string(suffix);
    }

    if (IsUnderOrEqual(moving, currentFolder)) {
        currentFolder = moving->parent;
        sourceCategory.lastOpenFolderPath = CurrentFolderPath();
    }
    CancelInlineFolderEdit();
    RemoveFolderFromParentOrder(moving);
    std::unique_ptr<FolderNode> extracted = std::move((*from.list)[static_cast<std::size_t>(from.index)]);
    from.list->erase(from.list->begin() + from.index);
    extracted->name = newName;
    extracted->parent = nullptr;

    targetCategory->folders.push_back(std::move(extracted));
    targetCategory->rootItems.push_back(ExplorerItem{ ExplorerItemKind::Folder, newName });

    const std::vector<std::string> newPath{ newName };
    for (HotkeyEntry& hotkey : hotkeys) {
        if (hotkey.categoryId == sourceCategory.id && PathStartsWith(hotkey.folderPath, oldPath)) {
            hotkey.categoryId = targetCategory->id;
            hotkey.folderPath = ReplacePathPrefix(hotkey.folderPath, oldPath, newPath);
        }
    }
    std::erase_if(sourceCategory.navigationBackStack, [&](const auto& path) {
        return PathStartsWith(path, oldPath);
    });

    folderMoveUndo_.reset();
    ClearExplorerSelection();

    debuglog::WriteInfo(
        "[binder] folder moved id=%d source=%.*s category=%s oldPath=%s newPath=%s",
        folderId,
        static_cast<int>(source.size()),
        source.data(),
        targetCategory->id.c_str(),
        JoinPath(oldPath).c_str(),
        JoinPath(newPath).c_str());
    SaveConfig();
    return true;
}

bool BinderModule::Impl::MoveFolderToCategoryDirectory(
    const int folderId,
    std::string_view targetCategoryId,
    const std::vector<std::string>& targetFolderPath,
    std::string_view source) {
    BinderCategory& sourceCategory = ActiveCategory();
    BinderCategory* targetCategory = FindCategoryById(targetCategoryId);
    if (!targetCategory) {
        return false;
    }

    if (targetCategory->id == sourceCategory.id) {
        FolderNode* targetFolder = nullptr;
        if (!targetFolderPath.empty()) {
            targetFolder = FindFolderByPath(ActiveFolders(), targetFolderPath);
            if (!targetFolder) {
                return false;
            }
        }
        const int insertIndex = static_cast<int>(ItemsForFolder(targetFolder).size());
        return MoveFolderToExplorerDirectory(folderId, targetFolder, insertIndex, source, true);
    }

    FolderListPos from;
    if (!FindFolderListPos(sourceCategory.folders, nullptr, folderId, from)) {
        return false;
    }

    FolderNode* moving = (*from.list)[static_cast<std::size_t>(from.index)].get();
    if (!moving) {
        return false;
    }

    FolderNode* targetFolder = nullptr;
    if (!targetFolderPath.empty()) {
        targetFolder = FindFolderByPath(targetCategory->folders, targetFolderPath);
        if (!targetFolder) {
            return false;
        }
    }
    if (!CanReparentFolder(*moving, targetFolder)) {
        return false;
    }

    CancelInlineFolderEdit();
    const std::vector<std::string> oldPath = BuildFolderPath(moving);
    const std::string baseName = moving->name;
    auto& targetChildren = targetFolder ? targetFolder->children : targetCategory->folders;
    std::string newName = baseName;
    for (int suffix = 2; !FolderNameUnique(targetChildren, newName, nullptr); ++suffix) {
        newName = baseName + " " + std::to_string(suffix);
    }

    RemoveFolderFromParentOrder(moving);
    std::unique_ptr<FolderNode> extracted = std::move((*from.list)[static_cast<std::size_t>(from.index)]);
    from.list->erase(from.list->begin() + from.index);
    extracted->name = newName;
    extracted->parent = targetFolder;
    FolderNode* movedFolder = extracted.get();
    targetChildren.push_back(std::move(extracted));

    auto& targetItems = targetFolder ? targetFolder->items : targetCategory->rootItems;
    targetItems.push_back(ExplorerItem{ ExplorerItemKind::Folder, newName });

    std::vector<std::string> newPath = targetFolderPath;
    newPath.push_back(newName);
    for (HotkeyEntry& hotkey : hotkeys) {
        if (hotkey.categoryId == sourceCategory.id && PathStartsWith(hotkey.folderPath, oldPath)) {
            hotkey.categoryId = targetCategory->id;
            hotkey.folderPath = ReplacePathPrefix(hotkey.folderPath, oldPath, newPath);
        }
    }
    std::erase_if(sourceCategory.navigationBackStack, [&](const auto& path) {
        return PathStartsWith(path, oldPath);
    });

    if (IsUnderOrEqual(movedFolder, currentFolder)) {
        currentFolder = from.listParent;
        sourceCategory.lastOpenFolderPath = CurrentFolderPath();
    }
    SelectCategory(targetCategory->id);
    currentFolder = targetFolder;
    targetCategory->lastOpenFolderPath = targetFolderPath;
    SelectExplorerFolder(movedFolder, true);
    ExpandFolderBranch(targetFolder);

    debuglog::WriteInfo(
        "[binder] folder moved id=%d source=%.*s category=%s oldPath=%s newPath=%s",
        folderId,
        static_cast<int>(source.size()),
        source.data(),
        targetCategory->id.c_str(),
        JoinPath(oldPath).c_str(),
        JoinPath(newPath).c_str());
    SaveConfig();
    return true;
}

ExplorerDirectoryDropStatus BinderModule::Impl::CanDropExplorerPayloadToDirectory(
    const ImGuiPayload* payload,
    FolderNode* targetFolder,
    const bool rejectNoop) {
    if (!payload) {
        return ExplorerDirectoryDropStatus::None;
    }

    if (IsExplorerBindDragPayload(payload)) {
        const int hotkeyIndex = *static_cast<const int*>(payload->Data);
        if (hotkeyIndex < 0 || hotkeyIndex >= static_cast<int>(hotkeys.size())) {
            return ExplorerDirectoryDropStatus::Invalid;
        }

        const HotkeyEntry& hotkey = hotkeys[static_cast<std::size_t>(hotkeyIndex)];
        if (hotkey.categoryId != ActiveCategory().id) {
            return ExplorerDirectoryDropStatus::Invalid;
        }
        if (rejectNoop && hotkey.folderPath == FolderPathForDirectory(targetFolder)) {
            return ExplorerDirectoryDropStatus::Noop;
        }
        return ExplorerDirectoryDropStatus::Accept;
    }

    int folderId = 0;
    if (!TryGetExplorerFolderDragId(payload, folderId)) {
        return ExplorerDirectoryDropStatus::None;
    }

    FolderListPos from{};
    if (!FindFolderListPos(ActiveFolders(), nullptr, folderId, from)) {
        return ExplorerDirectoryDropStatus::Invalid;
    }
    FolderNode* moving = (*from.list)[static_cast<std::size_t>(from.index)].get();
    FolderListPos dest{ targetFolder ? &targetFolder->children : &ActiveFolders(), 0, targetFolder };
    if (!moving || !IsValidFolderDropTarget(from, dest, nullptr)) {
        return ExplorerDirectoryDropStatus::Invalid;
    }
    if (rejectNoop && moving->parent == targetFolder) {
        return ExplorerDirectoryDropStatus::Noop;
    }

    return ExplorerDirectoryDropStatus::Accept;
}

bool BinderModule::Impl::DropExplorerPayloadToDirectory(
    const ImGuiPayload* payload,
    FolderNode* targetFolder,
    std::string_view source) {
    if (!payload) {
        return false;
    }

    bool moved = false;
    if (IsExplorerBindDragPayload(payload)) {
        moved = MoveBindToExplorerDirectory(
            *static_cast<const int*>(payload->Data),
            targetFolder,
            std::nullopt,
            source);
    } else {
        int folderId = 0;
        if (!TryGetExplorerFolderDragId(payload, folderId)) {
            return false;
        }
        moved = MoveFolderToExplorerDirectory(
            folderId,
            targetFolder,
            static_cast<int>(ItemsForFolder(targetFolder).size()),
            source,
            true);
    }

    if (moved && (StartsWith(source, "explorer_breadcrumb") || StartsWith(source, "explorer_search"))) {
        ClearExplorerSelection();
    }
    return moved;
}

bool BinderModule::Impl::DropExplorerPayloadToTwoPaneDirectory(
    const ImGuiPayload* payload,
    FolderNode* targetFolder,
    std::optional<int> insertIndex,
    std::string_view source) {
    if (!payload) {
        return false;
    }

    ExplorerSelection preservedSelection = explorerSelection;
    FolderNode* preservedSelectedFolder = selectedFolder;
    const int preservedSelectedBindIndex = selectedBindIndex;
    const bool preservedScrollPending = explorerSelectionScrollPending;

    bool moved = false;
    if (IsExplorerBindDragPayload(payload)) {
        moved = MoveBindToExplorerDirectory(
            *static_cast<const int*>(payload->Data),
            targetFolder,
            insertIndex,
            source);
    } else {
        int folderId = 0;
        if (!TryGetExplorerFolderDragId(payload, folderId)) {
            return false;
        }
        moved = MoveFolderToExplorerDirectory(
            folderId,
            targetFolder,
            insertIndex.value_or(static_cast<int>(ItemsForFolder(targetFolder).size())),
            source,
            true);
    }

    if (!moved) {
        return false;
    }

    if (IsExplorerSelectionVisibleInFolder(preservedSelection, currentFolder)) {
        explorerSelection = std::move(preservedSelection);
        selectedFolder = preservedSelectedFolder;
        selectedBindIndex = preservedSelectedBindIndex;
        explorerSelectionScrollPending = preservedScrollPending;
    } else {
        ClearExplorerSelection();
    }
    return true;
}

ExplorerDirectoryDropStatus BinderModule::Impl::DrawExplorerDirectoryDropTarget(
    const ImRect& rect,
    FolderNode* targetFolder,
    std::string_view source,
    const bool activeCategoryTarget,
    const bool rejectCurrentFolder,
    const bool rejectNoop) {
    const ImGuiPayload* activePayload = ActiveExplorerDragPayload();
    if (!activePayload || !ImGui::IsMouseHoveringRect(rect.Min, rect.Max, true)
        || !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        return ExplorerDirectoryDropStatus::None;
    }

    ExplorerDirectoryDropStatus status = ExplorerDirectoryDropStatus::None;
    if (!activeCategoryTarget) {
        status = ExplorerDirectoryDropStatus::Invalid;
    } else if (rejectCurrentFolder && targetFolder == currentFolder) {
        status = ExplorerDirectoryDropStatus::Noop;
    } else {
        status = CanDropExplorerPayloadToDirectory(activePayload, targetFolder, rejectNoop);
    }

    if (status != ExplorerDirectoryDropStatus::None) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImU32 borderColor = ImGui::GetColorU32(ImGuiCol_DragDropTarget);
        ImVec4 fill = ImGui::ColorConvertU32ToFloat4(borderColor);
        fill.w = std::min(0.32f, fill.w * 0.22f);
        if (status != ExplorerDirectoryDropStatus::Accept) {
            borderColor = ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.82f);
            fill = ImGui::GetStyle().Colors[ImGuiCol_FrameBg];
            fill.w = 0.42f;
        }
        drawList->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(fill), ScaleUi(4.0f));
        drawList->AddRect(rect.Min, rect.Max, borderColor, ScaleUi(4.0f), ScaleUi(1.5f), ImDrawFlags_StrokeLegacy);

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            UiSettings& ui = UiSettings::Instance();
            const char* tooltip = ui.Text(UiText::BinderDropMoveHere);
            if (!activeCategoryTarget) {
                tooltip = ui.Text(UiText::BinderDropCrossCategoryDisabled);
            } else if (status == ExplorerDirectoryDropStatus::Noop) {
                tooltip = ui.Text(UiText::BinderDropCurrentFolder);
            } else if (status == ExplorerDirectoryDropStatus::Invalid) {
                tooltip = ui.Text(UiText::ToastFolderMoveInvalid);
            }
            ImGui::SetTooltip("%s", tooltip);
        }
    }

    if (status == ExplorerDirectoryDropStatus::Accept && ImGui::BeginDragDropTarget()) {
        if (!IsExplorerBindDragPayload(activePayload)) {
            folderDropTarget_ = FolderDropTarget{ targetFolder, static_cast<int>(ItemsForFolder(targetFolder).size()), source };
        } else if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload(kBindDragPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
            payload && payload->IsDelivery()) {
            DropExplorerPayloadToDirectory(payload, targetFolder, source);
        }
        ImGui::EndDragDropTarget();
    }

    return status;
}

int BinderModule::Impl::RemapHotkeysFolderPrefix(
    const std::vector<std::string>& oldPath,
    const std::vector<std::string>& newPath) {
    int changed = 0;
    BinderCategory& category = ActiveCategory();
    for (HotkeyEntry& hotkey : hotkeys) {
        if (hotkey.categoryId != category.id || !PathStartsWith(hotkey.folderPath, oldPath)) {
            continue;
        }
        hotkey.folderPath = ReplacePathPrefix(hotkey.folderPath, oldPath, newPath);
        ++changed;
    }
    for (auto& path : category.navigationBackStack) {
        if (PathStartsWith(path, oldPath)) {
            path = ReplacePathPrefix(path, oldPath, newPath);
        }
    }
    return changed;
}

int BinderModule::Impl::MoveHotkeysFromFolderPath(
    const std::vector<std::string>& fromPath,
    const std::vector<std::string>& toPath) {
    int changed = 0;
    const std::string categoryId = ActiveCategory().id;
    for (HotkeyEntry& hotkey : hotkeys) {
        if (hotkey.categoryId != categoryId || !PathStartsWith(hotkey.folderPath, fromPath)) {
            continue;
        }
        hotkey.folderPath = toPath;
        ++changed;
    }
    return changed;
}

int BinderModule::Impl::DeleteHotkeysFromFolderPath(const std::vector<std::string>& fromPath) {
    const std::string categoryId = ActiveCategory().id;
    std::vector<std::uint64_t> runtimeIdsToStop;
    runtimeIdsToStop.reserve(hotkeys.size());
    const auto inRemovedFolder = [&](const HotkeyEntry& hotkey) {
        return hotkey.categoryId == categoryId && PathStartsWith(hotkey.folderPath, fromPath);
    };
    for (const HotkeyEntry& hotkey : hotkeys) {
        if (inRemovedFolder(hotkey)) {
            runtimeIdsToStop.push_back(hotkey.runtimeId);
        }
    }
    if (runtimeIdsToStop.empty()) {
        return 0;
    }
    for (const std::uint64_t runtimeId : runtimeIdsToStop) {
        StopHotkeyByRuntimeId(runtimeId);
    }

    // The caller immediately removes the owning folder and all its item lists.
    const auto removed = std::erase_if(hotkeys, inRemovedFolder);
    RefreshNumbers();
    if (explorerSelection.kind == ExplorerSelectionKind::Bind) {
        selectedBindIndex = FindHotkeyIndexByOrderId(explorerSelection.bindOrderId);
        if (selectedBindIndex < 0) {
            ClearExplorerSelection();
        }
    }
    bindDeleteTarget = -1;
    moveBindTarget = -1;
    bindLinesTarget = -1;
    return static_cast<int>(removed);
}

void BinderModule::Impl::MoveBindToFolderPath(
    const int hotkeyIndex,
    const std::vector<std::string>& folderPath,
    std::string_view source) {
    if (hotkeyIndex < 0 || hotkeyIndex >= static_cast<int>(hotkeys.size())) {
        debuglog::WriteError(
            "[binder] bind move rejected index=%d source=%.*s reason=out_of_range",
            hotkeyIndex,
            static_cast<int>(source.size()),
            source.data());
        return;
    }

    FolderNode* targetFolder = nullptr;
    const std::string folderPathText = folderPath.empty() ? std::string("<unfiled>") : JoinPath(folderPath);
    if (!folderPath.empty()) {
        targetFolder = FindFolderByPath(ActiveFolders(), folderPath);
        if (!targetFolder) {
            debuglog::WriteError(
                "[binder] bind move rejected index=%d source=%.*s reason=folder_not_found path=%s",
                hotkeyIndex,
                static_cast<int>(source.size()),
                source.data(),
                folderPathText.c_str());
            return;
        }
    }

    (void)MoveBindToExplorerDirectory(hotkeyIndex, targetFolder, std::nullopt, source);
}

std::string BinderModule::Impl::NextFolderNameForParent(FolderNode* parent) const {
    const auto& siblings = parent ? parent->children : ActiveFolders();
    const std::string baseName = UiSettings::Instance().Text(UiText::BinderNewFolder);
    std::string name = baseName;
    for (int suffix = 2; !FolderNameUnique(siblings, name); ++suffix) {
        name = baseName + " " + std::to_string(suffix);
    }
    return name;
}

void BinderModule::Impl::BeginInlineCreateFolder(FolderNode* parent) {
    bindSearch.clear();
    twoPaneFolderSearch.clear();
    if (ExpandFolderBranch(parent)) {
        QueueFolderOpenStateSave();
    }
    folderInlineEdit = {};
    folderInlineEdit.mode = FolderInlineEditMode::Create;
    folderInlineEdit.parent = parent;
    folderInlineEdit.name = NextFolderNameForParent(parent);
    folderInlineEdit.focusPending = true;
    ClearExplorerSelection();
}

void BinderModule::Impl::BeginInlineRenameFolder(FolderNode* folder) {
    if (!folder) {
        return;
    }

    bindSearch.clear();
    twoPaneFolderSearch.clear();
    if (ExpandFolderBranch(folder->parent)) {
        QueueFolderOpenStateSave();
    }
    folderInlineEdit = {};
    folderInlineEdit.mode = FolderInlineEditMode::Rename;
    folderInlineEdit.target = folder;
    folderInlineEdit.parent = folder->parent;
    folderInlineEdit.name = folder->name;
    folderInlineEdit.focusPending = true;
    SelectExplorerFolder(folder);
}

void BinderModule::Impl::CancelInlineFolderEdit() {
    folderInlineEdit = {};
}

bool BinderModule::Impl::IsInlineRenamingFolder(const FolderNode* folder) const {
    return folderInlineEdit.mode == FolderInlineEditMode::Rename && folderInlineEdit.target == folder;
}

bool BinderModule::Impl::CommitInlineFolderEdit() {
    const std::string name = SanitizeFolderName(folderInlineEdit.name);
    if (name.empty()) {
        Notify(
            NotificationGroup::Validation,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::ValidationFolderNameRequired),
            2200.0);
        folderInlineEdit.focusPending = true;
        return false;
    }

    if (binder_tags::IsReservedFolderName(name)) {
        Notify(
            NotificationGroup::Validation,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::ValidationFolderNameReserved),
            2600.0);
        folderInlineEdit.focusPending = true;
        return false;
    }

    if (folderInlineEdit.mode == FolderInlineEditMode::Rename) {
        FolderNode* target = folderInlineEdit.target;
        if (!target) {
            CancelInlineFolderEdit();
            return false;
        }

        auto& siblings = target->parent ? target->parent->children : ActiveFolders();
        if (!FolderNameUnique(siblings, name, target)) {
            Notify(
                NotificationGroup::Validation,
                NotificationSeverity::Error,
                UiSettings::Instance().Text(UiText::ValidationFolderNameUnique),
                2200.0);
            folderInlineEdit.focusPending = true;
            return false;
        }

        if (target->name != name) {
            const std::vector<std::string> oldPath = BuildFolderPath(target);
            const std::string oldName = target->name;
            target->name = name;
            const std::vector<std::string> newPath = BuildFolderPath(target);
            RemapHotkeysFolderPrefix(oldPath, newPath);
            auto& order = ItemsForFolder(target->parent);
            for (ExplorerItem& item : order) {
                if (item.kind == ExplorerItemKind::Folder && item.key == oldName) {
                    item.key = name;
                    break;
                }
            }
        }

        SelectExplorerFolder(target);
        CancelInlineFolderEdit();
        SaveConfig();
        return true;
    }

    if (folderInlineEdit.mode == FolderInlineEditMode::Create) {
        FolderNode* parent = folderInlineEdit.parent;
        if (FolderDepth(parent) >= kMaxBinderFolderDepth) {
            Notify(NotificationGroup::Validation, NotificationSeverity::Error,
                UiSettings::Instance().Text(UiText::ValidationFolderDepth), 2200.0);
            return false;
        }
        auto& siblings = parent ? parent->children : ActiveFolders();
        if (!FolderNameUnique(siblings, name)) {
            Notify(
                NotificationGroup::Validation,
                NotificationSeverity::Error,
                UiSettings::Instance().Text(UiText::ValidationFolderNameUnique),
                2200.0);
            folderInlineEdit.focusPending = true;
            return false;
        }

        auto folder = std::make_unique<FolderNode>();
        folder->id = nextFolderId++;
        folder->name = name;
        folder->conditions.assign(static_cast<std::size_t>(ConditionId::Count), false);
        folder->parent = parent;
        FolderNode* created = folder.get();
        if (parent) {
            parent->children.push_back(std::move(folder));
        } else {
            ActiveFolders().push_back(std::move(folder));
        }
        AppendExplorerItemIfMissing(parent, ExplorerItem{ ExplorerItemKind::Folder, created->name });

        currentFolder = parent;
        SelectExplorerFolder(created, true);
        CancelInlineFolderEdit();
        SaveConfig();
        return true;
    }

    CancelInlineFolderEdit();
    return false;
}

bool BinderModule::Impl::CanDeleteFolder(const FolderNode* folder) const {
    if (!folder) {
        return false;
    }
    return true;
}

void BinderModule::Impl::DuplicateHotkeyAt(int index) {
    if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
        return;
    }

    HotkeyEntry duplicated = hotkeys[static_cast<std::size_t>(index)];
    duplicated.comboActive = false;
    duplicated.awaitingInput = false;
    duplicated.waitingTextConfirmation = false;
    duplicated.lastRepeatPressed.clear();
    duplicated.pendingConfirmationKey = kDefaultConfirmKey;
    duplicated.pendingConfirmationCancelKey = kDefaultCancelKey;
    duplicated.pendingTriggerText.clear();
    duplicated.pendingTriggerSource.clear();
    duplicated.pendingTriggerCaptures = {};
    duplicated.lastActivatedAtMs = 0.0;
    duplicated.debounceUntilMs = 0.0;
    duplicated.textConfirmationDeadlineMs = 0.0;
    duplicated.runtimeId = AllocateHotkeyRuntimeId();
    duplicated.orderId = AllocateHotkeyOrderId();

    hotkeys.insert(hotkeys.begin() + static_cast<std::ptrdiff_t>(index + 1), std::move(duplicated));
    RefreshNumbers();
    const int duplicateIndex = index + 1;
    HotkeyEntry& duplicate = hotkeys[static_cast<std::size_t>(duplicateIndex)];
    BinderCategory* category = FindCategoryById(duplicate.categoryId);
    if (!category) {
        category = &ActiveCategory();
        duplicate.categoryId = category->id;
    }
    FolderNode* folder = duplicate.folderPath.empty() ? nullptr : FindFolderByPath(category->folders, duplicate.folderPath);
    if (category->id != ActiveCategory().id) {
        SelectCategory(category->id);
    }
    SelectExplorerBind(duplicateIndex, true);
    auto& items = ItemsForFolder(folder);
    int insertIndex = static_cast<int>(items.size());
    const std::string originalOrderId = hotkeys[static_cast<std::size_t>(index)].orderId;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind == ExplorerItemKind::Bind && items[i].key == originalOrderId) {
            insertIndex = static_cast<int>(i + 1);
            break;
        }
    }
    InsertExplorerItem(
        folder,
        ExplorerItem{ ExplorerItemKind::Bind, duplicate.orderId },
        insertIndex);
    SaveConfig();
}

bool BinderModule::Impl::IsValidFolderDropTarget(const FolderListPos& from, const FolderListPos& dest, bool* noop) {
    if (noop) {
        *noop = false;
    }

    if (!dest.list) {
        return false;
    }

    FolderNode* node = (*from.list)[static_cast<std::size_t>(from.index)].get();
    if (!node || IsUnderOrEqual(node, dest.listParent)
        || (from.list != dest.list && (!FolderNameUnique(*dest.list, node->name, nullptr)
            || !CanReparentFolder(*node, dest.listParent)))) {
        return false;
    }

    if (from.list == dest.list && (dest.index == from.index || dest.index == from.index + 1)) {
        if (noop) {
            *noop = true;
        }
        return true;
    }
    return true;
}

void BinderModule::Impl::ApplyFolderMoveUndo() {
    if (!folderMoveUndo_) {
        return;
    }
    const FolderMoveUndo undo = *folderMoveUndo_;
    folderMoveUndo_.reset();
    FolderNode* folder = FindFolderByIdR(ActiveFolders(), undo.nodeId);
    FolderNode* parent = undo.oldListParentId < 0
        ? nullptr
        : FindFolderByIdR(ActiveFolders(), undo.oldListParentId);
    if (!folder || (undo.oldListParentId >= 0 && !parent)) {
        Notify(
            NotificationGroup::Validation,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::ToastFolderMoveInvalid),
            2000.0);
        return;
    }

    int insertIndex = undo.oldOrderIndex;
    if (folder->parent == parent) {
        const auto& items = ItemsForFolder(parent);
        const int currentIndex = FindExplorerItemIndex(items, ExplorerItemKind::Folder, folder->name);
        if (currentIndex >= 0 && currentIndex < insertIndex) {
            ++insertIndex;
        }
    }
    MoveFolderToExplorerDirectory(undo.nodeId, parent, insertIndex, "explorer_undo", false);
}
