// Everything Mixbar says to the user, in English and in Simplified Chinese, looked up by an identifier in the language
// of the moment (core/language.h). Both texts of every string are on one line of core/strings.inc, English first.
//
//   Tr(Str::NothingPlaying)               "Nothing playing"                       「无媒体播放」
//   Tr(Str::SettingsBrokenAt, 3)          "settings.json has an error on line 3"  「settings.json 第 3 行有错误」
//   Tr(Str::WaitingFor, L"Notepad")       "Waiting for Notepad to play"           「等待 Notepad 播放」
//
// A text that carries numbers or names has {0}, {1} … where they go, so that each language puts them in the order it
// needs; nothing is put together from pieces. In the Chinese texts a name of Latin letters gets a space where it meets a
// Chinese character, as Chinese is written.
#pragma once

#include <concepts>
#include <initializer_list>
#include <string>
#include <string_view>

#include "core/language.h"

namespace mixbar {

enum class Str : unsigned short {
#define MIXBAR_STR(id, english, chinese) id,
#include "core/strings.inc"
#undef MIXBAR_STR
    Count
};

// The text in the language of the moment.
const std::wstring& Tr(Str id);
// In this language, whatever the moment's is.
const std::wstring& TrIn(Language language, Str id);
// The identifier as it is written in strings.inc, for tests.
const wchar_t* NameOf(Str id);

// Puts the pieces where {0}, {1} … are. In a Chinese text, a piece that begins or ends with a Latin letter or a digit
// gets a space between it and a Chinese character next to it. A placeholder without a piece stays as it is.
std::wstring Fill(std::wstring_view text, std::initializer_list<std::wstring> pieces, Language language);

namespace tr_detail {
inline std::wstring Piece(std::wstring_view text) { return std::wstring(text); }
inline std::wstring Piece(const std::wstring& text) { return text; }
inline std::wstring Piece(const wchar_t* text) { return text; }
template <std::integral N>
    requires(!std::same_as<N, wchar_t> && !std::same_as<N, bool>)
std::wstring Piece(N number) {
    return std::to_wstring(number);
}
}  // namespace tr_detail

// The text with its numbers and names, in the language of the moment.
template <class... Pieces>
    requires(sizeof...(Pieces) > 0)
std::wstring Tr(Str id, const Pieces&... pieces) {
    return Fill(Tr(id), {tr_detail::Piece(pieces)...}, CurrentLanguage());
}

// The same in this language.
template <class... Pieces>
    requires(sizeof...(Pieces) > 0)
std::wstring TrIn(Language language, Str id, const Pieces&... pieces) {
    return Fill(TrIn(language, id), {tr_detail::Piece(pieces)...}, language);
}

}  // namespace mixbar
