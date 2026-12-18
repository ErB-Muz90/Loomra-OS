.pragma library

// Several taskbar buttons can share one process: a Chromium browser (Brave,
// Chrome, Chromium, Edge, Vivaldi) runs its installed web apps in the same
// process as its own windows, and every stream it plays belongs to that
// process and is named just "Playback". Window titles do not tell them
// apart either: a web app with one window is titled with the app's name
// ("YouTube"), not the page, so the media title is never in it. What does
// is where the person was when the sound started, since play is pressed in
// the window that plays. Each stream keeps the windows that were active
// each time it started, newest last.

// Installed web apps carry the 32 letter Chromium app id in their desktop id
// or window class: brave-<id>-Default, chrome-<id>-Default, msedge-<id>-Default,
// vivaldi-<id>-Default, crx_<id>.
function isWebApp(appId) {
    return /(?:^|[-_.])[a-p]{32}(?:[-_.]|$)/.test(String(appId || "").toLowerCase());
}

function normalise(text) {
    return String(text || "").toLowerCase().replace(/\s+/g, " ").trim();
}

// Shorter titles ("YouTube", "Brave") would match half the windows open.
function usableTitles(titles) {
    const seen = new Set();
    for (const title of titles) {
        const clean = normalise(title);
        if (clean.length >= 4 && clean !== "playback" && clean !== "audiostream" && clean !== "audio stream") {
            seen.add(clean);
        }
    }
    return Array.from(seen);
}

function namesAny(button, wanted) {
    return button.titles.some(title => {
        const clean = normalise(title);
        return wanted.some(want => clean.indexOf(want) >= 0);
    });
}

// buttons: [{ id, appId, titles: [window titles], windows: [window ids] }],
// every button sharing the process.
// streams: [{ name, startedIn: [window ids active when it started] }].
// media: titles the browser says are playing (its MPRIS track).
// Returns, for each stream, the ids of the buttons it belongs to.
function owners(buttons, streams, media) {
    if (buttons.length <= 1) {
        return streams.map(() => buttons.map(button => button.id));
    }
    return streams.map(stream => {
        const wanted = usableTitles([stream.name].concat(media || []));

        // A stream picked up again with a media key, or by a web app going
        // on to its next video, starts while some other window is in front.
        // So a browser window that was in front but does not show what is
        // playing gives way to the window the stream started in before it.
        const started = stream.startedIn || [];
        let newest = null;
        for (let i = started.length - 1; i >= 0; --i) {
            const id = String(started[i]);
            const button = buttons.find(candidate => candidate.windows.some(window => String(window) === id));
            if (!button) {
                continue;
            }
            if (isWebApp(button.appId) || namesAny(button, wanted)) {
                return [button.id];
            }
            newest = newest || button;
        }
        if (newest) {
            return [newest.id];
        }

        // Started before the taskbar was watching: go by the window that
        // names what is playing, as a browser window does for its front tab.
        const matched = buttons.filter(button => namesAny(button, wanted));
        if (matched.length > 0) {
            return matched.map(button => button.id);
        }
        // Nothing names it: a background tab of the browser.
        const browsers = buttons.filter(button => !isWebApp(button.appId));
        return (browsers.length > 0 ? browsers : buttons).map(button => button.id);
    });
}
