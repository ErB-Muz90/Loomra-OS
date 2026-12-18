// Checks the taskbar's sound badge choice for a browser and its web apps
// (org.wildos.tasks AudioOwners.js). Run with: node tests/audio-owners-test.js
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const source = fs.readFileSync(path.join(__dirname, "../files/plasmoids/org.wildos.tasks/contents/ui/AudioOwners.js"), "utf8")
    .replace(".pragma library", "");
const lib = {};
vm.runInNewContext(source + "\nthis.owners = owners; this.isWebApp = isWebApp;", lib);

const YT = "agimnkijcaahngcdmfeangaknmldooml";
const browser = { id: 0, appId: "brave-browser", titles: ["Inbox (3) - Gmail - Brave"], windows: ["b1"] };
const youtube = { id: 1, appId: `brave-${YT}-Default`, titles: ["YouTube"], windows: ["y1"] };
const music = { id: 2, appId: `brave-cinhimbnkkaeohfgghhklpknlkffjgod-Default`, titles: ["YouTube Music"], windows: ["m1"] };
const song = "Never Gonna Give You Up";

let failed = 0;
function check(name, got, want) {
    const ok = JSON.stringify(got) === JSON.stringify(want);
    if (!ok) {
        failed++;
    }
    console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : `: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`}`);
}
const owners = (buttons, streams, media) => JSON.parse(JSON.stringify(lib.owners(buttons, streams, media)));

check("web app ids", [lib.isWebApp(youtube.appId), lib.isWebApp(`crx_${YT}`), lib.isWebApp("brave-browser")], [true, true, false]);

check("web app alone keeps its sound",
    owners([youtube], [{ name: "Playback", startedIn: [] }], [song]), [[1]]);

check("reported case: web app plays, browser open on another page",
    owners([browser, youtube], [{ name: "Playback", startedIn: ["y1"] }], [song]), [[1]]);

check("web app plays, browser front tab is YouTube home",
    owners([{ ...browser, titles: ["YouTube - Brave"] }, youtube], [{ name: "Playback", startedIn: ["y1"] }], [song]), [[1]]);

check("browser tab plays in front",
    owners([{ ...browser, titles: [`${song} - YouTube - Brave`] }, youtube], [{ name: "Playback", startedIn: ["b1"] }], [song]), [[0]]);

check("browser tab plays, then the tab is switched away",
    owners([browser, youtube], [{ name: "Playback", startedIn: ["b1"] }], [song]), [[0]]);

check("both play, each its own stream",
    owners([{ ...browser, titles: ["Lo-fi beats - YouTube - Brave"] }, youtube],
        [{ name: "Playback", startedIn: ["y1"] }, { name: "Playback", startedIn: ["b1"] }], ["Lo-fi beats"]), [[1], [0]]);

check("web app resumed with a media key while the browser is in front",
    owners([browser, youtube], [{ name: "Playback", startedIn: ["y1", "b1"] }], [song]), [[1]]);

check("web app resumed while some other app is in front",
    owners([browser, youtube], [{ name: "Playback", startedIn: ["y1", "dolphin"] }], [song]), [[1]]);

check("browser tab played again in front after the web app used the stream",
    owners([{ ...browser, titles: [`${song} - YouTube - Brave`] }, youtube], [{ name: "Playback", startedIn: ["y1", "b1"] }], [song]), [[0]]);

check("two web apps, the second one plays",
    owners([browser, youtube, music], [{ name: "Playback", startedIn: ["m1"] }], ["Bohemian Rhapsody"]), [[2]]);

check("unknown start, front browser tab names it",
    owners([{ ...browser, titles: [`${song} - YouTube - Brave`] }, youtube], [{ name: "Playback", startedIn: [] }], [song]), [[0]]);

check("unknown start, web app with two windows names it",
    owners([browser, { ...youtube, titles: ["YouTube - Home", `YouTube - ${song} - YouTube`], windows: ["y1", "y2"] }],
        [{ name: "Playback", startedIn: [] }], [song]), [[1]]);

check("unknown start, nothing names it: background tab",
    owners([browser, youtube], [{ name: "Playback", startedIn: [] }], []), [[0]]);

check("window of a grouped browser",
    owners([{ ...browser, windows: ["b1", "b2"] }, youtube], [{ name: "Playback", startedIn: ["b2"] }], []), [[0]]);

check("web app window closed: stream goes back to the browser",
    owners([browser], [{ name: "Playback", startedIn: ["y1"] }], [song]), [[0]]);

check("Firefox stream name is the page title",
    owners([{ id: 0, appId: "firefox", titles: ["News - Mozilla Firefox"], windows: ["f1"] },
        { id: 1, appId: "firefox", titles: ["Radio Paradise - Mozilla Firefox"], windows: ["f2"] }],
        [{ name: "Radio Paradise", startedIn: [] }], []), [[1]]);

process.exit(failed ? 1 : 0);
