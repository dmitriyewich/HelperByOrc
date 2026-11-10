#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <string>
#include <string_view>

namespace textencoding {

enum class EncodingGuess {
    Empty,
    Ascii,
    Utf8,
    Cp1251,
};

EncodingGuess Detect(std::string_view text);
bool IsUtf8(std::string_view text);
bool IsAscii(std::string_view text);
bool IsSampColorName(std::string_view text);
std::wstring FoldUtf8(std::string_view text);

std::string AnsiToUtf8(std::string_view text, unsigned int codePage);
std::string Utf8ToAnsi(std::string_view text, unsigned int codePage);

std::string GameToUtf8(std::string_view text);
std::string Utf8ToGame(std::string_view text);
std::string GxtToUtf8(std::string_view text);
bool WriteClipboardText(std::string_view text, HWND owner, bool allowCp1251 = false);

} // namespace textencoding
