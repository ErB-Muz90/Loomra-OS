# Fresh image only. Preserve Debian security and Flatpak timers.
for unit in wildos-auto-update.timer wildos-auto-update.service; do
    systemctl --root=/ mask "$unit"
    test "$(readlink "/etc/systemd/system/$unit")" = /dev/null
done
for feed in wildos wildos-apps; do
    grep -qx 'Enabled: no' "/etc/apt/sources.list.d/$feed.sources"
done
grep -qx 'Pin-Priority: -1' /etc/apt/preferences.d/wildos.pref
