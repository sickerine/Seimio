// An anime's page is the title that was opened, put together from the anime ids list (native/src/mappings.h):
// on 2026-12-29 ARM answered every id with the record it had served last, and each of these opened as
// High School DxD. Each is its own title here, with its own seasons, and rests on the episode the
// account is on in it (the previews' account has all three on Continue Watching), so what plays and
// what is marked is its own. A Kitsu title the list doesn't have yet is a page of its own Kitsu listing.
// The answers are the previews' recordings (check.sh runs the tests with SEIMIO_REPLAY).
import QtQuick 2.12
import QtTest 1.2
import Seimio.Data 1.0

TestCase {
    name: "AnimeIds"
    Catalog { id: catalog; today: "2026-11-16" }
    SignalSpy { id: ready; target: catalog; signalName: "franchiseReady" }
    SignalSpy { id: failed; target: catalog; signalName: "franchiseFailed" }
    function initTestCase() { tryVerify(function () { return catalog.ready }, 15000, "Home's data came, from the recordings") }
    function page(id) {
        catalog.loadFranchise({ id: id, type: "series", name: id });
        tryVerify(function () { return catalog.franchise(id) !== undefined }, 10000, id + " was put together");
        compare(failed.count, 0, failed.count ? failed.signalArguments[0][1] : "");
        return catalog.franchise(id);
    }
    function ids(show) { return show.entries.map(function (e) { return e.id }) }
    // the entries each numbered season is made of, by their ids
    function seasons(show) {
        var out = {};
        show.seasons.forEach(function (s) {
            if (!s.season) return;
            var e = {}; s.episodes.forEach(function (x) { e[show.entries[x.entry].id] = true });
            out[s.season] = Object.keys(e).sort();
        });
        return out;
    }
    function episode(show, id) { var found = null; show.seasons.forEach(function (s) { s.episodes.forEach(function (e) { if (e.id === id) found = e }) }); return found }

    function test_eachIsItsOwnTitleWithItsOwnSeasonsAndWhereTheAccountIsInIt_data() {
        return [
            { tag: "Rakudai Kenja", id: "kitsu:50793", name: "Rakudai Kenja", seasons: { 1: ["kitsu:50793"] }, at: "kitsu:50793:10" },
            { tag: "Gensou Suikoden", id: "kitsu:50988", name: "Suikoden", seasons: { 1: ["kitsu:50988"] }, at: "kitsu:50988:6" },
            { tag: "Mushoku Tensei 3", id: "kitsu:49002", name: "Mushoku Tensei",
              seasons: { 1: ["kitsu:42323", "kitsu:43907"], 2: ["kitsu:45950", "kitsu:47694"], 3: ["kitsu:49002"] }, at: "kitsu:49002:14" },
        ];
    }
    function test_eachIsItsOwnTitleWithItsOwnSeasonsAndWhereTheAccountIsInIt(d) {
        var p = page(d.id);
        compare(p.item.id, d.id, "the page is the title opened");
        verify(ids(p.show).indexOf("kitsu:6550") < 0, "High School DxD is no part of it");
        verify(p.show.name.indexOf("High School DxD") < 0, p.show.name);
        verify(p.show.name.indexOf(d.name) >= 0 || p.item.name.indexOf(d.name) >= 0 || p.show.entries[0].title.indexOf(d.name) >= 0, p.show.name);
        compare(JSON.stringify(seasons(p.show)), JSON.stringify(d.seasons));
        // where the account is: the page opens on it, and it is the title's own episode
        compare(p.show.current, d.at);
        compare(p.item.video, d.at);
        verify(episode(p.show, d.at) !== null, d.at + " is on the page");
    }
    function test_aKitsuTitleTheListDoesNotHaveIsItsOwnListing() {
        var p = page("kitsu:51299");                    // Disney Twisted-Wonderland CMs: on Kitsu since 2026-12, not in the list
        compare(p.item.id, "kitsu:51299");
        compare(ids(p.show).join(","), "kitsu:51299");
        compare(p.show.seasons.length, 1);
        compare(p.show.seasons[0].episodes.length, 45);
    }
}
