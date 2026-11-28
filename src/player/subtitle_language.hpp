#pragma once

// Preferred subtitle language: validation, ISO 639-1/639-2 equivalents, the runtime's slang value
// and exact sidecar names. Pure functions; no filesystem access.
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace lp::subtitles {

// Lowercase BCP 47-style tag of letters, digits and hyphens. Anything else is rejected, so a value can
// be placed in a runtime option or a file name without escaping.
inline std::wstring normalizeLanguage(std::wstring_view tag) {
    if (tag.empty() || tag.size() > 16)
        return {};
    std::wstring out;
    for (wchar_t c : tag) {
        if (c >= L'A' && c <= L'Z')
            c = static_cast<wchar_t>(c - L'A' + L'a');
        else if (c == L'_')
            c = L'-';
        if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-'))
            return {};
        out += c;
    }
    if (out.front() == L'-' || out.back() == L'-')
        return {};
    return out;
}

struct LanguageCodes {
    std::wstring_view two, bibliographic, terminology;
};
// Common subtitle languages. Unlisted codes still match themselves.
inline constexpr std::array<LanguageCodes, 30> languageTable{{
    {L"ar", L"ara", L"ara"}, {L"cs", L"cze", L"ces"}, {L"da", L"dan", L"dan"}, {L"de", L"ger", L"deu"},
    {L"el", L"gre", L"ell"}, {L"en", L"eng", L"eng"}, {L"es", L"spa", L"spa"}, {L"fa", L"per", L"fas"},
    {L"fi", L"fin", L"fin"}, {L"fr", L"fre", L"fra"}, {L"he", L"heb", L"heb"}, {L"hi", L"hin", L"hin"},
    {L"hu", L"hun", L"hun"}, {L"id", L"ind", L"ind"}, {L"it", L"ita", L"ita"}, {L"ja", L"jpn", L"jpn"},
    {L"ko", L"kor", L"kor"}, {L"ms", L"may", L"msa"}, {L"nl", L"dut", L"nld"}, {L"no", L"nor", L"nor"},
    {L"pl", L"pol", L"pol"}, {L"pt", L"por", L"por"}, {L"ro", L"rum", L"ron"}, {L"ru", L"rus", L"rus"},
    {L"sv", L"swe", L"swe"}, {L"th", L"tha", L"tha"}, {L"tr", L"tur", L"tur"}, {L"uk", L"ukr", L"ukr"},
    {L"vi", L"vie", L"vie"}, {L"zh", L"chi", L"zho"},
}};

// The primary subtag ("en" from "en-us"), or empty for an invalid tag.
inline std::wstring primaryLanguage(std::wstring_view tag) {
    auto code = normalizeLanguage(tag);
    return code.substr(0, code.find(L'-'));
}

// Two-letter form when known (for display names), otherwise the primary subtag.
inline std::wstring shortLanguage(std::wstring_view tag) {
    const auto primary = primaryLanguage(tag);
    for (const auto &row : languageTable)
        if (primary == row.two || primary == row.bibliographic || primary == row.terminology)
            return std::wstring(row.two);
    return primary;
}

// The full tag first, then its primary subtag and known ISO 639 equivalents, without duplicates.
inline std::vector<std::wstring> languageAliases(std::wstring_view tag) {
    std::vector<std::wstring> out;
    const auto add = [&out](std::wstring_view code) {
        if (!code.empty() && std::find(out.begin(), out.end(), code) == out.end())
            out.emplace_back(code);
    };
    const auto code = normalizeLanguage(tag);
    if (code.empty())
        return out;
    add(code);
    const auto primary = primaryLanguage(code);
    add(primary);
    for (const auto &row : languageTable)
        if (primary == row.two || primary == row.bibliographic || primary == row.terminology) {
            add(row.two);
            add(row.bibliographic);
            add(row.terminology);
        }
    return out;
}

inline bool languageMatches(std::wstring_view trackLanguage, std::wstring_view preferred) {
    const auto track = primaryLanguage(trackLanguage);
    if (track.empty())
        return false;
    const auto aliases = languageAliases(preferred);
    return std::find(aliases.begin(), aliases.end(), track) != aliases.end();
}

// Value for the runtime's slang option: comma-separated aliases. Empty means the file's own default.
inline std::wstring slangValue(std::wstring_view preferred) {
    std::wstring out;
    for (const auto &alias : languageAliases(preferred))
        out += (out.empty() ? L"" : L",") + alias;
    return out;
}

// Sidecar file names to try, in order: "<stem>.<alias>.srt" for each alias, then "<stem>.srt".
inline std::vector<std::wstring> sidecarNames(std::wstring_view stem, std::wstring_view preferred) {
    std::vector<std::wstring> out;
    if (stem.empty())
        return out;
    for (const auto &alias : languageAliases(preferred))
        out.push_back(std::wstring(stem) + L"." + alias + L".srt");
    out.push_back(std::wstring(stem) + L".srt");
    return out;
}

} // namespace lp::subtitles
