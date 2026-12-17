-- example.lua
-- Everything a script can reach is five names: draw, entity, ui, client and
-- require. Load this from the Lua page and the card below appears over the game.
print("example.lua loaded")

local uptime = 0

client.on_event("tick", function(dt)
    uptime = uptime + dt
end)

client.on_paint(function(w, h)
    draw.filled_rect(24, 24, 292, 84, 11, 13, 18, 205, 8)
    draw.rect(24, 24, 292, 84, 106, 138, 255, 170, 1, 8)
    draw.text(36, 36, 235, 239, 247, 255, "claude lua")
    draw.text(36, 58, 138, 170, 255, 255,
              string.format("%.1fs  |  %d players  |  %dx%d", uptime, entity.count(), w, h))
end)
