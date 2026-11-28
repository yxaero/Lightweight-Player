#pragma once
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace probe {
using Json = nlohmann::json;

inline std::string hex32(std::uint32_t value) {
    std::ostringstream output;
    output << std::hex << std::setfill('0') << std::setw(8) << value;
    return output.str();
}

inline std::optional<unsigned> dimension(std::string_view text) {
    unsigned value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0 || value > 16384)
        return {};
    return value;
}

inline Json format_result(std::int32_t hr, bool supported) {
    return {{"hresult", "0x" + hex32(static_cast<std::uint32_t>(hr))},
            {"supported", hr < 0 ? Json(nullptr) : Json(supported)}};
}
} // namespace probe
