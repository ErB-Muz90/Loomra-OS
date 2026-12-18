.pragma library

// Several taskbar buttons can share one process: a Chromium browser (Brave,
// Chrome, Chromium, Edge, Vivaldi) runs its installed web apps in the same
// process as its own windows, and every stream it plays belongs to that
// process. Chromium names every stream "Playback", so the stream alone
// cannot say which window it came from. What can: the page's media title,
// which the browser reports over MPRIS (and Firefox puts in the stream name),
// and which shows up in the window title of the page playing it.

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

// buttons: [{ id, appId, titles: [window titles] }], every button sharing the
// process. playing: titles of what is playing (media titles, stream names).
// activeStreams: how many of the shared streams are making sound.
// Returns the ids of the buttons that should show the speaker.
function owners(buttons, playing, activeStreams) {
    if (buttons.length <= 1) {
        return buttons.map(button => button.id);
    }
    const wanted = usableTitles(playing);
    const matched = buttons.filter(button => button.titles.some(title => {
        const clean = normalise(title);
        return wanted.some(want => clean.indexOf(want) >= 0);
    }));
    const browsers = buttons.filter(button => !isWebApp(button.appId));
    let chosen;
    if (matched.length === 0) {
        // A web app is one page, so a page playing that no window title
        // names is in a background tab of the browser itself.
        chosen = browsers.length > 0 ? browsers : buttons;
    } else {
        chosen = matched;
        // More streams making sound than windows named: the rest are
        // background tabs.
        if (activeStreams > matched.length) {
            chosen = chosen.concat(browsers.filter(button => matched.indexOf(button) < 0));
        }
    }
    return chosen.map(button => button.id);
}
