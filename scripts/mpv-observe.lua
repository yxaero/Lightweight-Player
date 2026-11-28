local utils = require "mp.utils"
local function observe()
    local time = mp.get_property_number("time-pos")
    local frame = mp.get_property_number("estimated-frame-number")
    if not time or not frame or not mp.get_property_native("vo-configured") then return end
    local row = {playbackTime = time, estimatedFrame = frame}
    for _, key in ipairs({"hwdec-current", "hwdec-interop", "video-dec-params/pixelformat",
                          "video-params/pixelformat", "video-params/hw-pixelformat",
                          "video-out-params/pixelformat", "current-vo", "video-codec",
                          "decoder-frame-drop-count", "frame-drop-count"}) do
        row[key] = mp.get_property_native(key)
    end
    mp.msg.info("PHASE0_OBSERVATION " .. utils.format_json(row))
end
mp.register_event("playback-restart", observe)
mp.observe_property("hwdec-current", "native", function(_, value)
    mp.msg.info("PHASE0_MODE " .. utils.format_json({mode = value or "unavailable"}))
    observe()
end)
mp.add_periodic_timer(0.20, observe)
mp.register_event("end-file", function(event)
    mp.msg.info("PHASE0_END " .. utils.format_json({reason = event.reason}))
    mp.commandv("quit", event.reason == "eof" and "0" or "2")
end)
