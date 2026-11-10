#pragma once

#include <d3d9.h>
#include <imgui.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class MarkupRenderer {
public:
    struct DrawOptions {
        bool wrapText = true;
        float fontDirectiveScale = 1.0f;
        int highlightLine = -1;
        int scrollToLine = -1;
    };

    struct DrawStats {
        int totalLines = 0;
        int drawnLines = 0;
        int skippedLines = 0;
        int cachedLines = 0;
    };

    struct ImageTexture {
        ImTextureID textureId = 0;
        int width = 0;
        int height = 0;
    };

    struct PlainLine {
        int sourceLine = 0;
        std::string text;
    };

    MarkupRenderer();
    ~MarkupRenderer();

    MarkupRenderer(const MarkupRenderer&) = delete;
    MarkupRenderer& operator=(const MarkupRenderer&) = delete;
    MarkupRenderer(MarkupRenderer&&) noexcept;
    MarkupRenderer& operator=(MarkupRenderer&&) noexcept;

    void ReleaseDeviceResources();
    void DrawText(std::string_view text, IDirect3DDevice9* device, const std::filesystem::path& imageRoot);
    void DrawText(
        std::string_view text,
        IDirect3DDevice9* device,
        const std::filesystem::path& imageRoot,
        const DrawOptions& options);
    DrawStats LastDrawStats() const;
    bool ResolveImageTexture(
        std::string_view source,
        IDirect3DDevice9* device,
        const std::filesystem::path& imageRoot,
        ImageTexture& out);

    static std::vector<PlainLine> PlainLines(std::string_view text);
    static std::string StripMarkup(std::string_view text);
    static bool IsSafeRelativeAssetPath(std::string_view path);
    static std::wstring Utf8ToWide(std::string_view text);
    static std::string WideToUtf8(std::wstring_view text);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
