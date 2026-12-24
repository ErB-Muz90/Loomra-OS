-- Loomra OS: sound moves to a USB or Bluetooth speaker or headset as soon as
-- it connects, as on Windows. Without this WirePlumber keeps the output
-- picked last while it is still there, so a new Bluetooth speaker stayed
-- silent until it was chosen by hand.
--
-- This replaces PipeWire's module-switch-on-connect, which could not tell a
-- device connecting from one found while the session starts: a USB speaker
-- always plugged in took over at every sign-in from the output picked in
-- Settings (#155). Devices that appear in the first moments after
-- WirePlumber starts are being found, not connected, and keep WirePlumber's
-- own choice, the output picked last.
--
-- Only USB and Bluetooth outputs count: never the PC's own sound card,
-- anything over HDMI or DisplayPort, or a virtual output such as Mono audio.

log = Log.open_topic ("s-default-nodes")

-- How long after WirePlumber starts a device is still being found. USB
-- sound cards present at sign-in show up within a couple of seconds.
local settle_msec = 20000
local settled = false
Core.timeout_add (settle_msec, function ()
  settled = true
  return false
end)

local function counts (name)
  if not name then
    return false
  end
  local lower = string.lower (name)
  if lower:find ("hdmi", 1, true) or lower:find ("displayport", 1, true) then
    return false
  end
  return lower:find ("^bluez_output%.") ~= nil or lower:find ("^alsa_output%.usb%-") ~= nil
end

SimpleEventHook {
  name = "wildos/switch-on-connect",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "node-added" },
      Constraint { "media.class", "=", "Audio/Sink", type = "pw-global" },
    },
  },
  execute = function (event)
    if not settled then
      return
    end
    local node = event:get_subject ()
    local name = node.properties ["node.name"]
    if not counts (name) then
      return
    end
    local om = event:get_source ():call ("get-object-manager", "metadata")
    local metadata = om:lookup { Constraint { "metadata.name", "=", "default" } }
    if not metadata then
      return
    end
    log:info (node, "Loomra OS: " .. name .. " connected, sound moves to it")
    metadata:set (0, "default.configured.audio.sink", "Spa:String:JSON",
                  Json.Object { ["name"] = name }:to_string ())
  end
}:register ()
