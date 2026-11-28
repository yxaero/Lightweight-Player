#include "player/direct_url_prefix.hpp"
#include "player/local_file.hpp"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using Data = std::vector<uint8_t>;
using lp::mp4::tag;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void word(Data &out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<uint8_t>(value >> shift));
}
void block(Data &out, uint32_t type, uint32_t body, bool large) {
    word(out, large ? 1 : 8 + body);
    word(out, type);
    if (large) {
        word(out, 0);
        word(out, body + 16);
    }
    out.resize(out.size() + body);
}
lp::local::Handle scratch() {
    GUID guid{};
    wchar_t name[40]{};
    check(SUCCEEDED(CoCreateGuid(&guid)) && StringFromGUID2(guid, name, 40), "fixture id");
    const auto path = std::filesystem::temp_directory_path() / (std::wstring(L"lp-layout-") + name + L".tmp");
    lp::local::Handle file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    check(bool(file), "fixture open");
    return file;
}
enum class Result { Ready, Waiting, Rejected };
Result inspect(HANDLE file, uint64_t stored, uint64_t total, uint64_t expectedPayload, bool knownLayout) {
    try {
        auto result = lp::direct_prefix::locate(file, stored, total, [] { return false; });
        if (result.payload) {
            check(!result.next && result.payload <= stored && result.payload < total &&
                      (!knownLayout || result.payload == expectedPayload),
                  "layout payload frontier");
            return Result::Ready;
        }
        check(result.next > stored && result.next <= total, "layout read frontier");
        return Result::Waiting;
    } catch (const lp::mp4::Unsupported &) {
        return Result::Rejected;
    }
}
void exercise(unsigned seconds) {
    auto file = scratch();
    std::mt19937 random(42179);
    uint64_t iterations = 0, ready = 0, waiting = 0;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    do {
        const auto variant = iterations % 12;
        Data bytes;
        block(bytes, variant == 5 ? tag("mdat") : tag("ftyp"), 8, random() % 2);
        const auto fillers = variant == 9 ? 129u : random() % 3;
        for (uint32_t i = 0; i < fillers; ++i)
            block(bytes, tag("free"), random() % 8, random() % 2);
        block(bytes, variant == 6 ? tag("xxxx") : tag("moov"), 1 + random() % 24, random() % 2);
        if (variant == 4)
            block(bytes, tag("moov"), 4, false);
        const uint32_t payload = 1 + random() % 65536;
        const bool extended = variant == 7 || (variant != 8 && random() % 2);
        const uint32_t mediaSize = (extended ? 16 : 8) + payload;
        const auto fieldSize = mediaSize + (variant == 2 ? 1u : 0u);
        word(bytes, extended ? 1 : variant == 8 ? 0 : fieldSize);
        word(bytes, tag("mdat"));
        if (extended) {
            word(bytes, variant == 7 ? 1 : 0);
            word(bytes, fieldSize);
        }
        auto total = bytes.size() + payload + (variant == 3 ? 8u : 0u);
        if (variant == 10)
            total = 1 + random() % 7;
        if (variant == 11)
            bytes[random() % bytes.size()] ^= static_cast<uint8_t>(1u << (random() % 8));
        const auto stored = variant == 1 ? random() % bytes.size() : bytes.size();
        LARGE_INTEGER zero{};
        DWORD count{};
        check(SetFilePointerEx(file.get(), zero, nullptr, FILE_BEGIN) &&
                  WriteFile(file.get(), bytes.data(), static_cast<DWORD>(stored), &count, nullptr) &&
                  count == stored && SetEndOfFile(file.get()),
              "fixture write");
        const auto outcome = inspect(file.get(), stored, total, bytes.size(), variant != 11);
        if (variant == 0 || variant == 8)
            check(outcome == Result::Ready, "valid layout rejected");
        else if (variant == 1)
            check(outcome == Result::Waiting, "incomplete layout opened");
        else if (variant != 11)
            check(outcome == Result::Rejected, "ineligible layout opened");
        ready += outcome == Result::Ready;
        waiting += outcome == Result::Waiting;
        ++iterations;
    } while (iterations < 120 || std::chrono::steady_clock::now() < until);
    std::cout << "Incremental header mutations " << iterations << ", ready " << ready << ", waiting "
              << waiting << ", rejected " << (iterations - ready - waiting) << ", seed 42179\n";
}
} // namespace
int main(int argc, char **argv) {
    try {
        exercise(argc == 2 ? std::min(600u, static_cast<unsigned>(std::stoul(argv[1]))) : 0);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
