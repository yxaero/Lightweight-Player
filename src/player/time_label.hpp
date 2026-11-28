#pragma once

#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>

namespace lp::ui {
inline std::wstring timeLabel(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 1.0e10)
        return L"—";
    const auto ms = static_cast<int64_t>(std::llround(seconds * 1000));
    const auto total = ms / 1000;
    wchar_t label[32]{};
    if (total >= 3600)
        std::swprintf(label, 32, L"%lld:%02lld:%02lld.%03lld", total / 3600, total / 60 % 60, total % 60,
                      ms % 1000);
    else
        std::swprintf(label, 32, L"%02lld:%02lld.%03lld", total / 60, total % 60, ms % 1000);
    return label;
}
} // namespace lp::ui
