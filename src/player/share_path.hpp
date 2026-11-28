#pragma once

#include <string_view>

namespace lp {
// Only the conventional Windows disk-share spelling may reach the SMB media route.
// In particular, do not interpret a URL, a device namespace, a pipe or an alternate stream as media.
inline bool shareMediaPath(std::wstring_view path) {
    if (path.size() > 32767 || !path.starts_with(L"\\\\") || path.find_first_of(L"/:\"<>|?*") != path.npos)
        return false;
    auto rest = path.substr(2);
    unsigned index = 0;
    for (;;) {
        auto end = rest.find(L'\\');
        const auto part = rest.substr(0, end);
        if (part.empty() || part.back() == L'.' || part.back() == L' ')
            return false;
        for (wchar_t c : part)
            if (c < 32)
                return false;
        if (index == 0 && part.find(L'@') != part.npos)
            return false; // WebDAV redirector syntax is not a Windows disk share.
        if (index == 1) {
            const auto equal = [&](std::wstring_view lower) {
                if (part.size() != lower.size())
                    return false;
                for (size_t i = 0; i < lower.size(); ++i) {
                    wchar_t c = part[i];
                    if ((c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c) != lower[i])
                        return false;
                }
                return true;
            };
            if (equal(L"ipc$") || equal(L"pipe") || equal(L"mailslot") || equal(L"davwwwroot"))
                return false;
        }
        if (end == rest.npos)
            return index >= 2;
        ++index;
        rest.remove_prefix(end + 1);
    }
}
} // namespace lp
