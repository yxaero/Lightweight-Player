#pragma once

#include "engine.hpp"
#include "subtitle_language.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lp {
inline int runtimeTrackId(const nlohmann::json &value) {
    if (!value.is_number_integer() || value <= 0 || value > std::numeric_limits<int>::max())
        return 0;
    return value.get<int>();
}

inline void readSubtitleSelection(PlayerState &state, const nlohmann::json &value) {
    state.subtitleTrack = runtimeTrackId(value);
    state.subtitleSelectionKnown = state.subtitleTrack > 0 || value == false || value == "no";
}

inline std::optional<int> audioDelayMillis(const nlohmann::json &value) {
    if (!value.is_number())
        return {};
    const double ms = std::round(value.get<double>() * 1000);
    if (!std::isfinite(ms) || ms < std::numeric_limits<int>::min() || ms > std::numeric_limits<int>::max())
        return {};
    return static_cast<int>(ms);
}

inline std::optional<int> observedSubtitlePosition(const nlohmann::json &value) {
    if (!value.is_number())
        return {};
    const double number = value.get<double>();
    if (!std::isfinite(number) || number < 0 || number > 150 || number != std::floor(number))
        return {};
    return static_cast<int>(number);
}

// sub-pos applies to the whole renderer. Bind its reads and writes to a confirmed primary subtitle
// across asynchronous sub-add, reload and track-selection commands.
struct SubtitlePositionTrack {
    int id = 0, selection = -1, sidRead = -1, write = -1, read = -1;
    bool changing() const { return selection >= 0 || sidRead >= 0; }
    void beginSelection(PlayerState &state, int request) {
        state.subtitlePosition.reset();
        id = 0;
        selection = request;
        sidRead = write = read = -1;
    }
    bool confirmSelection(int reply) {
        if (reply < 0 || reply != selection)
            return false;
        selection = -1;
        return true;
    }
    bool finishSelection(int reply) {
        if (reply < 0 || reply != sidRead)
            return false;
        sidRead = -1;
        return true;
    }
    bool updateTrack(PlayerState &state) {
        const int next = selectedTextSubtitle(state);
        if (changing() || id == next)
            return false;
        state.subtitlePosition.reset();
        id = next;
        write = read = -1;
        return true;
    }
    bool accepts(const PlayerState &state, int target) const {
        return !changing() && id == target && canPositionSubtitle(state) && state.subtitleTrack == target;
    }
};

inline void readMediaTracks(PlayerState &state, const nlohmann::json &list,
                            std::wstring (*decodeText)(const nlohmann::json &)) {
    state.subtitles.clear();
    state.audioTracks.clear();
    if (!list.is_array())
        return;
    for (const auto &track : list) {
        if (!track.is_object())
            continue;
        const auto type = track.find("type"), idValue = track.find("id");
        if (type == track.end() || idValue == track.end() || (*type != "sub" && *type != "audio"))
            continue;
        auto &tracks = *type == "sub" ? state.subtitles : state.audioTracks;
        const int id = runtimeTrackId(*idValue);
        if (!id || tracks.size() >= 128 ||
            std::any_of(tracks.begin(), tracks.end(), [id](const MediaTrack &item) { return item.id == id; }))
            continue;
        std::wstring label = L"Track " + std::to_wstring(id), language;
        for (const auto &[key, limit] : {std::pair{"lang", 24u}, std::pair{"title", 80u}}) {
            if (const auto field = track.find(key); field != track.end()) {
                const auto text = decodeText(*field);
                if (!text.empty())
                    label += L" \u00b7 " + text.substr(0, limit);
                if (std::string_view(key) == "lang")
                    language = subtitles::normalizeLanguage(text);
            }
        }
        // Known text codecs in the local subtitle scope; bitmap and unidentified streams stay unavailable.
        const auto codec = track.find("codec");
        const bool text = *type == "sub" && codec != track.end() &&
                          (*codec == "subrip" || *codec == "srt" || *codec == "ass" || *codec == "ssa" ||
                           *codec == "webvtt" || *codec == "mov_text" || *codec == "text");
        // Image subtitles (PGS, DVD, DVB) render in the runtime; only text tracks take style and position.
        if (*type == "sub" && !text && codec != track.end() &&
            (*codec == "hdmv_pgs_subtitle" || *codec == "dvd_subtitle" || *codec == "dvb_subtitle"))
            label += L" · image";
        if (const auto forced = track.find("forced");
            *type == "sub" && forced != track.end() && *forced == true)
            label += L" · forced";
        tracks.push_back({id, std::move(label), text, std::move(language)});
    }
}

inline nlohmann::json audioCommand(const PlayerState &state, AudioAction action, int id) {
    if (!state.loaded || state.camera || state.audioTracks.empty())
        return {};
    if (action == AudioAction::Next) {
        if (state.audioTracks.size() < 2)
            return {};
        // mpv reads its applied selection when each queued command executes and wraps
        // within these stream IDs. This keeps rapid presses ordered without guessing aid.
        nlohmann::json command = {"cycle-values", "aid"};
        for (const auto &track : state.audioTracks)
            command.push_back(std::to_string(track.id));
        return command;
    }
    const int target = action == AudioAction::Select ? id : state.audioTrack;
    if (std::none_of(state.audioTracks.begin(), state.audioTracks.end(),
                     [target](const MediaTrack &track) { return track.id == target; }))
        return {};
    if (action == AudioAction::Select)
        return {"set_property", "aid", id};
    if (!state.audioDelayMs)
        return {};
    if (action == AudioAction::ResetDelay)
        return {"set_property", "audio-delay", 0};
    return {"add", "audio-delay", action == AudioAction::Earlier ? -0.1 : 0.1};
}
} // namespace lp
