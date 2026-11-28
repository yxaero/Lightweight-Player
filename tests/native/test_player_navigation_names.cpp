#include "player/navigation.hpp"

#include <algorithm>
#include <iostream>
#include <random>

int main() {
    unsigned failures = 0;
    const auto check = [&](bool condition, const char *message) {
        if (!condition && failures++ < 8)
            std::cerr << message << '\n';
    };
    for (auto name : {L"a.MP4",
                      L"a.mKv",
                      L"a.mov",
                      L"a.mxf",
                      L"a.avi",
                      L"a.webm",
                      L"a.m4v",
                      L"a.mts",
                      L"a.m2ts",
                      L"a.ts",
                      L"a.wmv",
                      L"a.mpg",
                      L"a.mpeg",
                      L"a.Mp3",
                      L"a.m4a",
                      L"a.wav",
                      L"a.flac",
                      L"a.aac",
                      L"a.ogg",
                      L"a.opus",
                      L"C02S03.MP4",
                      L"C12345S03.mp4",
                      L"c0002s04.mp4",
                      L"C0002S03.mov",
                      L"C0002S03-edit.mp4",
                      L"abcS03.mp4",
                      L"C000aS03.mp4",
                      L"\u7d20\u6750.MXF",
                      L".MP4"})
        check(lp::navigationMediaName(name), "eligible extension or proxy near-match lost");
    for (auto name : {L"", L".", L"no extension", L"a.mp4.exe", L"a.M01.XML", L"C0002S03.MP4",
                      L"c0002s03.mP4", L"a.mp4."})
        check(!lp::navigationMediaName(name), "unsupported entry included");

    using Names = std::vector<std::wstring>;
    const Names expected{L"C2.mp4",
                         L"c2.mp4",
                         L"C002.mp4",
                         L"C10.mp4",
                         L"C99999999999999999999.mp4",
                         L"C100000000000000000000.mp4",
                         L"\u4e2d2.mp4",
                         L"\u4e2d10.mp4"};
    auto shuffled = expected;
    std::mt19937 random(0x4e4156);
    for (unsigned i = 0; i < 40; ++i) {
        std::shuffle(shuffled.begin(), shuffled.end(), random);
        std::sort(shuffled.begin(), shuffled.end(), lp::naturalNameLess);
        check(shuffled == expected, "natural ordering, deterministic ties or Unicode preservation");
    }
    check(lp::naturalNameLess(L"c002_2.mov", L"C2_10.mov"), "padding preempted another numeric field");
    check(lp::naturalNameLess(L"c0.mov", L"c000.mov"), "all-zero tie");

    // Verify strict ordering over arbitrary digit boundaries, punctuation, case, and multiple numeric runs.
    constexpr std::wstring_view alphabet = L"aAZz01239._-\u4e2d";
    Names corpus{L"", L"0", L"00", L"a", L"A", L"9z", L"99Z", L"00.9", L"0.09"};
    for (int i = 0; i < 70; ++i) {
        std::wstring name;
        const auto length = random() % 14;
        for (unsigned j = 0; j < length; ++j)
            name += alphabet[random() % alphabet.size()];
        corpus.emplace_back(std::move(name));
    }
    std::sort(corpus.begin(), corpus.end(), lp::naturalNameLess);
    for (size_t i = 0; i < corpus.size(); ++i) {
        for (size_t j = i; j < corpus.size(); ++j) {
            check(!lp::naturalNameLess(corpus[j], corpus[i]), "reverse or reflexive comparator ordering");
            check(lp::naturalNameLess(corpus[i], corpus[j]) == (corpus[i] != corpus[j]),
                  "distinct filenames must have a total order");
        }
    }
    return failures ? 1 : 0;
}
