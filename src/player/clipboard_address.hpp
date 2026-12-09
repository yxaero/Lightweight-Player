#pragma once

#include <string>
#include <windows.h>

namespace lp::ui {
inline constexpr int addressLimit = 8192;

// Characters that copy along with web, Office or chat text but cannot belong to a stream address:
// Unicode space separators other than the ASCII space, zero-width and joiner characters, direction
// marks and embeddings, the soft hyphen and the byte-order mark.
constexpr bool invisibleAddressCharacter(wchar_t c) {
    return c == 0x00A0 || c == 0x00AD || c == 0x061C || c == 0x1680 || c == 0x180E ||
           (c >= 0x2000 && c <= 0x200F) || (c >= 0x202A && c <= 0x202F) || (c >= 0x205F && c <= 0x2064) ||
           (c >= 0x2066 && c <= 0x206F) || c == 0x3000 || c == 0xFEFF;
}

// Call from a worker only after an explicit paste action. Returns an empty string if the selected
// clipboard contents changed, are unavailable, or do not contain a single bounded line of text.
std::wstring readClipboardAddress(DWORD selectedSequence);
} // namespace lp::ui
