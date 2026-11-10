#include "binder_module_impl.h"
#include "binder_editor_message_edit.h"

#include <cctype>
#include <iterator>

namespace {
bool EditableMessagesEqual(const std::vector<HotkeyMessage>& left, const std::vector<HotkeyMessage>& right) {
    return left.size() == right.size()
        && std::equal(left.begin(), left.end(), right.begin(), [](const HotkeyMessage& a, const HotkeyMessage& b) {
               return a.text == b.text && a.intervalMs == b.intervalMs && a.method == b.method;
           });
}

bool EditableButtonsEqual(const std::vector<InputButton>& left, const std::vector<InputButton>& right) {
    return left.size() == right.size()
        && std::equal(left.begin(), left.end(), right.begin(), [](const InputButton& a, const InputButton& b) {
               return a.label == b.label && a.text == b.text && a.hint == b.hint && a.when == b.when;
           });
}

bool EditableInputsEqual(const std::vector<HotkeyInput>& left, const std::vector<HotkeyInput>& right) {
    return left.size() == right.size()
        && std::equal(left.begin(), left.end(), right.begin(), [](const HotkeyInput& a, const HotkeyInput& b) {
               return a.key == b.key
                   && a.label == b.label
                   && a.hint == b.hint
                   && a.mode == b.mode
                   && EditableButtonsEqual(a.buttons, b.buttons)
                   && a.multiSelect == b.multiSelect
                   && a.multiSeparator == b.multiSeparator
                   && a.cascadeParentKey == b.cascadeParentKey;
           });
}

bool EditorExecutionMatches(const HotkeyEntry& draft, const HotkeyEntry& current) {
    return EditableMessagesEqual(draft.messages, current.messages)
        && EditableInputsEqual(draft.inputs, current.inputs)
        && draft.textTrigger.text == current.textTrigger.text
        && draft.textTrigger.enabled == current.textTrigger.enabled
        && draft.textTrigger.pattern == current.textTrigger.pattern
        && draft.textConfirmation.enabled == current.textConfirmation.enabled
        && draft.textConfirmation.key == current.textConfirmation.key
        && draft.textConfirmation.cancelKey == current.textConfirmation.cancelKey
        && draft.textConfirmation.waitForResolution == current.textConfirmation.waitForResolution
        && draft.commandConfirmation.enabled == current.commandConfirmation.enabled
        && draft.commandConfirmation.waitForResolution == current.commandConfirmation.waitForResolution
        && draft.command == current.command
        && draft.commandEnabled == current.commandEnabled;
}

std::string_view TrimEditorView(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
        value.remove_prefix(1);
    }
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) {
        value.remove_suffix(1);
    }
    return value;
}

UINT NormalizedEditorKey(UINT key, UINT fallback) {
    return ::hotkeys::IsHotkeyKey(key) ? ::hotkeys::NormalizeKey(key) : fallback;
}

bool EditorDraftMatchesBaseline(const HotkeyEntry& draft, const HotkeyEntry& baseline) {
    const std::string_view command = TrimEditorView(draft.command);
    const std::string_view trigger = TrimEditorView(draft.textTrigger.text);
    const bool hasCommand = !command.empty();
    const bool hasTrigger = !trigger.empty();

    return draft.label == baseline.label
        && draft.iconId == baseline.iconId
        && draft.keys == baseline.keys
        && draft.hotkeyMode == baseline.hotkeyMode
        && EditableMessagesEqual(draft.messages, baseline.messages)
        && EditableInputsEqual(draft.inputs, baseline.inputs)
        && draft.conditions == baseline.conditions
        && trigger == baseline.textTrigger.text
        && hasTrigger == baseline.textTrigger.enabled
        && (hasTrigger ? draft.textTrigger.pattern : false) == baseline.textTrigger.pattern
        && (hasTrigger ? draft.textConfirmation.enabled : false) == baseline.textConfirmation.enabled
        && NormalizedEditorKey(draft.textConfirmation.key, kDefaultConfirmKey) == baseline.textConfirmation.key
        && NormalizedEditorKey(draft.textConfirmation.cancelKey, kDefaultCancelKey) == baseline.textConfirmation.cancelKey
        && draft.textConfirmation.waitForResolution == baseline.textConfirmation.waitForResolution
        && (hasCommand ? draft.commandConfirmation.enabled : false) == baseline.commandConfirmation.enabled
        && draft.commandConfirmation.waitForResolution == baseline.commandConfirmation.waitForResolution
        && draft.repeatMode == baseline.repeatMode
        && std::max(draft.repeatIntervalMs, 0) == baseline.repeatIntervalMs
        && draft.enabled == baseline.enabled
        && draft.quickMenu == baseline.quickMenu
        && command == baseline.command
        && hasCommand == baseline.commandEnabled
        && draft.categoryId == baseline.categoryId
        && draft.folderPath == baseline.folderPath
        && draft.orderId == baseline.orderId;
}

std::string NextEditorInputKey(const std::vector<HotkeyInput>& inputs) {
    std::set<std::string> usedKeys;
    for (const HotkeyInput& input : inputs) {
        usedKeys.insert(NormalizeInputKey(input.key));
    }
    for (std::size_t number = inputs.size() + 1;; ++number) {
        std::string key = "FIELD_" + std::to_string(number);
        if (!usedKeys.contains(key)) {
            return key;
        }
    }
}

void ClearEditorVariableInsertTarget(binder_editor::State& editor) {
    editor.variablesInsertTarget = binder_editor::State::VariableInsertTarget::None;
    editor.variablesInsertMessageIndex = -1;
    editor.variablesInsertCursorByte = -1;
    editor.variablesInsertSelectionStartByte = -1;
    editor.variablesInsertSelectionEndByte = -1;
}

void SetNextResponsiveEditorPopupSize(const ImVec2& preferredSize, const ImVec2& minimumSize) {
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    const ImVec2 margin = ScaleUi(24.0f, 24.0f);
    const ImVec2 maximumSize(
        std::max(1.0f, displaySize.x - margin.x),
        std::max(1.0f, displaySize.y - margin.y));
    const ImVec2 clampedMinimum(
        std::min(minimumSize.x, maximumSize.x),
        std::min(minimumSize.y, maximumSize.y));
    ImGui::SetNextWindowSizeConstraints(clampedMinimum, maximumSize);
    ImGui::SetNextWindowSize(
        ImVec2(std::min(preferredSize.x, maximumSize.x), std::min(preferredSize.y, maximumSize.y)),
        ImGuiCond_Appearing);
}

struct ParameterToolbarLayout {
    bool wrapAfterLeadingAction = false;
    float selectorWidth = 1.0f;
};

constexpr ParameterToolbarLayout CalculateParameterToolbarLayout(
    const float availableWidth,
    const float leadingActionWidth,
    const float selectorMinimumWidth,
    const float selectorMaximumWidth,
    const float trailingActionsWidth,
    const float spacing) {
    const float singleLineRemainder = std::max(1.0f, availableWidth - leadingActionWidth - spacing);
    const bool wrap = singleLineRemainder < selectorMinimumWidth + spacing + trailingActionsWidth;
    const float rowWidth = wrap ? std::max(1.0f, availableWidth) : singleLineRemainder;
    const float selectorMaximumForRow = std::max(1.0f, rowWidth - trailingActionsWidth - spacing);
    const float preferredSelectorWidth =
        std::clamp(rowWidth * 0.45f, selectorMinimumWidth, selectorMaximumWidth);
    return { wrap, std::min(preferredSelectorWidth, selectorMaximumForRow) };
}

static_assert(!CalculateParameterToolbarLayout(840.0f, 100.0f, 210.0f, 440.0f, 112.0f, 8.0f).wrapAfterLeadingAction);
static_assert(CalculateParameterToolbarLayout(430.0f, 120.0f, 210.0f, 440.0f, 112.0f, 8.0f).wrapAfterLeadingAction);
static_assert(CalculateParameterToolbarLayout(240.0f, 120.0f, 210.0f, 440.0f, 112.0f, 8.0f).selectorWidth <= 120.0f);

float MeasureEditorButtonWidth(const char* label) {
    const ImGuiStyle& style = ImGui::GetStyle();
    return std::ceil(ImGui::CalcTextSize(label ? label : "").x + style.FramePadding.x * 2.0f);
}

void TextDisabledWrapped(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text ? text : "");
    ImGui::PopStyleColor();
}
} // namespace

void BinderModule::Impl::StartEditing(int index, bool isNew) {
    editor = {};
    editor.sampRakHooks = sampRakHooks;
    editor.active = true;
    editor.isNew = isNew;
    editor.hotkeyIndex = index;
    editor.selectedInputIndex = -1;
    editor.selectedInputButtonIndex = -1;
    editor.draft = (isNew || index < 0 || index >= static_cast<int>(hotkeys.size())) ? MakeDefaultHotkey() : hotkeys[index];
    editor.draft.comboActive = false;
    editor.draft.awaitingInput = false;
    editor.draft.waitingTextConfirmation = false;
    editor.draft.textConfirmationDeadlineMs = 0.0;
    editor.draft.lastRepeatPressed.clear();
    editor.draft.pendingConfirmationKey = kDefaultConfirmKey;
    editor.draft.pendingConfirmationCancelKey = kDefaultCancelKey;
    editor.draft.pendingTriggerText.clear();
    editor.draft.pendingTriggerSource.clear();
    editor.draft.pendingTriggerCaptures = {};
    editor.draft.lastActivatedAtMs = 0.0;
    editor.draft.debounceUntilMs = 0.0;
    editor.draft.textTrigger.InvalidateRuntimeCache();

    if (editor.isNew) {
        editor.draft.folderPath = CurrentFolderPath();
        editor.draft.label.clear();
    }

    binder_editor::NormalizeDraftForOpen(editor);
    editor.draft = binder_editor::BuildComparableDraft(editor);

    editor.inputButtonsBulkDrafts.reserve(editor.draft.inputs.size());
    for (const HotkeyInput& input : editor.draft.inputs) {
        editor.inputButtonsBulkDrafts.push_back(SerializeButtonsText(input.buttons));
    }

    if (!editor.draft.inputs.empty()) {
        editor.selectedInputIndex = 0;
        editor.selectedButtonsText = editor.inputButtonsBulkDrafts[0];
        editor.selectedInputButtonIndex = editor.draft.inputs[0].buttons.empty() ? -1 : 0;
    }

    if (!editor.draft.messages.empty()) {
        editor.bulkMethod = editor.draft.messages.front().method;
        editor.bulkIntervalMs = std::max(editor.draft.messages.front().intervalMs, 0);
    }

    editor.activeTab = binder_editor::State::Tab::Scenario;
    editor.tabSelectionPending = true;
    editor.baseline = editor.draft;
    editor.focusNamePending = true;
    editor.pendingAction = binder_editor::State::PendingAction::None;
    editor.pendingTargetIndex = -1;
    if (index >= 0) {
        SelectExplorerBind(index);
    } else {
        ClearExplorerSelection();
    }
}

std::vector<HotkeyMessage> BinderModule::Impl::ParseEditorMultiMessages(const std::vector<HotkeyMessage>& reference) const {
    std::vector<std::string> lines;
    std::istringstream stream(NormalizeLineEndings(editor.multiText));
    std::string line;
    while (std::getline(stream, line)) {
        if (binder_editor::message_edit::IsBlankLine(line)) {
            continue;
        }
        lines.push_back(std::move(line));
    }

    const bool allReferenceEmpty = !reference.empty() && std::all_of(reference.begin(), reference.end(), [](const HotkeyMessage& item) {
        return Trim(item.text).empty();
    });
    if (lines.empty() && allReferenceEmpty) {
        return reference;
    }
    return binder_editor::message_edit::ReconcileMessages(
        lines,
        reference,
        editor.bulkIntervalMs,
        editor.bulkMethod);
}

void BinderModule::Impl::SyncEditorMessagesToMulti() {
    std::ostringstream stream;
    for (std::size_t i = 0; i < editor.draft.messages.size(); ++i) {
        if (i != 0) {
            stream << '\n';
        }
        stream << editor.draft.messages[i].text;
    }
    editor.multiText = stream.str();
    if (!editor.draft.messages.empty()) {
        editor.bulkMethod = editor.draft.messages.front().method;
        editor.bulkIntervalMs = std::max(editor.draft.messages.front().intervalMs, 0);
    }
}

void BinderModule::Impl::ApplyEditorMultiToDraft() {
    editor.draft.messages = ParseEditorMultiMessages(editor.multiReference);
    ClearEditorVariableInsertTarget(editor);
    editor.scenarioMessageFocusIndex = -1;
    editor.scenarioMessageFocusCaretByte = -1;
}

HotkeyEntry BinderModule::Impl::BuildEditorComparableDraft() const {
    return binder_editor::BuildComparableDraft(editor);
}

bool BinderModule::Impl::EditorHasUnsavedChanges() const {
    if (!editor.active) {
        return false;
    }

    return !EditorDraftMatchesBaseline(editor.draft, editor.baseline);
}

std::pair<int, int> BinderModule::Impl::EditorNeighborIndices() const {
    if (editor.hotkeyIndex < 0 || editor.hotkeyIndex >= static_cast<int>(hotkeys.size())) {
        return { -1, -1 };
    }

    const HotkeyEntry& current = hotkeys[static_cast<std::size_t>(editor.hotkeyIndex)];
    const BinderCategory* category = FindCategoryById(current.categoryId);
    if (!category) {
        return { -1, -1 };
    }

    FolderNode* folder = current.folderPath.empty() ? nullptr : FindFolderByPath(category->folders, current.folderPath);
    if (!current.folderPath.empty() && !folder) {
        return { -1, -1 };
    }

    const std::vector<ExplorerItem>& items = folder ? folder->items : category->rootItems;
    int previous = -1;
    int next = -1;
    bool currentFound = false;
    for (const ExplorerItem& item : items) {
        if (item.kind != ExplorerItemKind::Bind) {
            continue;
        }

        const int index = FindHotkeyIndexByOrderId(item.key);
        if (index < 0 || index >= static_cast<int>(hotkeys.size())) {
            continue;
        }

        const HotkeyEntry& candidate = hotkeys[static_cast<std::size_t>(index)];
        if (candidate.categoryId != current.categoryId || candidate.folderPath != current.folderPath) {
            continue;
        }

        if (index == editor.hotkeyIndex) {
            currentFound = true;
        } else if (!currentFound) {
            previous = index;
        } else {
            next = index;
            break;
        }
    }
    return currentFound ? std::pair<int, int>{ previous, next } : std::pair<int, int>{ -1, -1 };
}

void BinderModule::Impl::RequestEditorAction(binder_editor::State::PendingAction action, int targetIndex) {
    if (!editor.active) {
        return;
    }

    if (action == binder_editor::State::PendingAction::Navigate
        && (targetIndex < 0 || targetIndex >= static_cast<int>(hotkeys.size()))) {
        return;
    }

    editor.pendingAction = action;
    editor.pendingTargetIndex = targetIndex;
    if (EditorHasUnsavedChanges()) {
        editor.discardPopupPending = true;
        return;
    }

    ExecuteEditorPendingAction();
}

void BinderModule::Impl::ExecuteEditorPendingAction() {
    const binder_editor::State::PendingAction action = editor.pendingAction;
    const int targetIndex = editor.pendingTargetIndex;

    editor.pendingAction = binder_editor::State::PendingAction::None;
    editor.pendingTargetIndex = -1;
    editor.discardPopupPending = false;

    if (capturePopupInEditor) {
        capture.Stop();
        hotkeys::ResetCapturePopupState(capturePopupState);
        captureTarget = CaptureTarget::None;
        captureHotkeyIndex = -1;
        capturePopupInEditor = false;
    }

    switch (action) {
    case binder_editor::State::PendingAction::Close:
        editor = {};
        return;
    case binder_editor::State::PendingAction::Navigate:
        if (targetIndex >= 0 && targetIndex < static_cast<int>(hotkeys.size())) {
            StartEditing(targetIndex, false);
        }
        return;
    case binder_editor::State::PendingAction::None:
        return;
    }
}

bool BinderModule::Impl::ValidateEditor(std::vector<std::string>& errors) {
    UiSettings& ui = UiSettings::Instance();
    HotkeyEntry current = BuildEditorComparableDraft();
    binder_editor::NormalizeDraftForSave(current);
    const std::string triggerText = Trim(current.textTrigger.text);
    if (!HasRequiredFirstMessage(current)) {
        errors.push_back(ui.Text(UiText::ValidationFirstMessageRequired));
    }

    const BinderCategory* editorCategory = FindCategoryById(current.categoryId);
    if (!editorCategory) {
        editorCategory = &ActiveCategory();
    }
    if (!current.folderPath.empty() && !FindFolderByPath(editorCategory->folders, current.folderPath)) {
        errors.push_back(ui.Text(UiText::ValidationExistingFolderRequired));
    }

    if (current.repeatMode && current.repeatIntervalMs < kMinMessageIntervalMs) {
        errors.push_back(ui.Text(UiText::ValidationRepeatInterval));
    }

    if ((current.textConfirmation.enabled || current.commandConfirmation.enabled)
        && current.textConfirmation.key == current.textConfirmation.cancelKey) {
        errors.push_back(ui.Text(UiText::ValidationConfirmCancelKeysDifferent));
    }

    if (current.enabled && !current.keys.empty()) {
        if (std::string description; DescribeConflictWithMenuToggleHotkey(current.keys, current.hotkeyMode, description)) {
            errors.push_back(ui.Format(UiText::HotkeyConflictFormat, description.c_str()));
        }
    }

    std::set<std::string> inputKeys;
    for (const HotkeyInput& input : current.inputs) {
        const std::string key = NormalizeInputKey(input.key);
        if (key.empty()) {
            errors.push_back(ui.Text(UiText::ValidationInputKeyRequired));
            continue;
        }
        if (!inputKeys.insert(key).second) {
            errors.push_back(ui.Text(UiText::ValidationInputKeyUnique));
        }
        if (InputModeUsesButtons(input.mode)) {
            if (input.buttons.empty()) {
                errors.push_back(ui.Text(UiText::ValidationButtonsRequired));
                continue;
            }

            const bool hasValueText = std::any_of(input.buttons.begin(), input.buttons.end(), [](const InputButton& button) {
                return !Trim(button.text).empty();
            });
            if (!hasValueText) {
                errors.push_back(ui.Text(UiText::ValidationButtonsTextRequired));
            }
        }
    }

    if (current.textTrigger.enabled && current.textTrigger.pattern && !triggerText.empty()) {
        text_pattern::CompileResult compiled = text_pattern::Compile(triggerText, false);
        if (!compiled.program) {
            errors.push_back(ui.Format(
                UiText::ValidationInvalidRegex,
                text_pattern_ui::FormatCompilePosition(triggerText, compiled.errorOffset).c_str()));
        }
    }

    return errors.empty();
}

void BinderModule::Impl::SaveEditor() {
    const bool replacingExisting =
        !editor.isNew && editor.hotkeyIndex >= 0 && editor.hotkeyIndex < static_cast<int>(hotkeys.size());
    HotkeyEntry saved = BuildEditorComparableDraft();
    saved.label = Trim(saved.label);
    saved.keys = ::hotkeys::NormalizeCombo(saved.keys, saved.hotkeyMode);
    saved.command = Trim(saved.command);
    saved.textTrigger.text = Trim(saved.textTrigger.text);
    binder_editor::NormalizeDraftForSave(saved);
    saved.textTrigger.InvalidateRuntimeCache();
    saved.conditions.resize(static_cast<std::size_t>(ConditionId::Count), false);
    saved.conditionsCombine = ConditionCombineMode::RequireAny;
    saved.comboActive = false;
    saved.awaitingInput = false;
    saved.waitingTextConfirmation = false;
    saved.textConfirmationDeadlineMs = 0.0;
    saved.lastRepeatPressed.clear();
    saved.pendingConfirmationKey = kDefaultConfirmKey;
    saved.pendingConfirmationCancelKey = kDefaultCancelKey;
    saved.pendingTriggerText.clear();
    saved.pendingTriggerSource.clear();
    saved.pendingTriggerCaptures = {};
    saved.lastActivatedAtMs = 0.0;
    saved.debounceUntilMs = 0.0;
    BinderCategory* category = FindCategoryById(saved.categoryId);
    if (!category) {
        category = &ActiveCategory();
        saved.categoryId = category->id;
    }
    FolderNode* folder = saved.folderPath.empty() ? nullptr : FindFolderByPath(category->folders, saved.folderPath);
    if (!folder) {
        saved.folderPath.clear();
    }

    const int savedIndex = replacingExisting ? editor.hotkeyIndex : static_cast<int>(hotkeys.size());
    if (replacingExisting) {
        saved.orderId = hotkeys[static_cast<std::size_t>(savedIndex)].orderId;
    }
    if (saved.orderId.empty()) {
        saved.orderId = AllocateHotkeyOrderId();
    }
    if (replacingExisting) {
        const std::size_t index = static_cast<std::size_t>(savedIndex);
        HotkeyEntry& existing = hotkeys[index];
        saved.runtimeId = existing.runtimeId;
        if (saved.enabled == editor.baseline.enabled) {
            saved.enabled = existing.enabled;
        }
        if (saved.quickMenu == editor.baseline.quickMenu) {
            saved.quickMenu = existing.quickMenu;
        }
        saved.lastActivatedAtMs = existing.lastActivatedAtMs;
        saved.debounceUntilMs = existing.debounceUntilMs;
        if (saved.keys == existing.keys && saved.hotkeyMode == existing.hotkeyMode
            && saved.repeatMode == existing.repeatMode) {
            saved.comboActive = existing.comboActive;
            saved.lastRepeatPressed = std::move(existing.lastRepeatPressed);
        }

        if (EditorExecutionMatches(saved, existing)) {
            saved.textTrigger = std::move(existing.textTrigger);
            saved.awaitingInput = existing.awaitingInput;
            saved.waitingTextConfirmation = existing.waitingTextConfirmation;
            saved.textConfirmationDeadlineMs = existing.textConfirmationDeadlineMs;
            saved.pendingConfirmationKey = existing.pendingConfirmationKey;
            saved.pendingConfirmationCancelKey = existing.pendingConfirmationCancelKey;
            saved.pendingTriggerText = std::move(existing.pendingTriggerText);
            saved.pendingTriggerSource = std::move(existing.pendingTriggerSource);
            saved.pendingTriggerCaptures = std::move(existing.pendingTriggerCaptures);
        } else if (StopHotkey(savedIndex)) {
            debuglog::WriteInfo("[binder] stopped active bind after editing runtime_id=%llu",
                static_cast<unsigned long long>(saved.runtimeId));
        }

        if (existing.categoryId != saved.categoryId || existing.folderPath != saved.folderPath) {
            RemoveBindFromExplorerOrders(existing.orderId);
        }
        hotkeys[index] = std::move(saved);
    } else {
        hotkeys.push_back(std::move(saved));
    }

    RefreshNumbers();
    if (category->id != ActiveCategory().id) {
        SelectCategory(category->id);
    }
    AppendExplorerItemIfMissing(folder, ExplorerItem{
        ExplorerItemKind::Bind, hotkeys[static_cast<std::size_t>(savedIndex)].orderId });
    currentFolder = folder;
    SelectExplorerBind(savedIndex, true);
    SaveConfig();
    editor = {};
}

bool BinderModule::Impl::CopyTextToClipboard(std::string_view text, bool showSuccessToast) {
    if (!SetClipboardUtf8Text(text)) {
        Notify(
            NotificationGroup::BinderErrors,
            NotificationSeverity::Error,
            UiSettings::Instance().Text(UiText::ToastClipboardFailed),
            2500.0);
        return false;
    }

    if (showSuccessToast) {
        Notify(
            NotificationGroup::ClipboardSuccess,
            NotificationSeverity::Success,
            UiSettings::Instance().Text(UiText::ToastClipboardCopied),
            1400.0);
    }
    return true;
}

std::vector<variables_picker::Entry> BinderModule::Impl::BuildEditorVariablePickerEntries() const {
    UiSettings& ui = UiSettings::Instance();
    std::vector<variables_picker::Entry> pickerEntries;
    if (tagsModule) {
        pickerEntries.reserve(tagsModule->CatalogEntries().size() + tagsModule->CustomVariables().size() + editor.draft.inputs.size());
    }

    for (std::size_t i = 0; i < editor.draft.inputs.size(); ++i) {
        const HotkeyInput& input = editor.draft.inputs[i];
        const std::string normalizedKey = NormalizeInputKey(input.key);
        const std::string indexToken = "{{" + std::to_string(i + 1) + "}}";
        const std::string primaryToken = normalizedKey.empty() ? indexToken : "{{" + normalizedKey + "}}";
        const std::string label = input.label.empty() ? std::string(ui.Text(UiText::UnnamedField)) : input.label;

        variables_picker::Entry entry;
        entry.kind = variables_picker::EntryKind::Parameter;
        entry.category = variables_picker::Category::Parameters;
        entry.id = variables_picker::MakeEntryId(variables_picker::EntryKind::Parameter, primaryToken);
        entry.name = normalizedKey.empty() ? std::to_string(i + 1) : normalizedKey;
        entry.token = primaryToken;
        entry.example = !normalizedKey.empty() && primaryToken != indexToken ? indexToken : primaryToken;
        entry.description = input.hint.empty()
            ? ui.Format(UiText::InputFieldPlaceholderFormat, entry.name.c_str())
            : label + "\n" + input.hint;
        pickerEntries.push_back(std::move(entry));
    }

    if (!tagsModule) {
        return pickerEntries;
    }

    for (const auto& entry : tagsModule->CatalogEntries()) {
        const variables_picker::EntryKind kind = entry.kind == TagsModule::TagKind::Function
            ? variables_picker::EntryKind::Function
            : variables_picker::EntryKind::Simple;
        variables_picker::Entry pickerEntry;
        pickerEntry.kind = kind;
        pickerEntry.category = TagsModule::ToPickerCategory(entry.category);
        pickerEntry.id = variables_picker::MakeEntryId(kind, entry.token);
        pickerEntry.name = entry.name;
        pickerEntry.token = entry.token;
        pickerEntry.example = entry.example;
        pickerEntry.descriptionText = entry.descriptionText;
        pickerEntry.description = entry.description;
        pickerEntry.action = entry.action;
        pickerEntries.push_back(std::move(pickerEntry));
    }

    for (const auto& [name, value] : tagsModule->CustomVariables()) {
        variables_picker::Entry entry;
        entry.kind = variables_picker::EntryKind::Custom;
        entry.category = variables_picker::Category::Custom;
        entry.id = variables_picker::MakeEntryId(variables_picker::EntryKind::Custom, name);
        entry.name = name;
        entry.token = "{" + name + "}";
        entry.example = entry.token;
        entry.value = value;
        entry.description = value;
        pickerEntries.push_back(std::move(entry));
    }

    return pickerEntries;
}

void BinderModule::Impl::RememberEditorVariableInsertTarget(
    binder_editor::State::VariableInsertTarget target,
    int messageIndex,
    int cursorByte,
    int selectionStartByte,
    int selectionEndByte) {
    editor.variablesInsertTarget = target;
    editor.variablesInsertMessageIndex = messageIndex;
    editor.variablesInsertCursorByte = cursorByte;
    editor.variablesInsertSelectionStartByte = selectionStartByte;
    editor.variablesInsertSelectionEndByte = selectionEndByte;
}

bool BinderModule::Impl::InsertTextIntoEditorVariableTarget(std::string_view text) {
    const auto replaceSelection = [&](std::string& value) {
        const int fallbackCursor = editor.variablesInsertCursorByte < 0
            ? static_cast<int>(value.size())
            : std::clamp(editor.variablesInsertCursorByte, 0, static_cast<int>(value.size()));
        const bool hasSelection = editor.variablesInsertSelectionStartByte >= 0
            && editor.variablesInsertSelectionEndByte >= 0;
        const int selectionStart = hasSelection
            ? std::clamp(
                  std::min(editor.variablesInsertSelectionStartByte, editor.variablesInsertSelectionEndByte),
                  0,
                  static_cast<int>(value.size()))
            : fallbackCursor;
        const int selectionEnd = hasSelection
            ? std::clamp(
                  std::max(editor.variablesInsertSelectionStartByte, editor.variablesInsertSelectionEndByte),
                  selectionStart,
                  static_cast<int>(value.size()))
            : fallbackCursor;

        value.replace(
            static_cast<std::size_t>(selectionStart),
            static_cast<std::size_t>(selectionEnd - selectionStart),
            text.data(),
            text.size());
        editor.variablesInsertCursorByte = selectionStart + static_cast<int>(text.size());
        editor.variablesInsertSelectionStartByte = editor.variablesInsertCursorByte;
        editor.variablesInsertSelectionEndByte = editor.variablesInsertCursorByte;
    };

    switch (editor.variablesInsertTarget) {
    case binder_editor::State::VariableInsertTarget::ScenarioMessage:
        if (editor.variablesInsertMessageIndex < 0
            || editor.variablesInsertMessageIndex >= static_cast<int>(editor.draft.messages.size())) {
            return false;
        }
        replaceSelection(editor.draft.messages[static_cast<std::size_t>(editor.variablesInsertMessageIndex)].text);
        editor.scenarioMessageFocusIndex = editor.variablesInsertMessageIndex;
        editor.scenarioMessageFocusCaretByte = editor.variablesInsertCursorByte;
        return true;
    case binder_editor::State::VariableInsertTarget::ScenarioAppend:
        replaceSelection(editor.scenarioAppendText);
        return CommitEditorScenarioAppendText();
    case binder_editor::State::VariableInsertTarget::None:
    default:
        return false;
    }
}

bool BinderModule::Impl::CommitEditorScenarioAppendText() {
    std::vector<std::string> lines;
    std::istringstream stream(NormalizeLineEndings(editor.scenarioAppendText));
    std::string line;
    while (std::getline(stream, line)) {
        if (!Trim(line).empty()) {
            lines.push_back(std::move(line));
        }
    }
    if (lines.empty()) {
        return false;
    }

    HotkeyMessage inherited;
    if (!editor.draft.messages.empty()) {
        inherited = editor.draft.messages.back();
    } else {
        inherited.intervalMs = std::max(editor.bulkIntervalMs, 0);
        inherited.method = editor.bulkMethod;
    }

    const bool replacePlaceholder =
        editor.draft.messages.size() == 1 && Trim(editor.draft.messages.front().text).empty();
    int lastAddedIndex = -1;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        HotkeyMessage message;
        message.text = std::move(lines[i]);
        message.intervalMs = std::max(inherited.intervalMs, 0);
        message.method = inherited.method;

        if (replacePlaceholder && i == 0) {
            editor.draft.messages.front() = std::move(message);
            lastAddedIndex = 0;
        } else {
            editor.draft.messages.push_back(std::move(message));
            lastAddedIndex = static_cast<int>(editor.draft.messages.size()) - 1;
        }
    }

    editor.scenarioAppendText.clear();
    editor.scenarioMessageFocusIndex = lastAddedIndex;
    editor.scenarioMessageFocusCaretByte = static_cast<int>(
        editor.draft.messages[static_cast<std::size_t>(lastAddedIndex)].text.size());
    return true;
}

void BinderModule::Impl::HandleEditorVariablePickerRequest(const variables_picker::Request& request) {
    switch (request.type) {
    case variables_picker::RequestType::Copy:
        CopyTextToClipboard(request.text);
        break;
    case variables_picker::RequestType::Insert:
        if (!InsertTextIntoEditorVariableTarget(request.text)) {
            CopyTextToClipboard(request.text);
        }
        break;
    case variables_picker::RequestType::OpenKeyEmulatePicker:
        editor.variablesKeyPickerPopupPending = true;
        break;
    case variables_picker::RequestType::OpenDialogItemPicker:
        if (tagsModule) {
            tagsModule->OpenDialogItemPicker();
        }
        break;
    case variables_picker::RequestType::OpenArizonaDialogItemPicker:
        if (tagsModule) {
            tagsModule->OpenArizonaDialogItemPicker();
        }
        break;
    case variables_picker::RequestType::OpenDialogTextPicker:
        if (tagsModule) {
            tagsModule->OpenSampDialogTextPicker();
        }
        break;
    case variables_picker::RequestType::OpenArizonaDialogTextPicker:
        if (tagsModule) {
            tagsModule->OpenArizonaDialogTextPicker();
        }
        break;
    case variables_picker::RequestType::OpenBindSelectorBuilder:
        if (tagsModule) {
            tagsModule->OpenBindSelectorBuilder(request.name);
        }
        break;
    case variables_picker::RequestType::OpenWaitIfBuilder:
        if (tagsModule) {
            tagsModule->OpenWaitIfBuilder();
        }
        break;
    case variables_picker::RequestType::None:
    case variables_picker::RequestType::SaveCustom:
    case variables_picker::RequestType::DeleteCustom:
    default:
        break;
    }
}

bool BinderModule::Impl::DrawEditorVariableKeyPickerPopup() {
    if (!tagsModule) {
        return false;
    }

    UiSettings& ui = UiSettings::Instance();
    SetNextResponsiveEditorPopupSize(ScaleUi(560.0f, 520.0f), ScaleUi(400.0f, 320.0f));
    if (!ImGui::BeginPopup("##binder_editor_variable_keypicker")) {
        return false;
    }

    bool closeParentPopup = false;
    ImGui::TextUnformatted(ui.Text(UiText::MiscVariablesKeyPickerTitle));
    ImGui::TextWrapped("%s", ui.Text(UiText::MiscVariablesKeyPickerIntro));
    ImGui::Separator();

    InputTextWithHintString(
        "##binder_editor_variable_keypicker_search",
        ui.Text(UiText::MiscVariablesKeyPickerSearchHint),
        editor.variablesKeyPickerSearch,
        ImGuiInputTextFlags_AutoSelectAll,
        96);
    ImGui::Spacing();

    const std::string filter = ToLower(editor.variablesKeyPickerSearch);
    bool hasMatches = false;
    const float keyListHeight = std::max(
        ScaleUi(120.0f),
        std::min(ScaleUi(360.0f), ImGui::GetContentRegionAvail().y - ScaleUi(72.0f)));
    if (ImGui::BeginChild("##binder_editor_variable_keypicker_list", ImVec2(0.0f, keyListHeight), ImGuiChildFlags_Borders)) {
        for (const auto& entry : tagsModule->VirtualKeyPickerEntries()) {
            if (!filter.empty() && entry.search.find(filter) == std::string::npos) {
                continue;
            }

            hasMatches = true;
            if (ImGui::Selectable(entry.label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                const std::string token = TagsModule::MakeKeyEmulateToken(entry.code);
                if (!InsertTextIntoEditorVariableTarget(token)) {
                    CopyTextToClipboard(token);
                }
                editor.variablesKeyPickerSearch.clear();
                closeParentPopup = true;
                ImGui::CloseCurrentPopup();
            }
        }

        if (!hasMatches) {
            ImGui::TextDisabled("%s", ui.Text(UiText::MiscVariablesKeyPickerEmpty));
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    TextDisabledWrapped(ui.Text(UiText::EditorVariablesKeyPickerInsertHint));
    ImGui::Spacing();
    if (ImGui::Button(ui.Text(UiText::Cancel))) {
        editor.variablesKeyPickerSearch.clear();
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
    return closeParentPopup;
}

void BinderModule::Impl::DrawInputEditor() {
    UiSettings& ui = UiSettings::Instance();
    const ImVec2 actionButtonSize = ScaleUi(25.0f, 25.0f);
    const auto drawTextTooltip = [](const char* text) {
        if (text && text[0] != '\0' && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", text);
        }
    };

    auto ensureBulkStateStorage = [&]() {
        if (editor.inputButtonsBulkDrafts.size() < editor.draft.inputs.size()) {
            const std::size_t oldSize = editor.inputButtonsBulkDrafts.size();
            editor.inputButtonsBulkDrafts.resize(editor.draft.inputs.size());
            for (std::size_t i = oldSize; i < editor.draft.inputs.size(); ++i) {
                editor.inputButtonsBulkDrafts[i] = SerializeButtonsText(editor.draft.inputs[i].buttons);
            }
        } else if (editor.inputButtonsBulkDrafts.size() > editor.draft.inputs.size()) {
            editor.inputButtonsBulkDrafts.resize(editor.draft.inputs.size());
        }
    };

    auto selectInput = [&](int index) {
        ensureBulkStateStorage();
        if (index < 0 || index >= static_cast<int>(editor.draft.inputs.size())) {
            editor.selectedInputIndex = -1;
            editor.selectedInputButtonIndex = -1;
            editor.expandedInputHintIndex = -1;
            editor.selectedButtonsText.clear();
            return;
        }

        editor.selectedInputIndex = index;
        editor.expandedInputHintIndex = -1;
        editor.selectedButtonsText = editor.inputButtonsBulkDrafts[static_cast<std::size_t>(index)];
        editor.selectedInputButtonIndex = -1;
    };

    auto clampSelectedInput = [&]() {
        ensureBulkStateStorage();
        if (editor.draft.inputs.empty()) {
            editor.selectedInputIndex = -1;
            editor.selectedInputButtonIndex = -1;
            editor.expandedInputHintIndex = -1;
            editor.selectedButtonsText.clear();
            return;
        }

        if (editor.selectedInputIndex < 0 || editor.selectedInputIndex >= static_cast<int>(editor.draft.inputs.size())) {
            editor.selectedInputIndex = 0;
            editor.selectedButtonsText = editor.inputButtonsBulkDrafts.front();
        }

        const HotkeyInput& input = editor.draft.inputs[static_cast<std::size_t>(editor.selectedInputIndex)];
        if (input.buttons.empty()) {
            editor.selectedInputButtonIndex = -1;
        } else if (editor.selectedInputButtonIndex >= static_cast<int>(input.buttons.size())) {
            editor.selectedInputButtonIndex = -1;
        }
    };

    auto syncSelectedButtonsText = [&](const HotkeyInput& input) {
        ensureBulkStateStorage();
        if (editor.selectedInputIndex >= 0 && editor.selectedInputIndex < static_cast<int>(editor.inputButtonsBulkDrafts.size())) {
            const std::string text = SerializeButtonsText(input.buttons);
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(editor.selectedInputIndex)] = text;
            editor.selectedButtonsText = text;
        } else {
            editor.selectedButtonsText.clear();
        }
        if (input.buttons.empty()) {
            editor.selectedInputButtonIndex = -1;
        } else if (editor.selectedInputButtonIndex >= static_cast<int>(input.buttons.size())) {
            editor.selectedInputButtonIndex = -1;
        }
    };

    auto inputDisplayName = [&](const HotkeyInput& input, int index) {
        const std::string label = Trim(input.label);
        if (!label.empty()) {
            return label;
        }
        return ui.Format(UiText::FieldLabelFormat, index + 1);
    };
    const float parameterToolbarWidth = ImGui::GetContentRegionAvail().x;
    const bool addField = ImGui::Button(ui.Text(UiText::AddField));
    const float addFieldButtonWidth = ImGui::GetItemRectSize().x;
    if (addField) {
        HotkeyInput input;
        input.key = NextEditorInputKey(editor.draft.inputs);
        input.label = ui.Format(UiText::FieldLabelFormat, static_cast<int>(editor.draft.inputs.size() + 1));
        editor.draft.inputs.push_back(std::move(input));
        editor.inputButtonsBulkDrafts.push_back({});
        selectInput(static_cast<int>(editor.draft.inputs.size() - 1));
    }
    if (editor.draft.inputs.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", ui.Text(UiText::InputFieldsEmpty));
        return;
    }

    clampSelectedInput();
    const int currentIndexBeforeActions = editor.selectedInputIndex;
    const std::string currentTitle = inputDisplayName(
        editor.draft.inputs[static_cast<std::size_t>(currentIndexBeforeActions)],
        currentIndexBeforeActions);
    const std::string selectorPreview = ui.Format(
        UiText::ParameterSelectorFormat,
        currentTitle.c_str(),
        currentIndexBeforeActions + 1,
        static_cast<int>(editor.draft.inputs.size()));
    const float actionButtonsWidth = actionButtonSize.x * 4.0f + ImGui::GetStyle().ItemSpacing.x * 3.0f;
    const ParameterToolbarLayout toolbarLayout = CalculateParameterToolbarLayout(
        parameterToolbarWidth,
        addFieldButtonWidth,
        ScaleUi(210.0f),
        ScaleUi(440.0f),
        actionButtonsWidth,
        ImGui::GetStyle().ItemSpacing.x);
    if (!toolbarLayout.wrapAfterLeadingAction) {
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(toolbarLayout.selectorWidth);
    if (ImGui::BeginCombo("##binder_input_selector", selectorPreview.c_str())) {
        for (std::size_t i = 0; i < editor.draft.inputs.size(); ++i) {
            const std::string itemTitle = inputDisplayName(editor.draft.inputs[i], static_cast<int>(i));
            const std::string itemLabel = ui.Format(
                UiText::ParameterSelectorFormat,
                itemTitle.c_str(),
                static_cast<int>(i + 1),
                static_cast<int>(editor.draft.inputs.size()));
            if (ImGui::Selectable(itemLabel.c_str(), editor.selectedInputIndex == static_cast<int>(i))) {
                selectInput(static_cast<int>(i));
            }
        }
        ImGui::EndCombo();
    }

    int currentIndex = editor.selectedInputIndex;
    ImGui::SameLine();
    ImGui::BeginDisabled(currentIndex <= 0);
    const bool moveInputUp = SmallIconActionButton(ui_icons::AngleUp, "##binder_input_move_up", ui.Text(UiText::MoveUp), actionButtonSize);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(currentIndex + 1 >= static_cast<int>(editor.draft.inputs.size()));
    const bool moveInputDown = SmallIconActionButton(ui_icons::AngleDown, "##binder_input_move_down", ui.Text(UiText::MoveDown), actionButtonSize);
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool duplicateInput = SmallIconActionButton(ui_icons::Clone, "##binder_input_duplicate", ui.Text(UiText::ActionDuplicate), actionButtonSize);
    ImGui::SameLine();
    const bool deleteInput = SmallIconActionButton(ui_icons::Delete, "##binder_input_delete", ui.Text(UiText::Delete), actionButtonSize);

    if (moveInputUp && currentIndex > 0) {
        std::swap(editor.draft.inputs[static_cast<std::size_t>(currentIndex)], editor.draft.inputs[static_cast<std::size_t>(currentIndex - 1)]);
        std::swap(
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)],
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex - 1)]);
        selectInput(currentIndex - 1);
    } else if (moveInputDown && currentIndex + 1 < static_cast<int>(editor.draft.inputs.size())) {
        std::swap(editor.draft.inputs[static_cast<std::size_t>(currentIndex)], editor.draft.inputs[static_cast<std::size_t>(currentIndex + 1)]);
        std::swap(
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)],
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex + 1)]);
        selectInput(currentIndex + 1);
    } else if (duplicateInput) {
        HotkeyInput duplicate = editor.draft.inputs[static_cast<std::size_t>(currentIndex)];
        duplicate.key = NextEditorInputKey(editor.draft.inputs);
        editor.draft.inputs.insert(editor.draft.inputs.begin() + currentIndex + 1, std::move(duplicate));
        editor.inputButtonsBulkDrafts.insert(
            editor.inputButtonsBulkDrafts.begin() + currentIndex + 1,
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)]);
        selectInput(currentIndex + 1);
    } else if (deleteInput) {
        editor.draft.inputs.erase(editor.draft.inputs.begin() + currentIndex);
        editor.inputButtonsBulkDrafts.erase(editor.inputButtonsBulkDrafts.begin() + currentIndex);
        if (editor.draft.inputs.empty()) {
            editor.selectedInputIndex = -1;
            editor.selectedInputButtonIndex = -1;
            editor.expandedInputHintIndex = -1;
            editor.selectedButtonsText.clear();
            return;
        }
        selectInput(std::min(currentIndex, static_cast<int>(editor.draft.inputs.size()) - 1));
    }

    clampSelectedInput();
    currentIndex = editor.selectedInputIndex;
    HotkeyInput& input = editor.draft.inputs[static_cast<std::size_t>(currentIndex)];

    const bool wideForm = ImGui::GetContentRegionAvail().x >= ScaleUi(680.0f);
    const auto drawFormField = [&](const char* id, UiText labelId, const auto& drawValue) {
        if (wideForm && ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
            ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, ScaleUi(175.0f));
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", ui.Text(labelId));
            ImGui::TableSetColumnIndex(1);
            drawValue();
            ImGui::EndTable();
            return;
        }
        ImGui::TextDisabled("%s", ui.Text(labelId));
        drawValue();
    };

    ImGui::Spacing();
    ImGui::Separator();
    drawFormField("##binder_input_name_row", UiText::ParameterPrompt, [&]() {
        ImGui::SetNextItemWidth(-FLT_MIN);
        InputTextString("##binder_input_name", input.label, ImGuiInputTextFlags_AutoSelectAll, 128);
    });

    drawFormField("##binder_input_mode_row", UiText::ParameterResponseType, [&]() {
        const InputMode modes[] = { InputMode::Text, InputMode::ButtonsList, InputMode::ButtonsListText };
        const char* modeLabels[] = {
            InputModeLabel(InputMode::Text),
            InputModeLabel(InputMode::ButtonsList),
            InputModeLabel(InputMode::ButtonsListText),
        };
        int modeIndex = 0;
        for (int i = 0; i < IM_ARRAYSIZE(modes); ++i) {
            if (input.mode == modes[i]) {
                modeIndex = i;
                break;
            }
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::Combo("##binder_input_mode", &modeIndex, modeLabels, IM_ARRAYSIZE(modeLabels))) {
            input.mode = modes[modeIndex];
        }
    });

    if (InputModeUsesButtons(input.mode)) {
        drawFormField("##binder_input_multi_row", UiText::ParameterAllowMultiple, [&]() {
            ImGui::Checkbox("##binder_input_multi", &input.multiSelect);
        });
        if (input.multiSelect) {
            drawFormField("##binder_input_separator_row", UiText::ParameterJoinSeparator, [&]() {
                ImGui::SetNextItemWidth(-FLT_MIN);
                InputTextString("##binder_input_separator", input.multiSeparator, ImGuiInputTextFlags_AutoSelectAll, 64);
            });
        }
    }

    const std::string normalizedKey = NormalizeInputKey(input.key);
    const bool keyInvalid = normalizedKey.empty() || normalizedKey != TrimEditorView(input.key);
    const bool keyDuplicate = !normalizedKey.empty()
        && std::count_if(editor.draft.inputs.begin(), editor.draft.inputs.end(), [&](const HotkeyInput& candidate) {
            return NormalizeInputKey(candidate.key) == normalizedKey;
        }) > 1;
    if (!normalizedKey.empty()) {
        const std::string placeholder = "{{" + normalizedKey + "}}";
        if (ImGui::Button((placeholder + "##binder_input_placeholder").c_str())) {
            ImGui::SetClipboardText(placeholder.c_str());
        }
        drawTextTooltip(ui.Text(UiText::CopyPlaceholder));
        ImGui::SameLine();
        if (SmallIconActionButton(ui_icons::Copy, "##binder_copy_input_placeholder", ui.Text(UiText::CopyPlaceholder), actionButtonSize)) {
            ImGui::SetClipboardText(placeholder.c_str());
        }
    }

    if (!input.hint.empty() || editor.expandedInputHintIndex == currentIndex) {
        drawFormField("##binder_input_hint_row", UiText::ParameterHintText, [&]() {
            ImGui::SetNextItemWidth(-FLT_MIN);
            InputTextString("##binder_input_hint", input.hint, ImGuiInputTextFlags_AutoSelectAll, 256);
        });
    } else if (ImGui::Button(ui.Text(UiText::ParameterAddHint))) {
        editor.expandedInputHintIndex = currentIndex;
    }

    const bool keyHasIssue = keyInvalid || keyDuplicate;
    const std::string generatedKey = "FIELD_" + std::to_string(currentIndex + 1);
    const bool hasAdvancedValue = !Trim(input.cascadeParentKey).empty() || normalizedKey != generatedKey;
    if (keyHasIssue) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    } else if (hasAdvancedValue) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Appearing);
    }
    std::string advancedLabel = ui.Text(UiText::ParameterAdvancedCompact);
    if (hasAdvancedValue) {
        advancedLabel += " *";
    }
    if (ImGui::TreeNodeEx("##binder_input_advanced", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", advancedLabel.c_str())) {
        drawFormField("##binder_input_key_row", UiText::ParameterSystemKey, [&]() {
            ImGui::SetNextItemWidth(-FLT_MIN);
            InputTextString("##binder_input_key", input.key, ImGuiInputTextFlags_AutoSelectAll, 64);
            input.key = NormalizeInputKey(input.key);
        });
        if (InputModeUsesButtons(input.mode)) {
            drawFormField("##binder_input_cascade_row", UiText::ParameterDependsOn, [&]() {
                ImGui::SetNextItemWidth(-FLT_MIN);
                InputTextString("##binder_input_cascade", input.cascadeParentKey, ImGuiInputTextFlags_AutoSelectAll, 64);
                input.cascadeParentKey = NormalizeInputKey(input.cascadeParentKey);
            });
        }
        ImGui::TextDisabled("%s", ui.Text(UiText::ParameterAdvancedHint));
        ImGui::TreePop();
    }
    if (keyInvalid) {
        ImGui::TextDisabled("%s", ui.Text(UiText::ValidationInputKeyRequired));
    } else if (keyDuplicate) {
        ImGui::TextDisabled("%s", ui.Text(UiText::ValidationInputKeyUnique));
    }

    if (!InputModeUsesButtons(input.mode)) {
        return;
    }

    ImGui::Spacing();
    ImGui::Separator();
    const std::string variantsCount =
        ui.Format(UiText::ParameterVariantsCountFormat, static_cast<int>(input.buttons.size()));
    const float variantsRowWidth = ImGui::GetContentRegionAvail().x;
    const float bulkEditButtonWidth = MeasureEditorButtonWidth(ui.Text(UiText::ParameterBulkEdit));
    const float addButtonWidth = MeasureEditorButtonWidth(ui.Text(UiText::AddButton));
    const float variantsActionsWidth = bulkEditButtonWidth + ImGui::GetStyle().ItemSpacing.x + addButtonWidth;
    const bool variantsActionsInline =
        variantsRowWidth + 0.5f >= ImGui::CalcTextSize(variantsCount.c_str()).x + ImGui::GetStyle().ItemSpacing.x + variantsActionsWidth;
    const bool variantsButtonsInline = variantsRowWidth + 0.5f >= variantsActionsWidth;
    ImGui::TextUnformatted(variantsCount.c_str());
    if (variantsActionsInline) {
        ImGui::SameLine();
    }
    if (ImGui::Button(ui.Text(UiText::ParameterBulkEdit))) {
        editor.selectedButtonsText = SerializeButtonsText(input.buttons);
        editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)] = editor.selectedButtonsText;
        ImGui::OpenPopup("###binder_parameter_bulk_popup");
    }
    if (variantsButtonsInline) {
        ImGui::SameLine();
    }
    if (ImGui::Button(ui.Text(UiText::AddButton))) {
        input.buttons.push_back(InputButton{});
        editor.selectedInputButtonIndex = static_cast<int>(input.buttons.size() - 1);
        syncSelectedButtonsText(input);
    }
    ImGui::TextDisabled("%s", ui.Text(UiText::ParameterVariantsHint));

    if (input.buttons.empty()) {
        ImGui::TextDisabled("%s", ui.Text(UiText::ButtonsEmpty));
    } else if (ImGui::BeginTable(
                   "##binder_options_table",
                   3,
                   ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp
                       | ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableSetupColumn(ui.Text(UiText::OptionName), ImGuiTableColumnFlags_WidthStretch, 0.56f);
        ImGui::TableSetupColumn(ui.Text(UiText::OptionValue), ImGuiTableColumnFlags_WidthStretch, 0.34f);
        ImGui::TableSetupColumn(ui.Text(UiText::ColumnActions), ImGuiTableColumnFlags_WidthFixed, ScaleUi(62.0f));
        ImGui::TableHeadersRow();

        enum class OptionAction { None, MoveUp, MoveDown, Duplicate, Delete };
        OptionAction pendingAction = OptionAction::None;
        int pendingActionIndex = -1;
        bool structuredChanged = false;

        for (std::size_t buttonIndex = 0; buttonIndex < input.buttons.size(); ++buttonIndex) {
            InputButton& button = input.buttons[buttonIndex];
            ImGui::PushID(static_cast<int>(buttonIndex));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SetNextItemWidth(-FLT_MIN);
            structuredChanged |= InputTextString("##option_label", button.label, ImGuiInputTextFlags_AutoSelectAll, 128);

            ImGui::TableSetColumnIndex(1);
            const bool multilineValue = button.text.find_first_of("\r\n") != std::string::npos;
            if (multilineValue) {
                std::string preview = button.text;
                std::replace(preview.begin(), preview.end(), '\r', ' ');
                std::replace(preview.begin(), preview.end(), '\n', ' ');
                preview = EllipsizeText(preview, std::max(ScaleUi(80.0f), ImGui::GetContentRegionAvail().x - ScaleUi(8.0f)));
                if (ImGui::Button((preview + "###option_value_preview").c_str(), ImVec2(-FLT_MIN, 0.0f))) {
                    editor.selectedInputButtonIndex = static_cast<int>(buttonIndex);
                }
                drawTextTooltip(button.text.c_str());
            } else {
                ImGui::SetNextItemWidth(-FLT_MIN);
                structuredChanged |= InputTextString("##option_value", button.text, ImGuiInputTextFlags_AutoSelectAll, 512);
            }

            ImGui::TableSetColumnIndex(2);
            if (SmallIconActionButton(
                    ui_icons::Sliders,
                    "##option_details",
                    ui.Text(UiText::ButtonPropertiesTitle),
                    actionButtonSize)) {
                const int index = static_cast<int>(buttonIndex);
                editor.selectedInputButtonIndex = editor.selectedInputButtonIndex == index ? -1 : index;
            }
            ImGui::SameLine();
            if (SmallIconActionButton(
                    ui_icons::Bars,
                    "##option_actions",
                    ui.Text(UiText::ParameterOptionActions),
                    actionButtonSize)) {
                ImGui::OpenPopup("##option_actions_popup");
            }
            if (ImGui::BeginPopup("##option_actions_popup")) {
                if (ImGui::MenuItem(ui.Text(UiText::MoveUp), nullptr, false, buttonIndex > 0)) {
                    pendingAction = OptionAction::MoveUp;
                    pendingActionIndex = static_cast<int>(buttonIndex);
                }
                if (ImGui::MenuItem(ui.Text(UiText::MoveDown), nullptr, false, buttonIndex + 1 < input.buttons.size())) {
                    pendingAction = OptionAction::MoveDown;
                    pendingActionIndex = static_cast<int>(buttonIndex);
                }
                if (ImGui::MenuItem(ui.Text(UiText::ActionDuplicate))) {
                    pendingAction = OptionAction::Duplicate;
                    pendingActionIndex = static_cast<int>(buttonIndex);
                }
                if (ImGui::MenuItem(ui.Text(UiText::Delete))) {
                    pendingAction = OptionAction::Delete;
                    pendingActionIndex = static_cast<int>(buttonIndex);
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();

        if (pendingAction != OptionAction::None && pendingActionIndex >= 0) {
            const std::size_t index = static_cast<std::size_t>(pendingActionIndex);
            if (pendingAction == OptionAction::MoveUp && index > 0) {
                std::swap(input.buttons[index], input.buttons[index - 1]);
                editor.selectedInputButtonIndex = static_cast<int>(index - 1);
            } else if (pendingAction == OptionAction::MoveDown && index + 1 < input.buttons.size()) {
                std::swap(input.buttons[index], input.buttons[index + 1]);
                editor.selectedInputButtonIndex = static_cast<int>(index + 1);
            } else if (pendingAction == OptionAction::Duplicate && index < input.buttons.size()) {
                InputButton duplicate = input.buttons[index];
                input.buttons.insert(input.buttons.begin() + pendingActionIndex + 1, std::move(duplicate));
                editor.selectedInputButtonIndex = pendingActionIndex + 1;
            } else if (pendingAction == OptionAction::Delete && index < input.buttons.size()) {
                input.buttons.erase(input.buttons.begin() + pendingActionIndex);
                editor.selectedInputButtonIndex = -1;
            }
            structuredChanged = true;
        }
        if (structuredChanged) {
            syncSelectedButtonsText(input);
        }
    }

    if (editor.selectedInputButtonIndex >= 0
        && editor.selectedInputButtonIndex < static_cast<int>(input.buttons.size())) {
        ImGui::PushID(editor.selectedInputButtonIndex);
        InputButton& button = input.buttons[static_cast<std::size_t>(editor.selectedInputButtonIndex)];
        ImGui::Spacing();
        ImGui::SeparatorText(ui.Text(UiText::ButtonPropertiesTitle));
        bool detailsChanged = false;
        ImGui::TextDisabled("%s", ui.Text(UiText::OptionValue));
        ImGui::SetNextItemWidth(-FLT_MIN);
        detailsChanged |= InputTextString("##option_value_details", button.text, ImGuiInputTextFlags_AutoSelectAll, 512);
        ImGui::TextDisabled("%s", ui.Text(UiText::OptionHint));
        ImGui::SetNextItemWidth(-FLT_MIN);
        detailsChanged |= InputTextString("##option_hint_details", button.hint, ImGuiInputTextFlags_AutoSelectAll, 256);
        if (detailsChanged) {
            syncSelectedButtonsText(input);
        }
        ImGui::PopID();
    }

    const std::string bulkPopupTitle = std::string(ui.Text(UiText::ParameterBulkTitle)) + "###binder_parameter_bulk_popup";
    bool bulkPopupOpen = true;
    SetNextResponsiveEditorPopupSize(ScaleUi(720.0f, 500.0f), ScaleUi(420.0f, 320.0f));
    if (ImGui::BeginPopupModal(bulkPopupTitle.c_str(), &bulkPopupOpen, ImGuiWindowFlags_NoSavedSettings)) {
        if (!bulkPopupOpen) {
            editor.selectedButtonsText = SerializeButtonsText(input.buttons);
            editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)] = editor.selectedButtonsText;
            ImGui::CloseCurrentPopup();
        } else {
            if (ImGui::Button(ui.Text(UiText::ButtonsBulkAddLine))) {
                AppendButtonsBulkTemplateLines(editor.selectedButtonsText, 1);
            }
            ImGui::SameLine();
            if (ImGui::Button(ui.Text(UiText::ButtonsBulkAddFiveLines))) {
                AppendButtonsBulkTemplateLines(editor.selectedButtonsText, 5);
            }
            ImGui::SameLine();
            if (ImGui::Button(ui.Text(UiText::ButtonsBulkNormalize))) {
                editor.selectedButtonsText = SerializeButtonsText(ParseButtonsText(editor.selectedButtonsText));
            }

            ImGui::TextDisabled("%s", ui.Text(UiText::ButtonsFormatHint));
            const bool hasCascadeRules = std::any_of(input.buttons.begin(), input.buttons.end(), [](const InputButton& button) {
                return !Trim(button.when).empty();
            });
            if (!Trim(input.cascadeParentKey).empty() || hasCascadeRules) {
                ImGui::TextDisabled("%s", ui.Text(UiText::ButtonsCascadeFormatHint));
            }
            ImGui::TextDisabled("%s", ui.Text(UiText::ButtonsBulkEscapingHint));
            InputTextMultilineString(
                "##binder_input_buttons_bulk",
                editor.selectedButtonsText,
                ImVec2(-FLT_MIN, ScaleUi(260.0f)));

            ButtonsTextParseStats stats;
            const std::vector<InputButton> parsedButtons = ParseButtonsTextEx(editor.selectedButtonsText, &stats);
            ImGui::TextDisabled(
                "%s",
                ui.Format(
                      UiText::ButtonsBulkPreviewFormat,
                      stats.total,
                      stats.used,
                      stats.ignored,
                      static_cast<int>(parsedButtons.size()))
                    .c_str());
            if (stats.extraPipes > 0) {
                ImGui::TextDisabled("%s", ui.Text(UiText::ButtonsBulkExtraPipesHint));
            }

            ImGui::Separator();
            if (ImGui::Button(ui.Text(UiText::ButtonsBulkApply))) {
                input.buttons = parsedButtons;
                editor.selectedInputButtonIndex = -1;
                syncSelectedButtonsText(input);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(ui.Text(UiText::Cancel))) {
                editor.selectedButtonsText = SerializeButtonsText(input.buttons);
                editor.inputButtonsBulkDrafts[static_cast<std::size_t>(currentIndex)] = editor.selectedButtonsText;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
}

void BinderModule::Impl::DrawEditorConditionsPopup() {
    (void)DrawConditionFlagsPopup(
        "##binder_editor_conditions",
        editor.conditionsPopupPending,
        UiText::BlockingConditions,
        editor.draft.conditions,
        &editor.draft.conditionsCombine);
}

void BinderModule::Impl::DrawEditorVariablesPopup() {
    if (editor.variablesPopupPending) {
        editor.variablesPicker.search.clear();
        editor.variablesKeyPickerPopupPending = false;
        if (!editor.draft.inputs.empty()) {
            editor.variablesPicker.activeCategory = variables_picker::Category::Parameters;
        } else if (editor.variablesPicker.activeCategory == variables_picker::Category::Parameters) {
            editor.variablesPicker.activeCategory = variables_picker::Category::All;
        }
        editor.variablePickerEntries = BuildEditorVariablePickerEntries();
        ImGui::OpenPopup(kEditorVariablesPopupId);
        editor.variablesPopupPending = false;
    }

    UiSettings& ui = UiSettings::Instance();
    const std::string popupTitle = std::string(ui.Text(UiText::EditorVariablesTitle)) + kEditorVariablesPopupId;
    bool popupOpen = true;
    SetNextResponsiveEditorPopupSize(ScaleUi(960.0f, 700.0f), ScaleUi(680.0f, 460.0f));
    if (!ImGui::BeginPopupModal(
            popupTitle.c_str(),
            &popupOpen,
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        return;
    }

    bool closeRequested = !popupOpen;

    if (editor.variablesKeyPickerPopupPending) {
        ImGui::OpenPopup("##binder_editor_variable_keypicker");
        editor.variablesKeyPickerPopupPending = false;
    }

    variables_picker::Options pickerOptions{
        variables_picker::Mode::Insert,
        "binder_editor_variables_picker",
        editor.variablesInsertTarget != binder_editor::State::VariableInsertTarget::None,
        false,
        true,
        ImGui::GetContentRegionAvail(),
    };
    pickerOptions.allowCopyInInsert = true;
    const variables_picker::Request request = variables_picker::Draw(
        editor.variablesPicker,
        editor.variablePickerEntries,
        pickerOptions);
    HandleEditorVariablePickerRequest(request);
    closeRequested |= request.closePopupAfterAction;

    if (tagsModule) {
        tagsModule->DrawVariableHelperPopups([&](std::string_view token) {
            if (!InsertTextIntoEditorVariableTarget(token)) {
                CopyTextToClipboard(token);
            }
            closeRequested = true;
        });
    }
    closeRequested |= DrawEditorVariableKeyPickerPopup();
    if (closeRequested) {
        editor.variablesKeyPickerSearch.clear();
        editor.variablePickerEntries.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void BinderModule::Impl::DrawEditorDiscardPopup() {
    if (editor.discardPopupPending) {
        ImGui::OpenPopup("##binder_editor_discard");
        editor.discardPopupPending = false;
    }

    if (!ImGui::BeginPopupModal("##binder_editor_discard", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    UiSettings& ui = UiSettings::Instance();
    ImGui::TextUnformatted(ui.Text(UiText::EditorDiscardTitle));
    ImGui::Separator();
    ImGui::TextWrapped("%s", ui.Text(UiText::EditorDiscardMessage));
    ImGui::Spacing();
    if (ImGui::Button(ui.Text(UiText::EditorDiscardAction), ScaleUi(170.0f, 0.0f))) {
        ExecuteEditorPendingAction();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(ui.Text(UiText::EditorStay), ScaleUi(120.0f, 0.0f))) {
        editor.pendingAction = binder_editor::State::PendingAction::None;
        editor.pendingTargetIndex = -1;
        editor.discardPopupPending = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void BinderModule::Impl::DrawEditorScenarioTab() {
    UiSettings& ui = UiSettings::Instance();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float scenarioControlHeight = ImGui::GetFrameHeight();
    const float dragHandleWidth = std::ceil(ImGui::CalcTextSize(ui_icons::MoveRows).x + ScaleUi(4.0f));
    const float dragHandleHeight = scenarioControlHeight;
    const float dragColumnWidth = std::ceil(dragHandleWidth + style.CellPadding.x * 2.0f);
    float widestDestinationLabelWidth = ImGui::CalcTextSize(ui.Text(UiText::EditorColumnDestination)).x;
    for (int method = 0; method <= 9; ++method) {
        widestDestinationLabelWidth =
            std::max(widestDestinationLabelWidth, ImGui::CalcTextSize(SendMethodLabel(method)).x);
    }
    const float destinationColumnWidth = std::ceil(
        (widestDestinationLabelWidth + style.FramePadding.x * 2.0f + ImGui::GetFrameHeight()) * 0.5f);
    const float legacyPauseControlWidth = ScaleUi(110.0f);
    const float pauseColumnWidth = std::max(
        1.0f,
        legacyPauseControlWidth - (scenarioControlHeight + style.ItemInnerSpacing.x) * 2.0f);
    const ImVec2 actionButtonSize(scenarioControlHeight, scenarioControlHeight);
    const float actionButtonsWidth = actionButtonSize.x;
    const float actionsColumnWidth = std::ceil(actionButtonsWidth + style.CellPadding.x * 2.0f);
    ImVec4 activeRowTint = style.Colors[ImGuiCol_HeaderActive];
    activeRowTint.w = std::clamp(activeRowTint.w * 0.58f, 0.28f, 0.62f);
    const ImU32 activeRowColor = ImGui::GetColorU32(activeRowTint);
    const bool onlyEmptyPlaceholder =
        editor.draft.messages.size() == 1 && Trim(editor.draft.messages.front().text).empty();
    const std::size_t visibleMessageCount = onlyEmptyPlaceholder ? 0 : editor.draft.messages.size();
    if (editor.scenarioMessageFocusIndex >= static_cast<int>(visibleMessageCount)) {
        editor.scenarioMessageFocusIndex = -1;
        editor.scenarioMessageFocusCaretByte = -1;
    }

    TextDisabledWrapped(ui.Text(UiText::EditorScenarioHint));
    ImGui::Spacing();

    int removeIndex = -1;
    int moveSourceIndex = -1;
    int moveTargetIndex = -1;
    int pasteMessageIndex = -1;
    int pasteSelectionStartByte = -1;
    int pasteSelectionEndByte = -1;
    std::string pasteClipboard{};
    const float scenarioTableHeight = std::max(1.0f, ImGui::GetContentRegionAvail().y);
    const ImVec2 stepsTableOuterSize(
        ImGui::GetContentRegionAvail().x,
        scenarioTableHeight);
    if (ImGui::BeginTable(
            "##binder_editor_steps",
            5,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp
                | ImGuiTableFlags_ScrollY,
            stepsTableOuterSize)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##drag", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, dragColumnWidth);
        ImGui::TableSetupColumn(
            UiSettings::Instance().Text(UiText::EditorColumnMessage),
            ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_NoResize);
        ImGui::TableSetupColumn(
            UiSettings::Instance().Text(UiText::EditorColumnPauseMs),
            ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
            pauseColumnWidth);
        ImGui::TableSetupColumn(
            UiSettings::Instance().Text(UiText::EditorColumnDestination),
            ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
            destinationColumnWidth);
        ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, actionsColumnWidth);
        ImGui::TableHeadersRow();

        if (!ImGui::IsDragDropActive()) {
            editor.scenarioDragMessageIndex = -1;
        }
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visibleMessageCount));
        if (editor.scenarioMessageFocusIndex >= 0) {
            clipper.IncludeItemByIndex(editor.scenarioMessageFocusIndex);
        }
        if (editor.scenarioDragMessageIndex >= 0
            && editor.scenarioDragMessageIndex < static_cast<int>(visibleMessageCount)) {
            clipper.IncludeItemByIndex(editor.scenarioDragMessageIndex);
        }
        while (clipper.Step()) {
            for (int rowIndex = clipper.DisplayStart; rowIndex < clipper.DisplayEnd; ++rowIndex) {
                const std::size_t i = static_cast<std::size_t>(rowIndex);
                HotkeyMessage& message = editor.draft.messages[i];
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableSetColumnIndex(0);
                CenterNextItemHorizontally(dragHandleWidth);
                IconOnlyButton(
                    ui_icons::MoveRows,
                    "##step_drag",
                    ui.Text(UiText::EditorMoveStep),
                    ImVec2(dragHandleWidth, dragHandleHeight));
                if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover)) {
                    const int payloadIndex = static_cast<int>(i);
                    editor.scenarioDragMessageIndex = payloadIndex;
                    ImGui::SetDragDropPayload("BINDER_EDITOR_STEP", &payloadIndex, sizeof(payloadIndex));
                    ImGui::Text("%s %d", ui.Text(UiText::EditorScenarioTab), static_cast<int>(i + 1));
                    std::string previewText = Trim(message.text);
                    if (previewText.empty()) {
                        previewText = "...";
                    } else {
                        while (previewText.size() > 77) {
                            previewText = Utf8TrimLastChar(previewText);
                        }
                    }
                    if (previewText != Trim(message.text)) {
                        previewText += "...";
                    }
                    ImGui::TextDisabled("%s", previewText.c_str());
                    ImGui::EndDragDropSource();
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-FLT_MIN);
                const int messageIndex = static_cast<int>(i);
                const ImGuiID stepTextId = ImGui::GetID("##step_text");
                const bool focusMessageText = editor.scenarioMessageFocusIndex == messageIndex;
                if (focusMessageText) {
                    ImGui::SetKeyboardFocusHere();
                }
                if (ImGui::GetActiveID() == stepTextId
                    && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
                    const char* clipboardText = ImGui::GetClipboardText();
                    if (clipboardText && std::string_view(clipboardText).find_first_of("\r\n") != std::string_view::npos) {
                        pasteMessageIndex = messageIndex;
                        pasteSelectionStartByte = static_cast<int>(message.text.size());
                        pasteSelectionEndByte = pasteSelectionStartByte;
                        if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(stepTextId)) {
                            pasteSelectionStartByte = inputState->GetSelectionStart();
                            pasteSelectionEndByte = inputState->GetSelectionEnd();
                        }
                        pasteClipboard = NormalizeLineEndings(clipboardText);
                        ImGui::SetKeyOwner(
                            ImGuiKey_V,
                            ImGui::GetID("##step_multiline_paste"),
                            ImGuiInputFlags_LockThisFrame);
                    }
                }
                InputTextSetCaretData focusData{ editor.scenarioMessageFocusCaretByte, false };
                const ImGuiInputTextFlags textFlags = focusMessageText
                    ? ImGuiInputTextFlags_CallbackAlways
                    : 0;
                InputTextString(
                    "##step_text",
                    message.text,
                    textFlags,
                    256,
                    focusMessageText ? SetInputTextCaretCallback : nullptr,
                    focusMessageText ? &focusData : nullptr);
                const bool textEditing = ImGui::IsItemActive() || ImGui::IsItemFocused();
                if (textEditing) {
                    int cursorByte = -1;
                    int selectionStartByte = -1;
                    int selectionEndByte = -1;
                    if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(stepTextId)) {
                        cursorByte = inputState->GetCursorPos();
                        selectionStartByte = inputState->GetSelectionStart();
                        selectionEndByte = inputState->GetSelectionEnd();
                    }
                    RememberEditorVariableInsertTarget(
                        binder_editor::State::VariableInsertTarget::ScenarioMessage,
                        messageIndex,
                        cursorByte,
                        selectionStartByte,
                        selectionEndByte);
                }
                if (focusMessageText && focusData.applied) {
                    ImGui::SetScrollHereY(0.5f);
                    editor.scenarioMessageFocusIndex = -1;
                    editor.scenarioMessageFocusCaretByte = -1;
                }
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("BINDER_EDITOR_STEP")) {
                        if (payload->Delivery && payload->DataSize == sizeof(int)) {
                            const int payloadIndex = *static_cast<const int*>(payload->Data);
                            if (payloadIndex >= 0 && payloadIndex < static_cast<int>(visibleMessageCount)
                                && payloadIndex != static_cast<int>(i)) {
                                moveSourceIndex = payloadIndex;
                                moveTargetIndex = static_cast<int>(i);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputInt("##step_delay", &message.intervalMs, 0, 0);
                const bool delayEditing = ImGui::IsItemActive() || ImGui::IsItemFocused();
                if (message.intervalMs < 0) {
                    message.intervalMs = 0;
                }

                ImGui::TableSetColumnIndex(3);
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool methodOpen = ImGui::BeginCombo("##step_method", SendMethodLabel(message.method));
                const bool methodEditing = methodOpen || ImGui::IsItemActive() || ImGui::IsItemFocused();
                if (methodOpen) {
                    for (int method = 0; method <= 9; ++method) {
                        const bool selected = method == message.method;
                        if (ImGui::Selectable(SendMethodLabel(method), selected)) {
                            message.method = method;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }

                ImGui::TableSetColumnIndex(4);
                CenterNextItemHorizontally(actionButtonsWidth);
                if (SmallIconActionButton(ui_icons::Delete, "##step_delete", ui.Text(UiText::Delete), actionButtonSize)) {
                    removeIndex = static_cast<int>(i);
                }
                if (textEditing || delayEditing || methodEditing) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, activeRowColor);
                }
                ImGui::PopID();
            }
        }

        ImGui::TableNextRow();
        ImGui::PushID("append");

        ImGui::TableSetColumnIndex(0);
        CenterNextItemHorizontally(dragHandleWidth);
        ImGui::BeginDisabled();
        IconOnlyButton(
            ui_icons::MoveRows,
            "##step_append_drag",
            ui.Text(UiText::EditorMoveStep),
            ImVec2(dragHandleWidth, dragHandleHeight),
            false);
        ImGui::EndDisabled();

        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const ImGuiID appendTextId = ImGui::GetID("##step_append_text");
        if (editor.scenarioAppendFocusPending) {
            ImGui::SetKeyboardFocusHere();
            editor.scenarioAppendFocusPending = false;
        }
        bool handledMultilinePaste = false;
        if (ImGui::GetActiveID() == appendTextId
            && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
            const char* clipboardText = ImGui::GetClipboardText();
            if (clipboardText && std::string_view(clipboardText).find_first_of("\r\n") != std::string_view::npos) {
                int selectionStart = static_cast<int>(editor.scenarioAppendText.size());
                int selectionEnd = selectionStart;
                if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(appendTextId)) {
                    selectionStart = std::clamp(
                        std::min(inputState->GetSelectionStart(), inputState->GetSelectionEnd()),
                        0,
                        static_cast<int>(editor.scenarioAppendText.size()));
                    selectionEnd = std::clamp(
                        std::max(inputState->GetSelectionStart(), inputState->GetSelectionEnd()),
                        selectionStart,
                        static_cast<int>(editor.scenarioAppendText.size()));
                }
                editor.scenarioAppendText.replace(
                    static_cast<std::size_t>(selectionStart),
                    static_cast<std::size_t>(selectionEnd - selectionStart),
                    clipboardText);
                (void)CommitEditorScenarioAppendText();
                if (!editor.scenarioAppendText.empty()) {
                    editor.scenarioAppendText.clear();
                }
                if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(appendTextId)) {
                    inputState->ReloadUserBufAndMoveToEnd();
                }
                ImGui::SetKeyOwner(
                    ImGuiKey_V,
                    ImGui::GetID("##step_append_multiline_paste"),
                    ImGuiInputFlags_LockThisFrame);
                handledMultilinePaste = true;
            }
        }
        const bool appendChanged = InputTextWithHintString(
            "##step_append_text",
            ui.Text(UiText::EditorAppendStepHint),
            editor.scenarioAppendText,
            0,
            256);
        const bool appendEditing = ImGui::IsItemActive() || ImGui::IsItemFocused();
        if (appendEditing) {
            int cursorByte = -1;
            int selectionStartByte = -1;
            int selectionEndByte = -1;
            if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(appendTextId)) {
                cursorByte = inputState->GetCursorPos();
                selectionStartByte = inputState->GetSelectionStart();
                selectionEndByte = inputState->GetSelectionEnd();
            }
            RememberEditorVariableInsertTarget(
                binder_editor::State::VariableInsertTarget::ScenarioAppend,
                -1,
                cursorByte,
                selectionStartByte,
                selectionEndByte);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", ui.Text(UiText::EditorAppendStepTooltip));
        }
        if (!handledMultilinePaste && appendChanged && CommitEditorScenarioAppendText()) {
            if (ImGuiInputTextState* inputState = ImGui::GetInputTextState(appendTextId)) {
                inputState->ReloadUserBufAndMoveToEnd();
            }
            ImGui::ClearActiveID();
        }

        ImGui::TableSetColumnIndex(2);
        char disabledDelayText[1] = "";
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText(
            "##step_append_delay",
            disabledDelayText,
            IM_ARRAYSIZE(disabledDelayText),
            ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();

        ImGui::TableSetColumnIndex(3);
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##step_append_method", "")) {
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();

        ImGui::TableSetColumnIndex(4);
        CenterNextItemHorizontally(actionButtonsWidth);
        if (SmallIconActionButton(ui_icons::Plus, "##step_append_add", ui.Text(UiText::EditorAppendStepTooltip), actionButtonSize)
            && !CommitEditorScenarioAppendText()) {
            editor.scenarioAppendFocusPending = true;
        }
        if (appendEditing) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, activeRowColor);
        }
        ImGui::PopID();

        ImGui::EndTable();
    }

    if (pasteMessageIndex >= 0
        && pasteMessageIndex < static_cast<int>(editor.draft.messages.size())) {
        HotkeyMessage inherited = editor.draft.messages[static_cast<std::size_t>(pasteMessageIndex)];
        if (auto paste = binder_editor::message_edit::BuildMultilinePaste(
                inherited.text,
                pasteSelectionStartByte,
                pasteSelectionEndByte,
                pasteClipboard)) {
            std::vector<HotkeyMessage> replacements =
                binder_editor::message_edit::BuildMultilinePasteMessages(inherited, *paste);

            auto replaceAt = editor.draft.messages.begin() + pasteMessageIndex;
            replaceAt = editor.draft.messages.erase(replaceAt);
            editor.draft.messages.insert(
                replaceAt,
                std::make_move_iterator(replacements.begin()),
                std::make_move_iterator(replacements.end()));

            const int insertedDelta = static_cast<int>(replacements.size()) - 1;
            editor.scenarioMessageFocusIndex = pasteMessageIndex + paste->focusLine;
            editor.scenarioMessageFocusCaretByte = paste->caretByte;
            if (editor.variablesInsertTarget == binder_editor::State::VariableInsertTarget::ScenarioMessage) {
                if (editor.variablesInsertMessageIndex == pasteMessageIndex) {
                    editor.variablesInsertMessageIndex = editor.scenarioMessageFocusIndex;
                    editor.variablesInsertCursorByte = paste->caretByte;
                    editor.variablesInsertSelectionStartByte = paste->caretByte;
                    editor.variablesInsertSelectionEndByte = paste->caretByte;
                } else if (editor.variablesInsertMessageIndex > pasteMessageIndex) {
                    editor.variablesInsertMessageIndex += insertedDelta;
                }
            }
            moveSourceIndex = -1;
            moveTargetIndex = -1;
            removeIndex = -1;
        }
    }

    if (moveSourceIndex >= 0 && moveTargetIndex >= 0 && moveSourceIndex != moveTargetIndex) {
        HotkeyMessage moved = editor.draft.messages[static_cast<std::size_t>(moveSourceIndex)];
        editor.draft.messages.erase(editor.draft.messages.begin() + moveSourceIndex);
        editor.draft.messages.insert(editor.draft.messages.begin() + moveTargetIndex, std::move(moved));

        const auto remapMovedIndex = [&](int index) {
            if (index < 0 || index == moveSourceIndex) {
                return index < 0 ? index : moveTargetIndex;
            }
            if (moveSourceIndex < moveTargetIndex && index > moveSourceIndex && index <= moveTargetIndex) {
                return index - 1;
            }
            if (moveSourceIndex > moveTargetIndex && index >= moveTargetIndex && index < moveSourceIndex) {
                return index + 1;
            }
            return index;
        };
        if (editor.variablesInsertTarget == binder_editor::State::VariableInsertTarget::ScenarioMessage) {
            editor.variablesInsertMessageIndex = remapMovedIndex(editor.variablesInsertMessageIndex);
        }
        editor.scenarioMessageFocusIndex = remapMovedIndex(editor.scenarioMessageFocusIndex);
        editor.scenarioDragMessageIndex = -1;
    }
    if (removeIndex >= 0 && removeIndex < static_cast<int>(editor.draft.messages.size())) {
        if (editor.draft.messages.size() > 1) {
            editor.draft.messages.erase(editor.draft.messages.begin() + removeIndex);
            if (editor.variablesInsertTarget == binder_editor::State::VariableInsertTarget::ScenarioMessage) {
                if (editor.variablesInsertMessageIndex == removeIndex) {
                    ClearEditorVariableInsertTarget(editor);
                } else if (editor.variablesInsertMessageIndex > removeIndex) {
                    --editor.variablesInsertMessageIndex;
                }
            }
            if (editor.scenarioMessageFocusIndex == removeIndex) {
                editor.scenarioMessageFocusIndex = -1;
                editor.scenarioMessageFocusCaretByte = -1;
            } else if (editor.scenarioMessageFocusIndex > removeIndex) {
                --editor.scenarioMessageFocusIndex;
            }
        } else {
            editor.draft.messages.front() = HotkeyMessage{ "", 0, editor.bulkMethod };
            if (editor.variablesInsertTarget == binder_editor::State::VariableInsertTarget::ScenarioMessage) {
                editor.variablesInsertCursorByte = 0;
                editor.variablesInsertSelectionStartByte = 0;
                editor.variablesInsertSelectionEndByte = 0;
            }
            editor.scenarioMessageFocusIndex = -1;
            editor.scenarioMessageFocusCaretByte = -1;
        }
    }
}

void BinderModule::Impl::DrawEditorMultiInputPopup() {
    UiSettings& ui = UiSettings::Instance();
    const std::string title = std::string(ui.Text(UiText::EditorMultiInputTitle)) + "##binder_editor_multi_input_popup";
    if (editor.multiInputPopupPending) {
        SyncEditorMessagesToMulti();
        editor.multiReference = editor.draft.messages;
        ImGui::OpenPopup(title.c_str());
        editor.multiInputPopupPending = false;
    }
    SetNextResponsiveEditorPopupSize(ScaleUi(640.0f, 460.0f), ScaleUi(420.0f, 300.0f));
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    bool bulkMethodChanged = false;
    bool bulkIntervalChanged = false;
    if (ImGui::BeginTable("##binder_editor_bulk_meta_popup", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableSetupColumn("method", ImGuiTableColumnFlags_WidthStretch, 0.70f);
        ImGui::TableSetupColumn("interval", ImGuiTableColumnFlags_WidthStretch, 0.30f);
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("%s", ui.Text(UiText::EditorColumnDestination));
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##binder_editor_bulk_method_popup", SendMethodLabel(editor.bulkMethod))) {
            for (int method = 0; method <= 9; ++method) {
                const bool selected = method == editor.bulkMethod;
                if (ImGui::Selectable(SendMethodLabel(method), selected)) {
                    editor.bulkMethod = method;
                    bulkMethodChanged = true;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("%s", ui.Text(UiText::EditorColumnPauseMs));
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputInt("##binder_editor_bulk_interval_popup", &editor.bulkIntervalMs, 0, 0)) {
            bulkIntervalChanged = true;
        }
        if (editor.bulkIntervalMs < 0) {
            editor.bulkIntervalMs = 0;
            bulkIntervalChanged = true;
        }

        ImGui::EndTable();
    }

    const float footerReserve = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing() + ScaleUi(12.0f);
    const bool textChanged = InputTextMultilineString(
        "##binder_editor_multi_text_popup",
        editor.multiText,
        ImVec2(-FLT_MIN, std::max(ScaleUi(180.0f), ImGui::GetContentRegionAvail().y - footerReserve)),
        0,
        2048);
    if (textChanged) {
        ApplyEditorMultiToDraft();
    }
    if (bulkIntervalChanged || bulkMethodChanged) {
        for (auto* messages : { &editor.draft.messages, &editor.multiReference }) {
            for (HotkeyMessage& message : *messages) {
                if (bulkIntervalChanged) {
                    message.intervalMs = editor.bulkIntervalMs;
                }
                if (bulkMethodChanged) {
                    message.method = editor.bulkMethod;
                }
            }
        }
    }
    TextDisabledWrapped(ui.Text(UiText::EditorMultiInputHint));
    ImGui::Spacing();
    const float doneWidth = ScaleUi(120.0f);
    const float cursorX = ImGui::GetCursorPosX();
    const float availX = ImGui::GetContentRegionAvail().x;
    if (availX > doneWidth) {
        ImGui::SetCursorPosX(cursorX + availX - doneWidth);
    }
    if (ImGui::Button(ui.Text(UiText::Done), ImVec2(doneWidth, 0.0f))) {
        editor.multiReference.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void BinderModule::Impl::DrawEditorInline() {
    binder_editor::DrawInline(editor, binder_editor::ShellActions{
        [&]() { return EditorHasUnsavedChanges(); },
        [&]() { return EditorNeighborIndices(); },
        [&](binder_editor::State::PendingAction action, int targetIndex) { RequestEditorAction(action, targetIndex); },
        [&]() { DrawEditorScenarioTab(); },
        [&]() { DrawInputEditor(); },
        [&]() {
            UiSettings& ui = UiSettings::Instance();
            std::vector<std::string> errors;
            if (ValidateEditor(errors)) {
                SaveEditor();
                Notify(NotificationGroup::BinderSuccess, NotificationSeverity::Success, ui.Text(UiText::ToastBindSaved), 1800.0);
            } else {
                for (const std::string& error : errors) {
                    Notify(NotificationGroup::Validation, NotificationSeverity::Error, error, 2800.0);
                }
            }
        },
        [&]() { DrawCapturePopup(true); },
        [&]() { DrawEditorConditionsPopup(); },
        [&]() { DrawEditorVariablesPopup(); },
        [&]() { DrawEditorMultiInputPopup(); },
        [&]() { DrawEditorDiscardPopup(); },
        binder_editor::LaunchPanelActions{
            [&]() { BeginCapture(CaptureTarget::BindHotkey); },
            [&]() { BeginCapture(CaptureTarget::ConfirmKey); },
            [&]() { BeginCapture(CaptureTarget::CancelKey); },
        },
    });
}

void BinderModule::Impl::DrawEditor() {
    if (editor.active) {
        DrawEditorInline();
    }
}
