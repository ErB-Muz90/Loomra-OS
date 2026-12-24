-- Loomra OS: the Microphone switch in Settings > Privacy and security.
--
-- Flatpak gives an app sound and the microphone through one socket, so
-- taking the socket away to stop an app listening also silenced it. Settings
-- now leaves the socket alone and records the answer in the portal's
-- permission store instead (table "devices", id "microphone", the same place
-- GNOME keeps it), and this script carries it out: a sandboxed app answered
-- "no" sees no microphones and nothing it records is linked to one. Its
-- sound plays as before.

log = Log.open_topic ("s-wildos-mic")

pps = Plugin.find ("portal-permissionstore")

function denied (app_id)
  if app_id == nil or app_id == "" or pps == nil then
    return false
  end
  local perms = pps:call ("lookup", "devices", "microphone")
  if perms == nil then
    return false
  end
  for key, values in pairs (perms) do
    if key == app_id then
      for _, v in pairs (values) do
        if v == "no" then
          return true
        end
      end
    end
  end
  return false
end

-- Every client: a constraint on the app id never matches, as client
-- globals do not carry it. Sandboxed ones are picked out in sandboxed ().
clients_om = ObjectManager {
  Interest { type = "client" }
}

hidden = {}

sources_om = ObjectManager {
  Interest {
    type = "node",
    Constraint { "media.class", "matches", "Audio/Source*" },
  }
}

recordings_om = ObjectManager {
  Interest {
    type = "node",
    Constraint { "media.class", "=", "Stream/Input/Audio" },
  }
}

links_om = ObjectManager {
  Interest { type = "link" }
}

-- Volume controls and the like (media.category Manager) are trusted with
-- everything by access-default, and are not what the switch is about.
function sandboxed (client)
  local app_id = client.properties ["pipewire.access.portal.app_id"]
  return app_id ~= nil and app_id ~= ""
      and client.properties ["pipewire.access"] == "flatpak"
      and client.properties ["media.category"] ~= "Manager"
end

function clientDenied (client)
  return sandboxed (client)
      and denied (client.properties ["pipewire.access.portal.app_id"])
end

-- A denied app loses sight of every microphone, so it cannot ask for one by
-- name either. Turned back on, it gets the "rx" access-default.lua gives
-- every Flatpak client. Clients never denied are left alone.
function hideSources (client)
  local id = client ["bound-id"]
  local deny = clientDenied (client)
  if not deny and not hidden [id] then
    return
  end
  hidden [id] = deny or nil
  for node in sources_om:iterate () do
    client:update_permissions { [node ["bound-id"]] = deny and "-" or "rx" }
  end
end

function recordingDenied (node)
  local client_id = tonumber (node.properties ["client.id"])
  if client_id == nil then
    return false
  end
  for client in clients_om:iterate () do
    if client ["bound-id"] == client_id then
      return clientDenied (client)
    end
  end
  return false
end

-- Cut what a denied app is already recording.
function unlinkDenied ()
  for node in recordings_om:iterate () do
    if recordingDenied (node) then
      for link in links_om:iterate {
          Constraint { "link.input.node", "=", tostring (node ["bound-id"]) },
      } do
        log:info (node, "unlinking a recording from a denied app")
        link:request_destroy ()
      end
    end
  end
end

SimpleEventHook {
  name = "wildos/microphone-denied",
  -- Every other target finder runs after this one.
  before = "linking/find-defined-target",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-target" },
    },
  },
  execute = function (event)
    local si = event:get_subject ()
    local node = si:get_associated_proxy ("node")
    if node == nil or node.properties ["media.class"] ~= "Stream/Input/Audio" then
      return
    end
    if recordingDenied (node) then
      log:info (si, "not linking a recording from a denied app")
      event:stop_processing ()
    end
  end
}:register ()

clients_om:connect ("object-added", function (om, client)
  hideSources (client)
end)

clients_om:connect ("object-removed", function (om, client)
  hidden [client ["bound-id"]] = nil
end)

sources_om:connect ("object-added", function (om, node)
  for client in clients_om:iterate () do
    hideSources (client)
  end
end)

if pps then
  pps:connect ("changed", function (p, table, id, deleted, permissions)
    if table ~= "devices" or id ~= "microphone" then
      return
    end
    for client in clients_om:iterate () do
      hideSources (client)
    end
    unlinkDenied ()
    -- Recordings left waiting while denied find their microphone again.
    local source = Plugin.find ("standard-event-source")
    if source then
      source:call ("schedule-rescan", "linking")
    end
  end)
end

clients_om:activate ()
sources_om:activate ()
recordings_om:activate ()
links_om:activate ()
