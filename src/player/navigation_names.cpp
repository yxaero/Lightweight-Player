#include "navigation.hpp"

#include <algorithm>

namespace lp {
namespace {
constexpr wchar_t lower(wchar_t c) {
    return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
}
constexpr bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool equalAscii(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
                                              [](wchar_t x, wchar_t y) { return lower(x) == lower(y); });
}
struct NumberRun {
    std::wstring_view significant;
    size_t end;
};
NumberRun number(std::wstring_view name, size_t start) {
    auto end = start + 1;
    while (end < name.size() && digit(name[end]))
        ++end;
    while (start < end && name[start] == L'0')
        ++start;
    return {name.substr(start, end - start), end};
}
} // namespace

bool selectedMediaName(std::wstring_view name) {
    const auto dot = name.rfind(L'.');
    if (dot == name.npos)
        return false;
    const auto ext = name.substr(dot);
    constexpr std::wstring_view patterns(mediaDialogFilter + std::wstring_view(mediaDialogFilter).size() + 1);
    std::wstring_view remaining = patterns;
    while (!remaining.empty()) {
        const auto split = remaining.find(L';');
        if (equalAscii(remaining.substr(0, split).substr(1), ext))
            return true;
        if (split == remaining.npos)
            break;
        remaining.remove_prefix(split + 1);
    }
    return false;
}

bool navigationMediaName(std::wstring_view name) {
    // Folder discovery suppresses Sony proxy siblings. A user can explicitly choose one.
    if (name.rfind(L'.') == 8 && lower(name.front()) == L'c' && equalAscii(name.substr(5), L"s03.mp4") &&
        std::all_of(name.begin() + 1, name.begin() + 5, digit))
        return false;
    return selectedMediaName(name);
}

bool naturalNameLess(std::wstring_view a, std::wstring_view b) {
    size_t i = 0, j = 0;
    int paddingTie = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            const auto x = number(a, i), y = number(b, j);
            if (x.significant.size() != y.significant.size())
                return x.significant.size() < y.significant.size();
            if (x.significant != y.significant)
                return x.significant < y.significant;
            if (paddingTie == 0 && x.end - i != y.end - j)
                paddingTie = x.end - i < y.end - j ? -1 : 1;
            i = x.end;
            j = y.end;
        } else {
            const auto x = lower(a[i++]), y = lower(b[j++]);
            if (x != y)
                return x < y;
        }
    }
    if (i != a.size() || j != b.size())
        return i == a.size();
    return paddingTie == 0 ? a < b : paddingTie < 0;
}
} // namespace lp
