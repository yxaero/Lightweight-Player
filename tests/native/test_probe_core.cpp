#include "probe_report.hpp"

int main() {
    using namespace probe;
    if (dimension("") || dimension("-1") || dimension("640x") || dimension("0") || dimension("16385") ||
        dimension("99999999999999") || dimension("384") != 384)
        return 1;
    if (hex32(0x89abcdefu) != "89abcdef" || hex32(7) != "00000007")
        return 2;
    if (format_result(0, false).at("supported") != false || format_result(0, true).at("supported") != true)
        return 3;
    const auto failed = format_result(-2147024809, true);
    if (!failed.at("supported").is_null() || failed.at("hresult") != "0x80070057")
        return 4;
    return 0;
}
