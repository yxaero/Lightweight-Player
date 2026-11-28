#pragma once

#include <cmath>
#include <nlohmann/json.hpp>
#include <string>

namespace lp {
// mpv supplies transfer and primaries names for both video-params and video-target-params.
inline std::wstring videoSignalLabel(const nlohmann::json &params) {
    const auto name = [&](const char *key) -> std::wstring {
        const auto field = params.find(key);
        if (field == params.end() || !field->is_string())
            return {};
        const auto &value = field->get_ref<const std::string &>();
        if (value.size() > 64 ||
            value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") !=
                value.npos)
            return {};
        return {value.begin(), value.end()};
    };
    auto transfer = name("gamma");
    if (transfer == L"pq")
        transfer = L"PQ";
    else if (transfer == L"hlg")
        transfer = L"HLG";
    const auto primaries = name("primaries");
    std::wstring text = transfer;
    if (!primaries.empty())
        text += (text.empty() ? L"Primaries " : L" · ") + primaries;
    const auto luma = params.find("max-luma");
    if (transfer == L"PQ" && luma != params.end() && luma->is_number()) {
        const auto peak = luma->get<double>();
        if (peak > 0 && peak <= 10000)
            text += L" · reported peak " + std::to_wstring(std::lround(peak)) + L" nits";
    }
    return text;
}
} // namespace lp
