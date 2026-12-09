#include "clipboard_address.hpp"

#include <algorithm>
#include <cwchar>
#include <string_view>

namespace lp::ui {
std::wstring readClipboardAddress(DWORD selectedSequence) {
    if (!OpenClipboard(nullptr))
        return {};
    struct Close {
        ~Close() { CloseClipboard(); }
    } close;
    if (GetClipboardSequenceNumber() != selectedSequence || !IsClipboardFormatAvailable(CF_UNICODETEXT))
        return {};
    const auto data = GetClipboardData(CF_UNICODETEXT);
    if (!data)
        return {};
    const auto count = std::min<size_t>(GlobalSize(data) / sizeof(wchar_t), addressLimit + 1);
    const auto *text = static_cast<const wchar_t *>(GlobalLock(data));
    if (!text)
        return {};
    struct Unlock {
        HGLOBAL data;
        ~Unlock() { GlobalUnlock(data); }
    } unlock{data};
    const auto *end = std::wmemchr(text, L'\0', count);
    if (!end)
        return {};
    std::wstring_view address(text, static_cast<size_t>(end - text));
    // Trim ASCII whitespace and the invisible characters that commonly surround copied links. Any left
    // inside the address fail URL validation.
    const auto padding = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || invisibleAddressCharacter(c);
    };
    while (!address.empty() && padding(address.front()))
        address.remove_prefix(1);
    while (!address.empty() && padding(address.back()))
        address.remove_suffix(1);
    if (address.empty())
        return {};
    if (address.find_first_of(L"\r\n") != address.npos)
        return {};
    return std::wstring(address);
}
} // namespace lp::ui
