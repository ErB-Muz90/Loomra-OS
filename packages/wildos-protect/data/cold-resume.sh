#!/bin/sh
# Runs inside /run/wildos-cold, a copy of the start-up image in memory, so
# nothing here reads the disk while its key is gone. wildos-cold starts it.
#
#   cold-resume.sh NAME ORDER [SLOT]
#
# NAME   the opened disk (luks-<uuid>)
# ORDER  the ways back, tried in turn: any of fido2, tpm2, password, or
#        lockdown (only the lockdown password's key slot, SLOT)
#
# The prompts use the same words systemd-cryptsetup uses at start-up, so
# the Loomra OS start-up screen shows the same PIN, key and password prompts
# on waking as it does when the PC is switched on.

NAME=$1
ORDER=$2
SLOT=${3:-}
export PATH=/usr/sbin:/usr/bin:/sbin:/bin

ask() { plymouth ask-for-password --prompt "$1"; }

# A FIDO2 key announces itself with usage page 0xF1D0 in its HID report
# descriptor. Asking for a key's PIN when no key is plugged in would only
# get in the way, so the YubiKey is skipped until one is there.
fido_present() {
    for d in /sys/class/hidraw/*/device/report_descriptor; do
        [ -r "$d" ] && od -An -tx1 "$d" | tr -d ' \n' | grep -q '06d0f1' && return 0
    done
    return 1
}

if ! cryptsetup luksSuspend "$NAME"; then
    plymouth quit
    exit 1
fi

# The key is gone from memory from here on.
# The kernel writes out every filesystem before it sleeps, and with the
# disk suspended that write never finishes: the PC hangs, screen lit and
# black. wildos-cold has already synced, so the kernel's own sync is off
# for this one sleep (as Debian's cryptsetup-suspend does).
read -r SYNC_WAS < /sys/power/sync_on_suspend 2>/dev/null || SYNC_WAS=""
[ -n "$SYNC_WAS" ] && echo 0 > /sys/power/sync_on_suspend
echo mem > /sys/power/state
[ -n "$SYNC_WAS" ] && echo "$SYNC_WAS" > /sys/power/sync_on_suspend

# Started only now: a screen drawn before the sleep isn't redrawn after it,
# as the graphics card loses its state. The spare virtual terminal
# wildos-cold switched to keeps the desktop off the screen and the keyboard
# on the prompt.
mkdir -p /run/plymouth
plymouthd --mode=boot --pid-file=/run/plymouth/pid --attach-to-session --tty=/dev/tty12 </dev/null >/dev/null 2>&1
plymouth show-splash

resumed=no
while [ "$resumed" = no ]; do
    for way in $ORDER; do
        case $way in
        fido2)
            fido_present || continue
            tries=0
            while [ $tries -lt 3 ]; do
                pin=$(ask "Please enter security token PIN:") || break
                plymouth display-message --text="wildos:touch-key"
                if printf '%s' "$pin" | cryptsetup luksResume "$NAME" --token-only --token-type systemd-fido2; then
                    resumed=yes; break
                fi
                plymouth hide-message --text="wildos:touch-key"
                tries=$((tries + 1))
            done ;;
        tpm2)
            # Three wrong PINs and the next way is offered, well before the
            # TPM's own lockout would refuse the right one for a while.
            tries=0
            while [ $tries -lt 3 ]; do
                pin=$(ask "Please enter TPM2 PIN:") || break
                if printf '%s' "$pin" | cryptsetup luksResume "$NAME" --token-only --token-type systemd-tpm2; then
                    resumed=yes; break
                fi
                tries=$((tries + 1))
            done ;;
        password)
            pw=$(ask "Please enter passphrase for disk Loomra OS:") || continue
            printf '%s' "$pw" | cryptsetup luksResume "$NAME" --key-file - && resumed=yes ;;
        lockdown)
            pw=$(ask "Please enter lockdown password:") || continue
            printf '%s' "$pw" | cryptsetup luksResume "$NAME" --key-file - --key-slot "$SLOT" && resumed=yes ;;
        esac
        [ "$resumed" = yes ] && break
    done
done
unset pin pw

plymouth quit

exit 0
