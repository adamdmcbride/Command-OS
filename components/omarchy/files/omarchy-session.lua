-- Run the upstream compositor, keybindings and shell inside the desktop capsule.
-- Host power, storage and system updates belong to the running SteamOS installation.
package.preload["default.hypr.autostart"] = function()
  hl.on("hyprland.start", function()
    hl.exec_cmd("omarchy-launch-shell")
  end)
  return true
end
dofile(os.getenv("HOME") .. "/.config/hypr/hyprland.lua")

-- The Xwayland socket is shared with this user's Steam process via a private
-- filesystem directory. An abstract socket would also be visible to other logins.
hl.config({ xwayland = { create_abstract_socket = false } })
local controller = "/mnt/command-host/command-os-session"
local handle = io.open(controller)
if handle then
  handle:close()
  hl.on("hyprland.start", function()
    hl.exec_cmd("/mnt/command-omarchy/command-omarchy-ready")
  end)
  o.bind("SUPER + F9", "Steam", controller .. " switch steam")
  o.bind("SUPER + F10", "Steam Big Picture", controller .. " switch gaming")
  o.bind("SUPER + F11", "Return to desktop", controller .. " switch desktop")
  o.bind("SUPER + F12", "Command Modes", controller .. " launch modes")
end
