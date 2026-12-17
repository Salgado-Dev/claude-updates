-- antiaim.lua
--
-- HvH anti-aim with direction arrows.
--
-- Look down: there is a ring on the floor under your feet with four arrows -
-- forward, left, right, back - and a long arrow pointing along the angle the
-- server is being sent. Look down, read it, steer it.
--
--   F8            arm / disarm the whole thing
--   LEFT arrow    turn the fake 90 degrees left
--   RIGHT arrow   turn the fake 90 degrees right
--   DOWN arrow    turn it 180 (half turn - the "mira pra tras")
--   UP arrow      snap back to facing forward (steer 0)
--
-- How it works on this build: the store the client reads when it builds a command
-- is dwViewAngles, so the fake has to live there. The feature keeps a separate
-- true yaw, integrated from your mouse, and sends true + steer. Pitch 0 means
-- "keep my own head": your real pitch is passed through, so looking up and down
-- still works. Set pitch = 89 if you want the classic head tuck (it pins the
-- camera to the floor - you asked for that one).
--
-- The pattern runs on the game thread once per command, so what the server
-- receives is the angle this file sets.

local cfg = {
    on     = true,       -- arm as soon as the script loads
    mode   = "manual",   -- "manual" | "jitter" | "desync" | "spin" | "random" | "static"
    yaw    = 75,         -- lateral offset of the fake, bigger = harsher
    pitch  = 0,          -- 0 = your own head, 89 = tucked down, 178 = fake down, -89 up
    keys   = true,       -- arrow keys steer
    steer  = true,       -- true = arrows rotate the base, false = four-way presets
    turn   = 90,         -- degrees per arrow press in steering mode
    invert = false,      -- swap left and right if the fake points the wrong way
    model  = true,       -- keep the body facing your real yaw while the eye is faked
    guard  = true,       -- stand down while a shot owns the view store
    jitter = 1,          -- commands per side, for the non-manual modes
    spin   = 1440,       -- degrees per second, "spin" only
}

local toggle_key = 0x77   -- F8

aa.setup(cfg)

local was_down = false
local last_dir = nil

local function state_line()
    local st = aa.state()
    local head = st.armed and "armed" or (st.enabled and "waiting" or "off")
    return string.format("%s  %s  dir=%s  base %.0f  fake %.0f  pitch %.0f  %d cmd/s  %d body",
                         head, st.mode, st.dir, st.base, st.yaw, st.pitch, st.rate, st.writes)
end

client.on_event("tick", function(dt)
    local down = client.key_down(toggle_key)

    if down and not was_down then
        if aa.enabled() then aa.off() else aa.on() end
        ui.log("antiaim: " .. state_line())
    end

    was_down = down

    -- The engine owns the keys, this only echoes the change into the console the
    -- moment it happens.
    local st = aa.state()
    if st.dir ~= last_dir then
        last_dir = st.dir
        ui.log("antiaim: " .. st.dir .. string.format("  base %.0f  fake %.0f", st.base, st.yaw))
    end
end)

client.on_paint(function(w, h)
    local st = aa.state()

    if not st.armed then return end

    -- The floor ring does the pointing; this is the corner readout.
    local label = string.format("AA %s  %s  true %.0f  fake %.0f  p %.0f  %d/s",
                                st.mode, st.dir, st.base, st.yaw, st.pitch, st.rate)

    local x1, y1 = 20.0, h - 56.0
    local x2, y2 = x1 + 320.0, y1 + 30.0

    draw.filled_rect(x1, y1, x2, y2, 11, 13, 18, 205, 6)
    draw.rect(x1, y1, x2, y2, 106, 138, 255, 150, 1, 6)
    draw.text(x1 + 12.0, y1 + 8.0, 138, 170, 255, 255, label)
end)

print("antiaim.lua ready - F8 arms, arrows steer, look down for the ring")
print("antiaim: " .. state_line())
