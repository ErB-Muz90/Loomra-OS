import QtQuick

// Vietnam's provinces, districts and wards for the weather place search,
// from provinces.open-api.vn. Plasma's weather providers know only larger
// towns there, so a district or ward is found here instead and put on the
// map with OpenStreetMap's Nominatim; its weather then comes from
// Open-Meteo by those coordinates (OpenMeteoReport).
//
// The country changed its map on 1 July 2025: districts went and provinces
// merged. Both are searched, the old names (v1, with districts) marked as
// from before then, since people still know their place by them.
//
// Only the words typed are sent, and only the place picked is looked up on
// the map, once, as Nominatim asks.
Item {
    id: vn

    // [{ name, title, vn: { query, fallbacks } }] from the last search. The
    // name reads "Ward, District, Province (note)", the shape Plasma's
    // results take, so the lists show them the same way.
    property var results: []
    property bool searching: false
    property string searchedFor: ""

    readonly property string api: "https://provinces.open-api.vn/api/"
    readonly property int most: 8

    // The new map has no search of its own, so it is fetched once (about
    // 3,300 wards) and searched here.
    property var newProvinces: null
    property var newWards: null
    property bool loadingNew: false
    property var cache: ({})

    // Nominatim refuses clients that don't say who they are.
    readonly property string agent: "Loomra OS weather (https://github.com/ErB-Muz90/Loomra-OS)"

    function plain(text: string): string {
        return String(text).normalize("NFD").replace(/[̀-ͯ]/g, "")
            .replace(/đ/g, "d").replace(/Đ/g, "D").toLowerCase().trim();
    }

    // Typed with Vietnamese letters, so likely a Vietnamese place.
    function looksVietnamese(text: string): bool {
        return /[ĂăĐđƠơƯưẠ-ỹ]/.test(text);
    }

    function get(url: string, done: var): void {
        if (cache[url] !== undefined) {
            done(cache[url]);
            return;
        }
        const request = new XMLHttpRequest();
        request.onreadystatechange = () => {
            if (request.readyState !== XMLHttpRequest.DONE) {
                return;
            }
            let data = null;
            if (request.status === 200) {
                try {
                    data = JSON.parse(request.responseText);
                } catch (e) {
                    data = null;
                }
            }
            if (data !== null) {
                cache[url] = data;
            }
            done(data);
        };
        request.open("GET", url);
        request.send();
    }

    function search(text: string): void {
        const query = text.trim();
        searchedFor = query;
        results = [];
        if (plain(query).length < 2) {
            searching = false;
            return;
        }
        searching = true;
        const words = encodeURIComponent(plain(query));
        const found = { newer: [], older: [] };
        let waiting = 4;
        const finished = () => {
            if (--waiting > 0 || query !== vn.searchedFor) {
                return;
            }
            vn.results = found.newer.concat(found.older).slice(0, vn.most);
            vn.searching = false;
        };

        withNewMap(() => {
            found.newer = matchNew(query);
            finished();
        });
        get(api + "v1/p/search/?q=" + words, list => {
            for (const p of (list || []).slice(0, 3)) {
                found.older.push(older([p.name]));
            }
            finished();
        });
        get(api + "v1/d/search/?q=" + words, list => {
            const districts = (list || []).slice(0, 4);
            let left = districts.length;
            if (left === 0) {
                finished();
                return;
            }
            for (const d of districts) {
                get(api + "v1/d/" + d.code, district => {
                    get(api + "v1/p/" + (district ? district.province_code : -1), province => {
                        found.older.push(older([d.name, province ? province.name : ""]));
                        if (--left === 0) {
                            finished();
                        }
                    });
                });
            }
        });
        get(api + "v1/w/search/?q=" + words, list => {
            const wards = (list || []).slice(0, 4);
            let left = wards.length;
            if (left === 0) {
                finished();
                return;
            }
            for (const w of wards) {
                get(api + "v1/w/" + w.code, ward => {
                    get(api + "v1/d/" + (ward ? ward.district_code : -1), district => {
                        get(api + "v1/p/" + (district ? district.province_code : -1), province => {
                            found.older.push(older([w.name, district ? district.name : "", province ? province.name : ""]));
                            if (--left === 0) {
                                finished();
                            }
                        });
                    });
                });
            }
        });
    }

    function older(names: var): var {
        const parts = names.filter(n => String(n).length > 0);
        return place(parts, qsTr("before July 2025"));
    }

    // parts run from the place itself out to its province; each step out is
    // a fallback for the map lookup.
    function place(parts: var, note: string): var {
        const fallbacks = [];
        for (let i = 1; i < parts.length; ++i) {
            fallbacks.push(parts.slice(i).join(", ") + ", Việt Nam");
        }
        return {
            name: parts.join(", ") + " (" + note + ")",
            title: parts[0],
            vn: { query: parts.join(", ") + ", Việt Nam", fallbacks: fallbacks }
        };
    }

    function withNewMap(done: var): void {
        if (newWards !== null) {
            done();
            return;
        }
        get(api + "v2/", provinces => {
            get(api + "v2/w/", wards => {
                const names = {};
                for (const p of (provinces || [])) {
                    names[p.code] = p.name;
                }
                vn.newProvinces = (provinces || []).map(p => ({ name: p.name, key: vn.plain(p.name) }));
                vn.newWards = (wards || []).map(w => ({ name: w.name, province: names[w.province_code] || "", key: vn.plain(w.name) }));
                done();
            });
        });
    }

    // Whole words first ("Cầu Giấy" before "Cầu Giấy Mới"), then any match;
    // spaces don't count, so "Hanoi" finds "Hà Nội".
    function matchNew(query: string): var {
        const key = plain(query);
        const tight = key.replace(/ /g, "");
        const score = name => name === key || name.endsWith(" " + key) ? 0
            : name.indexOf(key) >= 0 ? 1 : name.replace(/ /g, "").endsWith(tight) ? 1 : -1;
        const hits = [];
        for (const p of (newProvinces || [])) {
            const s = score(p.key);
            if (s >= 0) {
                hits.push({ s: s, place: place([p.name], qsTr("Vietnam")) });
            }
        }
        for (const w of (newWards || [])) {
            const s = score(w.key);
            if (s >= 0) {
                hits.push({ s: s + 0.5, place: place([w.name, w.province], qsTr("Vietnam")) });
            }
        }
        hits.sort((a, b) => a.s - b.s);
        return hits.slice(0, 5).map(h => h.place);
    }

    // The picked place's weather source, "wildos-openmeteo|lat|lon|name",
    // or "" when the map has none of its names. Nominatim allows a request a
    // second, so the fallbacks are tried a second apart.
    function resolve(chosen: var, done: var): void {
        const tries = [chosen.vn.query].concat(chosen.vn.fallbacks);
        const label = String(chosen.name).replace(/ \([^)]*\)$/, "");
        const next = () => {
            if (tries.length === 0) {
                done("");
                return;
            }
            const q = tries.shift();
            const request = new XMLHttpRequest();
            request.onreadystatechange = () => {
                if (request.readyState !== XMLHttpRequest.DONE) {
                    return;
                }
                let hit = null;
                try {
                    hit = request.status === 200 ? JSON.parse(request.responseText)[0] || null : null;
                } catch (e) {
                    hit = null;
                }
                if (hit && hit.lat && hit.lon) {
                    done("wildos-openmeteo|" + Number(hit.lat).toFixed(4) + "|" + Number(hit.lon).toFixed(4) + "|" + label);
                } else {
                    pause.callback = next;
                    pause.restart();
                }
            };
            request.open("GET", "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&countrycodes=vn&q=" + encodeURIComponent(q));
            request.setRequestHeader("User-Agent", vn.agent);
            request.send();
        };
        next();
    }

    Timer {
        id: pause
        property var callback: null
        interval: 1100
        onTriggered: callback()
    }
}
