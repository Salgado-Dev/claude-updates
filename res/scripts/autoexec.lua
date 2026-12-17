-- autoexec.lua runs once at startup, before the first frame is drawn.
-- require("name") resolves scripts/name.lua, so a project can be split in files.
print("autoexec from " .. client.scripts_dir)

require("example")
