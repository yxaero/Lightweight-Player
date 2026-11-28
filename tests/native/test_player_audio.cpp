#include "player/audio_controls.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
using lp::AudioAction;

void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}
std::wstring ascii(const Json &v) {
    if (!v.is_string())
        return {};
    const auto &text = v.get_ref<const std::string &>();
    return {text.begin(), text.end()};
}

void check() {
    lp::PlayerState state;
    state.loaded = true;
    const Json tracks = Json::parse(R"([
        null, {"type":7,"id":1}, {"type":"audio","id":"4"}, {"type":"audio","id":-1},
        {"type":"audio","id":4294967297}, {"type":"audio","id":0.2},
        {"type":"audio","id":4,"lang":"eng","title":"Left tone"},
        {"type":"audio","id":4,"title":"duplicate"}, {"type":"audio","id":9,"lang":false},
        {"type":"sub","id":4,"lang":"fra","title":"Subtitles"}, {"type":"video","id":1}])");
    lp::readMediaTracks(state, tracks, ascii);
    require(state.audioTracks.size() == 2 && state.audioTracks[0].id == 4 &&
                state.audioTracks[0].label == L"Track 4 \u00b7 eng \u00b7 Left tone" &&
                state.audioTracks[1].label == L"Track 9",
            "malformed, duplicate or valid track metadata was handled incorrectly");
    require(state.subtitles.size() == 1 && state.subtitles[0].label == L"Track 4 \u00b7 fra \u00b7 Subtitles",
            "audio and subtitle IDs were not kept independent");
    state.audioTrack = lp::runtimeTrackId(4);
    state.audioDelayMs = lp::audioDelayMillis(-0.2);
    const auto applied = state;
    require(lp::audioCommand(state, AudioAction::Next, 0) == Json{"cycle-values", "aid", "4", "9"} &&
                lp::audioCommand(state, AudioAction::Select, 9) == Json{"set_property", "aid", 9},
            "track selection command used an unobserved or wrong runtime ID");
    require(lp::audioCommand(state, AudioAction::Earlier, 0) == Json{"add", "audio-delay", -0.1} &&
                lp::audioCommand(state, AudioAction::Later, 0) == Json{"add", "audio-delay", 0.1} &&
                lp::audioCommand(state, AudioAction::ResetDelay, 0) == Json{"set_property", "audio-delay", 0},
            "runtime delay commands do not preserve order, sign or units");
    require(lp::audioCommand(state, AudioAction::Select, 10).is_null() && state == applied,
            "a rejected or unacknowledged command altered displayed state");
    require(lp::audioDelayMillis(0.09999999999) == 100 && lp::audioDelayMillis(-0.1) == -100 &&
                lp::audioDelayMillis(0) == 0 && !lp::audioDelayMillis(1e99) && !lp::audioDelayMillis("0") &&
                !lp::audioDelayMillis(nullptr) &&
                !lp::audioDelayMillis(std::numeric_limits<double>::infinity()),
            "reported offsets failed numeric validation");
    require(lp::runtimeTrackId(false) == 0 && lp::runtimeTrackId("auto") == 0 &&
                lp::runtimeTrackId(std::uint64_t{1} << 40) == 0 && lp::runtimeTrackId(9) == 9,
            "invalid runtime selection was displayed as a valid stream");
    state.audioTrack = 10;
    require(lp::audioCommand(state, AudioAction::Earlier, 0).is_null(), "delay accepted a stale selection");
    state.camera = true;
    require(lp::audioCommand(state, AudioAction::Select, 4).is_null(), "camera accepted local track actions");
    state.camera = false;
    lp::readMediaTracks(state, Json::array({tracks.at(6)}), ascii);
    require(lp::audioCommand(state, AudioAction::Next, 0).is_null() &&
                lp::audioCommand(state, AudioAction::Select, 9).is_null() && state.subtitles.empty(),
            "a superseded track or a single-track cycle remained available");
    Json many = Json::array();
    for (int id = 1; id <= 140; ++id)
        many.push_back({{"type", "audio"}, {"id", id}, {"title", std::string(200, 't')}});
    lp::readMediaTracks(state, many, ascii);
    require(state.audioTracks.size() == 128 && state.audioTracks.back().id == 128 &&
                state.audioTracks.back().label.size() < 100,
            "displayed stream count or title length exceeded the bound");
    lp::readMediaTracks(state, Json::object(), ascii);
    require(state.audioTracks.empty() && lp::audioCommand(state, AudioAction::Select, 4).is_null(),
            "a malformed or empty replacement retained stale audio streams");

    lp::readMediaTracks(
        state, Json::parse(R"([{"type":"sub","id":1,"codec":"subrip"},{"type":"sub","id":2,"codec":"ass"},
                           {"type":"sub","id":3,"codec":"hdmv_pgs_subtitle"},{"type":"sub","id":4}])"),
        ascii);
    state.hasVideo = true;
    state.subtitleSelectionKnown = true;
    state.subtitlePosition = lp::observedSubtitlePosition(100.0);
    for (int id : {0, 1, 2, 3, 4, 9}) {
        state.subtitleTrack = id;
        require(lp::canPositionSubtitle(state) == (id == 1 || id == 2),
                "position must use a currently selected known text stream");
    }
    state.subtitleTrack = 1;
    state.loading = true;
    require(!lp::canPositionSubtitle(state), "position remained available before source readiness");
    state.loading = false;
    state.camera = true;
    require(!lp::canPositionSubtitle(state), "camera accepted local subtitle placement");
    state.camera = false;
    state.subtitlePosition.reset();
    require(!lp::canPositionSubtitle(state) && !lp::observedSubtitlePosition(nullptr) &&
                !lp::observedSubtitlePosition("100") && !lp::observedSubtitlePosition(-1) &&
                !lp::observedSubtitlePosition(69.5) && !lp::observedSubtitlePosition(151) &&
                lp::observedSubtitlePosition(150.0) == 150,
            "invalid or missing renderer observations enabled placement");
    using lp::SubtitleAction;
    require(lp::nextSubtitlePosition(100, SubtitleAction::Raise) == 95 &&
                lp::nextSubtitlePosition(95, SubtitleAction::Lower) == 100 &&
                lp::nextSubtitlePosition(2, SubtitleAction::Raise) == 0 &&
                lp::nextSubtitlePosition(0, SubtitleAction::Raise) == 0 &&
                lp::nextSubtitlePosition(100, SubtitleAction::Lower) == 100 &&
                lp::nextSubtitlePosition(35, SubtitleAction::ResetPosition) == 100,
            "renderer positioning increments, clamps or reset changed");
}

void checkDeferredSubtitleSelection() {
    lp::PlayerState s;
    s.loaded = s.hasVideo = s.subtitleSelectionKnown = true;
    s.subtitles = {{1, L"A", true}, {2, L"B", true}, {3, L"X", true}, {4, L"Y", true}};
    lp::SubtitlePositionTrack track;
    s.subtitleTrack = 1;
    require(track.updateTrack(s), "initial text track was not bound");
    s.subtitlePosition = lp::observedSubtitlePosition(100);
    require(track.accepts(s, 1), "confirmed A was not writable");
    track.read = 10;
    track.beginSelection(s, 11); // sub-reload B while A is selected.
    require(track.read != 10 && !s.subtitlePosition && !track.updateTrack(s) && !track.accepts(s, 1),
            "an old position read or sid notification rearmed A during the reload");
    track.beginSelection(s, 12); // Reload acknowledgment now dispatches set sid B.
    require(!track.confirmSelection(11) && !track.accepts(s, 1) && !track.updateTrack(s),
            "reload acknowledgment accepted a delayed write for A after set sid B");
    require(track.confirmSelection(12), "latest set sid acknowledgment was ignored");
    track.sidRead = 13;
    require(!track.finishSelection(10) && !track.updateTrack(s) && !track.accepts(s, 1),
            "a stale reply rearmed placement before the fresh sid read");
    s.subtitleTrack = 2;
    require(track.finishSelection(13) && track.updateTrack(s) && !track.accepts(s, 2),
            "B became writable before its position was read");
    s.subtitlePosition = lp::observedSubtitlePosition(100);
    require(track.accepts(s, 2) && !track.accepts(s, 1), "freshly observed B did not supersede A");

    track.beginSelection(s, 20); // sub-add X, with another request queued by the picker.
    track.beginSelection(s, 21); // Its completion dispatches sub-add Y before the worker publishes.
    s.subtitleTrack = 3;
    require(!track.confirmSelection(20) && !track.updateTrack(s) && !track.accepts(s, 3),
            "X was writable during the queued selection of Y");
    require(track.confirmSelection(21), "queued sub-add lost its final reply");
    track.sidRead = 22;
    s.subtitleTrack = 4;
    require(track.finishSelection(22) && track.updateTrack(s) && !track.accepts(s, 4),
            "Y gained placement before its position confirmation");
    s.subtitlePosition = lp::observedSubtitlePosition(95);
    require(track.accepts(s, 4) && !track.accepts(s, 3), "new commands could not target confirmed Y");

    track.beginSelection(s, 30); // Automatic selection; user chooses B before its sid observation.
    require(track.confirmSelection(30), "automatic add acknowledgment was ignored");
    track.sidRead = 31;
    track.beginSelection(s, 32);
    require(!track.finishSelection(31) && !track.updateTrack(s) && !track.accepts(s, 4),
            "late sid from a superseded queued sub-add replaced the direct selection");
    require(track.confirmSelection(32), "direct track selection acknowledgment was ignored");
    track.sidRead = 33;
    s.subtitleTrack = 2;
    require(track.finishSelection(33) && track.updateTrack(s), "a fresh direct selection did not bind B");
    s.subtitlePosition = lp::observedSubtitlePosition(95);
    require(track.accepts(s, 2), "a fresh direct selection did not restore placement");

    track.beginSelection(s, 40);
    require(track.confirmSelection(40), "selection confirmation was lost");
    track.sidRead = 41;
    require(track.finishSelection(41), "failed sid read was not correlated");
    lp::readSubtitleSelection(s, nullptr);
    require(!s.subtitleSelectionKnown && !track.updateTrack(s) && !track.accepts(s, 2),
            "failed sid read retained B through a later track-list notification");
    lp::readSubtitleSelection(s, 1);
    require(track.updateTrack(s) && !track.accepts(s, 1), "fresh sid did not require a new position");
    s.subtitlePosition = lp::observedSubtitlePosition(100);
    require(track.accepts(s, 1), "the authoritative selection did not recover");
}
} // namespace
int main() {
    try {
        check();
        checkDeferredSubtitleSelection();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
