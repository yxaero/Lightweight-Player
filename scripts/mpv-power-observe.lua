local utils = require "mp.utils"
local function sample()
    if not mp.get_property_native("vo-configured") then return end
    local row = {}
    for _, key in ipairs({"hwdec-current", "time-pos", "estimated-frame-number", "current-vo",
        "video-out-params/pixelformat", "video-out-params/colormatrix", "video-out-params/primaries",
        "video-out-params/gamma", "video-out-params/colorlevels", "osd-width", "osd-height",
        "frame-drop-count", "decoder-frame-drop-count", "window-minimized", "pause"}) do
        row[key] = mp.get_property_native(key)
    end
    mp.msg.info("POWER_FRAME " .. utils.format_json(row))
end
mp.observe_property("hwdec-current", "native", function(_, mode)
    if mode then mp.msg.info("POWER_MODE " .. mode) end
end)
mp.register_event("playback-restart", sample)
mp.add_periodic_timer(3, sample)
