#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *, size_t);

int main() {
    const std::array<std::string, 8> seeds{
        R"({"schemaVersion":2,"preset":"player","overrides":{}})",
        R"({"schemaVersion":2,"preset":"editor","overrides":{"capture.file.clean":["F8","Ctrl+Q"]}})",
        R"({"schemaVersion":2,"preset":"player","overrides":{"capture.file.clean":["PageDown","Ctrl+Shift+O"]}})",
        R"({"schemaVersion":2,"preset":"player","overrides":{"media.next":["I","Shift+O","Ctrl+L"]}})",
        R"({"schemaVersion":2,"preset":"editor","overrides":{"range.set_in":["A"],"loop.ab.set_start":["A"]}})",
        R"({"schemaVersion":2,"preset":"player","overrides":{"shuttle.stop":[],"future.key":["Ctrl+P"]}})",
        R"({"schemaVersion":2,"preset":"player","overrides":{"view.reset":["Ctrl+Alt+Tab"]}})",
        R"({"schemaVersion":2,"preset":"editor","overrides":{"subtitle.delay.earlier":["Ctrl+VK_OEM_4"]}})"};
    std::mt19937 generator(20261126);
    const auto end = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    uint64_t inputs{};
    do {
        std::string value = seeds[generator() % seeds.size()];
        const unsigned changes = 1 + generator() % 12;
        for (unsigned i = 0; i < changes; ++i) {
            auto pos = generator() % (value.size() + 1);
            switch (generator() % 6) {
            case 0:
                value.insert(pos, 1, static_cast<char>(generator()));
                break;
            case 1:
                value.erase(pos, generator() % 12);
                break;
            case 2:
                value.insert(pos, value.substr(pos, generator() % 30));
                break;
            case 3:
                value.insert(pos, generator() % 24, (generator() & 1) ? '[' : '{');
                break;
            case 4:
                value.insert(pos, (generator() & 1) ? "\\uD800" : "Ctrl+");
                break;
            case 5:
                if (pos < value.size())
                    value[pos] ^= static_cast<char>(1u << (generator() % 8));
                break;
            }
        }
        LLVMFuzzerTestOneInput(reinterpret_cast<const uint8_t *>(value.data()), value.size());
        ++inputs;
    } while (std::chrono::steady_clock::now() < end);
    std::cout << "Checked " << inputs
              << " generated and mutated shortcut profiles in 300 seconds. Seed 20261126.\n";
}
