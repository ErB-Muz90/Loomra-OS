#!/usr/bin/python3
# Stand-ins for what a Loomra OS session gives wildos-link, for testing two
# daemons without a desktop: Klipper (org.kde.klipper), a notification
# server (org.freedesktop.Notifications) and the clipboard panel's secret
# check (org.wildos.clipboard). Every notification is logged as one JSON
# line to the file named by FAKES_LOG. org.wildos.Test lets a test press a
# notification's button and mark a text as copied secretly.
import hashlib
import json
import os
import sys

from gi.repository import Gio, GLib

LOG = os.environ.get("FAKES_LOG", "/tmp/fakes.log")

XML = """
<node>
  <interface name="org.kde.klipper.klipper">
    <method name="getClipboardContents"><arg type="s" direction="out"/></method>
    <method name="setClipboardContents"><arg type="s" direction="in"/></method>
    <method name="clearClipboardContents"/>
    <signal name="clipboardHistoryUpdated"/>
  </interface>
  <interface name="org.freedesktop.Notifications">
    <method name="Notify">
      <arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="s" direction="in"/>
      <arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="as" direction="in"/>
      <arg type="a{sv}" direction="in"/><arg type="i" direction="in"/><arg type="u" direction="out"/>
    </method>
    <method name="CloseNotification"><arg type="u" direction="in"/></method>
    <signal name="ActionInvoked"><arg type="u"/><arg type="s"/></signal>
    <signal name="NotificationClosed"><arg type="u"/><arg type="u"/></signal>
  </interface>
  <interface name="org.wildos.ClipboardSecrets">
    <method name="IsSecret"><arg type="ay" direction="in"/><arg type="b" direction="out"/></method>
  </interface>
  <interface name="org.wildos.Test">
    <method name="Press"><arg type="u" direction="in"/><arg type="s" direction="in"/></method>
    <method name="CopySecret"><arg type="s" direction="in"/></method>
  </interface>
</node>
"""

node = Gio.DBusNodeInfo.new_for_xml(XML)
state = {"clip": "", "next": 1, "secrets": set()}
conn = None


def log(entry):
    with open(LOG, "a") as f:
        f.write(json.dumps(entry) + "\n")


def emit(path, iface, name, args):
    conn.emit_signal(None, path, iface, name, args)


def call(connection, sender, path, iface, method, params, invocation):
    if iface == "org.kde.klipper.klipper":
        if method == "getClipboardContents":
            invocation.return_value(GLib.Variant("(s)", (state["clip"],)))
            return
        if method == "setClipboardContents":
            state["clip"] = params.unpack()[0]
            log({"clipboard": state["clip"]})
        elif method == "clearClipboardContents":
            state["clip"] = ""
            log({"clipboard": ""})
        invocation.return_value(None)
        emit("/klipper", "org.kde.klipper.klipper", "clipboardHistoryUpdated", None)
        return
    if iface == "org.freedesktop.Notifications":
        if method == "Notify":
            app, replaces, icon, title, body, actions, hints, timeout = params.unpack()
            nid = replaces or state["next"]
            if not replaces:
                state["next"] += 1
            log({"id": nid, "app": app, "title": title, "body": body, "actions": actions, "timeout": timeout,
                 "hints": {k: (v if isinstance(v, (str, int, bool)) else str(v)) for k, v in hints.items()}})
            invocation.return_value(GLib.Variant("(u)", (nid,)))
            return
        if method == "CloseNotification":
            log({"closed": params.unpack()[0]})
            invocation.return_value(None)
            return
    if iface == "org.wildos.ClipboardSecrets":
        digest = bytes(params.unpack()[0])
        invocation.return_value(GLib.Variant("(b)", (digest in state["secrets"],)))
        return
    if iface == "org.wildos.Test":
        if method == "Press":
            nid, key = params.unpack()
            invocation.return_value(None)
            emit("/org/freedesktop/Notifications", "org.freedesktop.Notifications", "ActionInvoked", GLib.Variant("(us)", (nid, key)))
            emit("/org/freedesktop/Notifications", "org.freedesktop.Notifications", "NotificationClosed", GLib.Variant("(uu)", (nid, 3)))
            return
        if method == "CopySecret":
            # What a password box does: the clipboard holds it, marked
            # secret. A Klipper that kept it anyway is what this stands for.
            text = params.unpack()[0]
            state["secrets"].add(hashlib.sha256(text.encode()).digest())
            state["clip"] = text
            invocation.return_value(None)
            emit("/klipper", "org.kde.klipper.klipper", "clipboardHistoryUpdated", None)
            return
    invocation.return_dbus_error("org.freedesktop.DBus.Error.UnknownMethod", method)


def acquired(connection, name):
    global conn
    conn = connection
    for path, iface in (("/klipper", 0), ("/org/freedesktop/Notifications", 1), ("/org/wildos/clipboard/Secrets", 2), ("/org/wildos/Test", 3)):
        connection.register_object(path, node.interfaces[iface], call, None, None)


def main():
    loop = GLib.MainLoop()
    first = Gio.bus_own_name(Gio.BusType.SESSION, "org.kde.klipper", Gio.BusNameOwnerFlags.NONE, acquired, None, None)
    for name in ("org.freedesktop.Notifications", "org.wildos.clipboard", "org.wildos.Test"):
        Gio.bus_own_name(Gio.BusType.SESSION, name, Gio.BusNameOwnerFlags.NONE, None, None, None)
    print("fakes up", file=sys.stderr)
    loop.run()


main()
