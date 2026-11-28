// Preferred subtitle language helpers, track language metadata and exact sidecar discovery.
#include "player/audio_controls.hpp"
#include "player/local_file.hpp"
#include "player/subtitle_language.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char *name) {
    if (!value) {
        ++failures;
        std::cerr << name << '\n';
    }
}
std::wstring ascii(const nlohmann::json &value) {
    if (!value.is_string())
        return {};
    const auto &text = value.get_ref<const std::string &>();
    return {text.begin(), text.end()};
}
void write(const std::filesystem::path &path, const char *text) {
    std::ofstream(path, std::ios::binary) << text;
}
} // namespace

int main() {
    using namespace lp::subtitles;
    check(normalizeLanguage(L"EN_us") == L"en-us" && normalizeLanguage(L"jpn") == L"jpn", "tags normalize");
    for (const wchar_t *bad :
         {L"", L"en us", L"..\\x", L"en.srt", L"-en", L"en-", L"a/b", L"abcdefghijklmnopq"})
        check(normalizeLanguage(bad).empty(), "unsafe or malformed tag rejected");
    check(languageAliases(L"en-US") == std::vector<std::wstring>{L"en-us", L"en", L"eng"}, "English aliases");
    check(languageAliases(L"chi") == std::vector<std::wstring>{L"chi", L"zh", L"zho"}, "Chinese aliases");
    check(languageAliases(L"tlh") == std::vector<std::wstring>{L"tlh"}, "unlisted code matches itself");
    check(languageAliases(L"x y").empty() && slangValue(L"").empty(), "no preference, no aliases");
    check(slangValue(L"ja") == L"ja,jpn", "runtime slang value");
    check(languageMatches(L"jpn", L"ja") && languageMatches(L"ger", L"de") &&
              languageMatches(L"en-GB", L"eng") && !languageMatches(L"fra", L"en") &&
              !languageMatches(L"", L"en") && !languageMatches(L"en", L""),
          "track matching uses ISO 639 equivalents");
    check(shortLanguage(L"fre") == L"fr" && shortLanguage(L"pt-BR") == L"pt" &&
              shortLanguage(L"tlh") == L"tlh",
          "display code");
    check(sidecarNames(L"C:\\v\\movie", L"en") ==
              std::vector<std::wstring>{L"C:\\v\\movie.en.srt", L"C:\\v\\movie.eng.srt", L"C:\\v\\movie.srt"},
          "language sidecar names come first");
    check(sidecarNames(L"C:\\v\\movie", L"") == std::vector<std::wstring>{L"C:\\v\\movie.srt"},
          "without a preference only the exact name is tried");

    // Track metadata: language, image and forced labels.
    lp::PlayerState state;
    lp::readMediaTracks(state, nlohmann::json::parse(R"([
        {"type":"sub","id":1,"codec":"hdmv_pgs_subtitle","lang":"JPN","forced":true},
        {"type":"sub","id":2,"codec":"subrip","lang":"en us"},
        {"type":"sub","id":3,"codec":"dvd_subtitle","forced":"yes"}])"),
                        ascii);
    check(state.subtitles.size() == 3 && state.subtitles[0].language == L"jpn" &&
              state.subtitles[0].label == L"Track 1 \u00b7 JPN \u00b7 image \u00b7 forced" &&
              !state.subtitles[0].textSubtitle,
          "image track keeps its language and is labelled");
    check(state.subtitles[1].language.empty() && state.subtitles[1].textSubtitle,
          "malformed language ignored");
    check(state.subtitles[2].label == L"Track 3 \u00b7 image", "non-boolean forced flag ignored");

    // Exact sidecar discovery in a disposable directory under the system temporary folder.
    wchar_t temp[MAX_PATH + 1]{};
    check(GetTempPathW(MAX_PATH, temp) > 0, "temporary folder");
    const auto dir = std::filesystem::path(temp) / (L"lp-sidecar-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto video = std::filesystem::canonical(dir) / L"clip.mp4";
    write(video, "not a video");
    write(dir / L"clip.srt", "1\n00:00:01,000 --> 00:00:02,000\nplain\n");
    bool preferred = true;
    auto plain = lp::local::openSubtitleSidecar(video.native(), L"", &preferred);
    check(plain.file && !preferred && std::filesystem::path(plain.path).filename() == L"clip.srt",
          "no preference opens the exact sidecar");
    plain = {};
    auto fallback = lp::local::openSubtitleSidecar(video.native(), L"ja", &preferred);
    check(fallback.file && !preferred && std::filesystem::path(fallback.path).filename() == L"clip.srt",
          "a missing language sidecar falls back to the exact name");
    fallback = {};
    write(dir / L"clip.jpn.srt", "1\n00:00:01,000 --> 00:00:02,000\njapanese\n");
    write(dir / L"clip.fr.srt", "1\n00:00:01,000 --> 00:00:02,000\nfrench\n");
    auto japanese = lp::local::openSubtitleSidecar(video.native(), L"ja", &preferred);
    check(japanese.file && preferred && std::filesystem::path(japanese.path).filename() == L"clip.jpn.srt",
          "the preferred language sidecar is chosen by an equivalent code");
    japanese = {};
    write(dir / L"clip.en.srt", "");
    auto empty = lp::local::openSubtitleSidecar(video.native(), L"en", &preferred);
    check(empty.file && !preferred && std::filesystem::path(empty.path).filename() == L"clip.srt",
          "an empty language sidecar is rejected like any other");
    empty = {};
    std::filesystem::remove_all(dir);
    return failures ? 1 : 0;
}
