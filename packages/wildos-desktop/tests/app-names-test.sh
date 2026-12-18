#!/bin/sh
# Checks that wildos-app-names leaves the Windows tool names where Start's
# search reads them: the Keywords line of the display language, or the
# untranslated one when a launcher has none for that language.

set -eu

here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/src" "$tmp/dst"

cat > "$tmp/src/org.kde.kwrite.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=KWrite
Name[nl]=KWrite
GenericName=Text Editor
Exec=kwrite %U
MimeType=text/plain;
Keywords=text;txt;editor;note;notepad;
Keywords[nl]=text;txt;tekst;tekstbewerker;notitie;notitieblok;

[Desktop Action new]
Name=New window
Keywords=not;this;one;
DESKTOP

cat > "$tmp/src/org.kde.kcalc.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=KCalc
Exec=kcalc
DESKTOP

cat > "$tmp/src/org.kde.spectacle.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Spectacle
Exec=spectacle
Keywords=screenshot;snipping tool;
Keywords[nl]=schermafdruk;kniphulpmiddel;knip;
DESKTOP

cat > "$tmp/src/org.wildos.screenshot.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Capture
Name[nl]=Capture
Exec=/usr/bin/wildos-screenshot
Keywords=screenshot;snip;snipping tool;
DESKTOP

cat > "$tmp/src/org.kde.kate.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Kate
Exec=kate %U
MimeType=text/plain;inode/directory;
DESKTOP

WILDOS_APPS_SRC="$tmp/src" WILDOS_APPS_DST="$tmp/dst" \
    WILDOS_APP_KEYWORDS="$here/../files/app-keywords" \
    sh "$here/../files/wildos-app-names"

failed=0

# keywords_for <id> <lang>: the line KService would hand the runner.
keywords_for() {
    f="$tmp/dst/$1.desktop"
    line=$(grep "^Keywords\[$2\]=" "$f" || true)
    [ -n "$line" ] || line=$(grep '^Keywords=' "$f" || true)
    printf '%s\n' "$line"
}

finds() {
    id=$1 lang=$2 word=$3
    if ! keywords_for "$id" "$lang" | grep -qiF -- "$word"; then
        echo "FAIL: '$word' in $lang does not find $id"
        failed=1
    fi
}

finds org.kde.kwrite nl Kladblok
finds org.kde.kwrite nl Notepad
finds org.kde.kwrite nl Teksteditor
finds org.kde.kwrite de Editor
finds org.kde.kwrite fr Bloc-notes
finds org.kde.kwrite en kwrite
finds org.kde.kcalc nl Rekenmachine
finds org.kde.kcalc en kcalc
finds org.wildos.screenshot nl Knipprogramma
finds org.wildos.screenshot es Recortes

if ! grep -q '^NoDisplay=true' "$tmp/dst/org.kde.spectacle.desktop"; then
    echo "FAIL: Spectacle still shows in Start beside Capture"
    failed=1
fi
if grep -q '^MimeType=' "$tmp/dst/org.kde.kate.desktop"; then
    echo "FAIL: Kate still claims text files"
    failed=1
fi
if grep -q '^Name=Text editor$' "$tmp/dst/org.kde.kwrite.desktop"; then :; else
    echo "FAIL: KWrite lost its Start name"
    failed=1
fi
# The action section keeps its own words.
if ! grep -qx 'Keywords=not;this;one;' "$tmp/dst/org.kde.kwrite.desktop"; then
    echo "FAIL: a launcher action's keywords were changed"
    failed=1
fi
# Exactly one untranslated Keywords line in the main section.
if [ "$(sed -n '/^\[Desktop Entry\]$/,/^\[Desktop Action/p' "$tmp/dst/org.kde.kcalc.desktop" | grep -c '^Keywords=')" != 1 ]; then
    echo "FAIL: KCalc should have gained exactly one Keywords line"
    failed=1
fi

[ "$failed" = 0 ] && echo "app-names: all checks passed"
exit "$failed"
