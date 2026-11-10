#include "tags_module.h"

#include "tags_module_impl.h"

#include <memory>
#include <utility>

TagsModule::TagsModule()
    : impl_(std::make_unique<Impl>()) {}

TagsModule::~TagsModule() = default;

TagsModule::TagsModule(TagsModule&&) noexcept = default;

TagsModule& TagsModule::operator=(TagsModule&&) noexcept = default;

void TagsModule::OnProcessAttach() {
    impl_->OnProcessAttach();
}

void TagsModule::Shutdown() {
    impl_->Shutdown();
}

void TagsModule::ReloadConfig() {
    impl_->ReloadConfig();
}

void TagsModule::SetSampApi(SampApi* sampApi) {
    impl_->SetSampApi(sampApi);
}

void TagsModule::SetSampRakHooks(SampRakHooks* sampRakHooks) {
    impl_->SetSampRakHooks(sampRakHooks);
}

void TagsModule::SetBinderModule(BinderModule* binderModule) {
    impl_->SetBinderModule(binderModule);
}

void TagsModule::SetNotificationManager(NotificationManager* notificationManager) {
    impl_->SetNotificationManager(notificationManager);
}

void TagsModule::SetArizonaCefDialogs(ArizonaCefDialogs* arizonaCefDialogs) {
    impl_->SetArizonaCefDialogs(arizonaCefDialogs);
}

void TagsModule::PushContext(const EvaluationContext& context) const {
    impl_->PushContext(context);
}

void TagsModule::PopContext() const {
    impl_->PopContext();
}

void TagsModule::ResetBindExecution(std::uint64_t runtimeId) {
    impl_->ResetBindExecution(runtimeId);
}

bool TagsModule::HasPendingBindWait(std::uint64_t runtimeId) const {
    return impl_->HasPendingBindWait(runtimeId);
}

std::optional<int> TagsModule::ConsumePendingBindDelayOverride(std::uint64_t runtimeId) const {
    return impl_->ConsumePendingBindDelayOverride(runtimeId);
}

bool TagsModule::ConsumeCurrentDispatchBlocked(std::uint64_t runtimeId) const {
    return impl_->ConsumeCurrentDispatchBlocked(runtimeId);
}

bool TagsModule::ConsumeCurrentDispatchSkipped(std::uint64_t runtimeId) const {
    return impl_->ConsumeCurrentDispatchSkipped(runtimeId);
}

bool TagsModule::ConsumeCurrentDispatchSkipIfEmpty(std::uint64_t runtimeId) const {
    return impl_->ConsumeCurrentDispatchSkipIfEmpty(runtimeId);
}

void TagsModule::Tick(bool sampReady) {
    impl_->Tick(sampReady);
}

void TagsModule::ObserveWindowInput(
    unsigned int message,
    std::uintptr_t wparam,
    std::intptr_t lparam,
    bool foreground) {
    impl_->ObserveWindowInput(message, wparam, lparam, foreground);
}

void TagsModule::SetManualTargetId(int playerId, const void* currentAimPed) {
    impl_->SetManualTargetId(playerId, currentAimPed);
}

bool TagsModule::ExpandExternalTagsEnabled() const {
    return impl_->ExpandExternalTagsEnabled();
}

void TagsModule::SetExpandExternalTagsEnabled(bool enabled) {
    impl_->SetExpandExternalTagsEnabled(enabled);
}

bool TagsModule::ProcessHookText(std::string& text, ExternalTextPath path, bool external) const {
    return impl_->ProcessHookText(text, path, external);
}

bool TagsModule::IsMiscHomePage() const {
    return impl_->IsMiscHomePage();
}

void TagsModule::DrawMiscTab() {
    impl_->DrawMiscTab();
}

std::string TagsModule::ExpandText(std::string_view text) const {
    return impl_->ExpandText(text);
}

std::string TagsModule::ExpandText(std::string_view text, const EvaluationContext& context) const {
    return impl_->ExpandText(text, context);
}

TagsModule::ExpandedText TagsModule::ExpandTextWithCursorIntents(std::string_view text) const {
    return impl_->ExpandTextWithCursorIntents(text);
}

TagsModule::ExpandedText TagsModule::ExpandTextWithCursorIntents(
    std::string_view text,
    const EvaluationContext& context) const {
    return impl_->ExpandTextWithCursorIntents(text, context);
}

TagsModule::DialogInputSetResult TagsModule::SetActiveDialogInputTextAuto(
    std::string_view text,
    const CursorIntents* cursorIntents,
    bool alreadyDecoded) const {
    return impl_->SetActiveDialogInputTextAuto(text, cursorIntents, alreadyDecoded);
}

std::string TagsModule::ExpandHudText(std::string_view text) const {
    return impl_->ExpandHudText(text);
}

const std::vector<TagsModule::CatalogEntry>& TagsModule::CatalogEntries() const {
    return impl_->CatalogEntries();
}

variables_picker::Category TagsModule::ToPickerCategory(CatalogCategory category) {
    switch (category) {
    case CatalogCategory::Player:
        return variables_picker::Category::Player;
    case CatalogCategory::Target:
        return variables_picker::Category::Target;
    case CatalogCategory::Vehicle:
        return variables_picker::Category::Vehicle;
    case CatalogCategory::World:
        return variables_picker::Category::World;
    case CatalogCategory::Time:
        return variables_picker::Category::Time;
    case CatalogCategory::SampDialog:
        return variables_picker::Category::SampDialog;
    case CatalogCategory::Arizona:
        return variables_picker::Category::Arizona;
    case CatalogCategory::Binder:
        return variables_picker::Category::Binder;
    case CatalogCategory::Actions:
        return variables_picker::Category::Actions;
    case CatalogCategory::Custom:
        return variables_picker::Category::Custom;
    case CatalogCategory::Text:
    default:
        return variables_picker::Category::Text;
    }
}

const std::vector<std::pair<std::string, std::string>>& TagsModule::CustomVariables() const {
    return impl_->CustomVariables();
}

const std::vector<TagsModule::VirtualKeyPickerEntry>& TagsModule::VirtualKeyPickerEntries() const {
    return impl_->VirtualKeyPickerEntries();
}

std::string TagsModule::MakeKeyEmulateToken(unsigned int keyCode) {
    return Impl::MakeKeyEmulateToken(keyCode);
}

void TagsModule::OpenKeyEmulatePicker() {
    impl_->OpenKeyEmulatePicker();
}

void TagsModule::OpenDialogItemPicker() {
    impl_->OpenDialogItemPicker();
}

void TagsModule::OpenArizonaDialogItemPicker() {
    impl_->OpenArizonaDialogItemPicker();
}

void TagsModule::OpenSampDialogTextPicker() {
    impl_->OpenSampDialogTextPicker();
}

void TagsModule::OpenArizonaDialogTextPicker() {
    impl_->OpenArizonaDialogTextPicker();
}

void TagsModule::OpenBindSelectorBuilder(std::string_view action) {
    impl_->OpenBindSelectorBuilder(action);
}

void TagsModule::OpenWaitIfBuilder() {
    impl_->OpenWaitIfBuilder();
}

void TagsModule::DrawVariableHelperPopups(std::function<void(std::string_view)> tokenAction) {
    impl_->DrawVariableHelperPopups(std::move(tokenAction));
}

std::vector<variables_picker::Entry> TagsModule::BuildVariablePickerEntriesForInsert() const {
    return impl_->BuildVariablePickerEntriesForInsert();
}

void TagsModule::HandleVariablePickerUtilityRequest(const variables_picker::Request& request) {
    impl_->HandleVariablePickerUtilityRequest(request);
}
