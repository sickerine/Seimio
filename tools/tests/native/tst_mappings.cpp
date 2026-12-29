// The anime ids list (native/src/mappings.h): the list the app ships with, read with ARM's rules; the
// titles that opened as High School DxD on 2026-12-29 as themselves, with their seasons; what counts as
// anime for the streams; and Fribb asked for a newer list, which is taken only when it is fit, while a bad
// list or no answer leaves the one in hand. Run by tools/tests/native/run.sh.
#include <QtTest>
#include <QTemporaryDir>
#include "mappings.h"
#include "service.h"

using mappings::Index;
using mappings::Mappings;

static QString shipped() { return QFileInfo(QStringLiteral(__FILE__)).absolutePath() + "/../../../native/data/anime-ids.json"; }
static QByteArray readAll(const QString &path) { QFile f(path); f.open(QIODevice::ReadOnly); return f.readAll(); }
// the shipped list's own entries, as Fribb has them
static QJsonArray fribb() { static const QJsonArray list = QJsonDocument::fromJson(readAll(shipped())).object().value("list").toArray(); return list; }
// a list as the app ships one
static QByteArray wrapped(const QJsonArray &list, const QString &etag, qint64 listed) {
    return QJsonDocument(QJsonObject { { "etag", etag }, { "listed", double(listed) }, { "list", list } }).toJson(QJsonDocument::Compact);
}
static QJsonArray first(int n) { QJsonArray out; for (int k = 0; k < n && k < fribb().size(); k++) out << fribb()[k]; return out; }
static void write(const QString &path, const QByteArray &bytes) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(bytes); }
// what a Mappings answers with, once the list is in
static Index::Ptr asked(Mappings &m) {
    Index::Ptr got; bool came = false;
    QObject here;
    m.ask(&here, [&](Index::Ptr i) { got = i; came = true; });
    [&] { QTRY_VERIFY_WITH_TIMEOUT(came, 20000); }();
    return got;
}
static QString look(const Mappings &m, const char *key) { return m.look().value(key).toString(); }
// the season of each of a TVDB show's entries, by Kitsu id
static QMap<int, int> seasons(const Index &i, int tvdb) {
    QMap<int, int> out;
    for (const QJsonValue &v : i.show(tvdb)) out[v.toObject().value("kitsu").toInt()] = v.toObject().value("thetvdb-season").toInt(-1);
    return out;
}

class TestMappings : public QObject {
    Q_OBJECT
    std::shared_ptr<Index> m_shipped;
private slots:
    void initTestCase() {
        QString why;
        m_shipped = Index::read(readAll(shipped()), &why);
        QVERIFY2(m_shipped, qPrintable(why));
    }

    void theListItShipsWithIsFit() {
        QVERIFY2(m_shipped->size() > 25000, qPrintable(QString::number(m_shipped->size())));
        QCOMPARE(Index::unfit(*m_shipped, nullptr), QString());
        QVERIFY(!m_shipped->etag.isEmpty());
        QVERIFY(m_shipped->listed > 0);
    }
    // On 2026-12-29 ARM answered each of these with High School DxD's record (Kitsu 6550, TVDB 254653)
    void theTitlesThatOpenedAsHighSchoolDxDAreThemselves() {
        struct Want { int kitsu, anilist, tvdb, season; const char *imdb; };
        const Want want[] = { { 50988, 187316, 482279, 1, "tt42938834" },      // Gensou Suikoden
                              { 50793, 208044, 474303, 1, "tt40550160" },      // Rakudai Kenja no Gakuin Musou
                              { 49002, 178789, 371310, 3, "tt13293588" } };    // Mushoku Tensei, its third season
        for (const Want &w : want) {
            const QJsonObject e = m_shipped->ids("kitsu", w.kitsu);
            QCOMPARE(e.value("kitsu").toInt(), w.kitsu);
            QCOMPARE(e.value("anilist").toInt(), w.anilist);
            QCOMPARE(e.value("thetvdb").toInt(), w.tvdb);
            QCOMPARE(e.value("thetvdb-season").toInt(-1), w.season);
            QCOMPARE(e.value("imdb").toString(), QString(w.imdb));
            QVERIFY(e.value("thetvdb").toInt() != 254653);
            // and the other way, as the Anime tab asks
            QCOMPARE(m_shipped->ids("anilist", w.anilist).value("kitsu").toInt(), w.kitsu);
        }
    }
    void aShowHasItsSeasons() {
        // Mushoku Tensei: two parts of the first season, two of the second, then the third
        QCOMPARE(seasons(*m_shipped, 371310), (QMap<int, int> { { 42323, 1 }, { 43907, 1 }, { 45950, 2 }, { 47694, 2 }, { 49002, 3 } }));
        const QMap<int, int> titan = seasons(*m_shipped, 267440), dxd = seasons(*m_shipped, 254653);
        QCOMPARE(titan.value(7442), 1); QCOMPARE(titan.value(8671), 2); QCOMPARE(titan.value(13569), 3); QCOMPARE(titan.value(41487), 0);   // and a film
        QCOMPARE(titan.size(), 11);
        QCOMPARE(dxd.value(6550), 1); QCOMPARE(dxd.value(7258), 2); QCOMPARE(dxd.value(8514), 3); QCOMPARE(dxd.value(12677), 4);
        QVERIFY(!dxd.contains(50988) && !dxd.contains(50793) && !dxd.contains(49002));
        // a show of one season
        QCOMPARE(seasons(*m_shipped, 482279), (QMap<int, int> { { 50988, 1 } }));
    }
    // ARM's GET /imdb answered every IMDb id with Attack on Titan, so every film counted as anime
    void animeIsWhatTheListHas() {
        QVERIFY(m_shipped->anime("tt2560140"));         // Attack on Titan
        QVERIFY(m_shipped->anime("tt13293588"));        // Mushoku Tensei
        QVERIFY(!m_shipped->anime("tt0903747"));        // Breaking Bad
        QVERIFY(!m_shipped->anime("tt0111161"));        // The Shawshank Redemption
        QVERIFY(!m_shipped->anime(QString()));
    }
    // ARM gave a record for an id nobody has
    void anIdNobodyHasIsNoEntry() {
        QVERIFY(m_shipped->ids("kitsu", 49999999).isEmpty());
        QVERIFY(m_shipped->ids("kitsu", 0).isEmpty());
        QVERIFY(m_shipped->ids("kitsu", -7442).isEmpty());
        QVERIFY(m_shipped->ids("myanimelist", 16498).isEmpty());      // (asked by what it isn't kept by)
        QVERIFY(m_shipped->show(1).isEmpty());
        QVERIFY(m_shipped->show(0).isEmpty());
    }

    // ARM's src/update.ts: its handleBadValues, the first IMDb id, and an entry repeating an id left out
    void readWithARMsRules() {
        const QJsonArray list {
            QJsonObject { { "kitsu_id", 1 }, { "anilist_id", 10 }, { "tvdb_id", 100 }, { "season", QJsonObject { { "tvdb", 1 } } }, { "imdb_id", QJsonArray { "tt0000001", "tt0000002" } }, { "type", "TV" } },
            QJsonObject { { "kitsu_id", 2 }, { "anilist_id", 10 }, { "tvdb_id", 200 } },                    // AniList 10 again: left out whole
            QJsonObject { { "kitsu_id", 3 }, { "imdb_id", QJsonArray { "unknown", "tt0000003" } } },         // its first IMDb id means none
            QJsonObject { { "kitsu_id", 4 }, { "type", "tv special" }, { "tvdb_id", "12,13" } },             // words for none, and several in one
            QJsonObject { { "kitsu_id", 6 }, { "tvdb_id", 100 }, { "season", QJsonObject { { "tvdb", 0 } } }, { "imdb_id", QJsonArray { "tt0000001" } } },  // TVDB and IMDb ids are shared
            QJsonObject { { "mal_id", 5 }, { "anidb_id", 9 } },                                              // nothing that is read
            QJsonObject { { "kitsu_id", 7 }, { "mal_id", 5 } },                                              // MAL 5 again: left out
            QJsonObject { { "kitsu_id", 8 }, { "anilist_id", "10" } },                                       // "10" is not 10 (a JavaScript Set's way)
        };
        QString why;
        const auto i = Index::read(QJsonDocument(list).toJson(), &why);
        QVERIFY2(i, qPrintable(why));
        QCOMPARE(i->ids("kitsu", 1), (QJsonObject { { "kitsu", 1 }, { "anilist", 10 }, { "thetvdb", 100 }, { "thetvdb-season", 1 }, { "imdb", "tt0000001" }, { "media", "TV" } }));
        QVERIFY(i->ids("kitsu", 2).isEmpty());
        QCOMPARE(i->ids("anilist", 10).value("kitsu").toInt(), 1);
        QVERIFY(i->ids("kitsu", 3).value("imdb").isNull());
        QVERIFY(i->anime("tt0000003") && i->anime("tt0000002"));
        const QJsonObject four = i->ids("kitsu", 4);
        QVERIFY(four.value("media").isNull()); QVERIFY(four.value("thetvdb").isNull()); QVERIFY(four.value("thetvdb-season").isNull());
        QCOMPARE(seasons(*i, 100), (QMap<int, int> { { 1, 1 }, { 6, 0 } }));
        QVERIFY(i->ids("kitsu", 7).isEmpty());
        QCOMPARE(i->ids("kitsu", 8).value("anilist").toInt(), 10);
        QCOMPARE(i->size(), 5);
        // the trimmed copy reads back the same
        const auto again = Index::read(i->kept(), &why);
        QVERIFY2(again, qPrintable(why));
        for (int k : { 1, 3, 4, 6, 8 }) QCOMPARE(again->ids("kitsu", k), i->ids("kitsu", k));
        QCOMPARE(seasons(*again, 100), seasons(*i, 100));
        QVERIFY(again->anime("tt0000003") && again->anime("tt0000002") && !again->anime("tt0000009"));
    }
    void theTrimmedCopyOfTheShippedListIsTheSame() {
        QString why;
        const auto again = Index::read(m_shipped->kept(), &why);
        QVERIFY2(again, qPrintable(why));
        QCOMPARE(again->size(), m_shipped->size());
        QCOMPARE(again->etag, m_shipped->etag); QCOMPARE(again->listed, m_shipped->listed);
        for (int k : { 50988, 50793, 49002, 7442, 6550 }) QCOMPARE(again->ids("kitsu", k), m_shipped->ids("kitsu", k));
        QCOMPARE(again->show(267440), m_shipped->show(267440));
        QVERIFY(m_shipped->kept().size() < readAll(shipped()).size() / 4);
    }

    void aListThatIsNotFitIsRefused() {
        QString why;
        QVERIFY(!Index::read("<html>rate limited</html>", &why)); QVERIFY(why.startsWith("not JSON"));
        QVERIFY(!Index::read("{\"message\":\"Validation error\"}", &why)); QCOMPARE(why, QString("not a list"));
        // cut short
        const auto shortList = Index::read(QJsonDocument(first(1000)).toJson(), &why);
        QVERIFY(Index::unfit(*shortList, nullptr).startsWith("it has "));
        // much shorter than the last (Fribb's is in AniDB order, so the known titles are in its first part)
        const auto shorter = Index::read(QJsonDocument(first(fribb().size() * 8 / 10)).toJson(), &why);
        QCOMPARE(Index::unfit(*shorter, nullptr), QString());
        QVERIFY(Index::unfit(*shorter, m_shipped.get()).contains("the last had"));
        // a title somewhere else: Attack on Titan at High School DxD's show, as ARM's answers had it
        QJsonArray moved;
        for (const QJsonValue &v : fribb()) { QJsonObject o = v.toObject(); if (o.value("kitsu_id").toInt() == 7442) o["tvdb_id"] = 254653; moved << o; }
        QVERIFY(Index::unfit(*Index::read(QJsonDocument(moved).toJson(), &why), m_shipped.get()).startsWith("Attack on Titan isn't"));
        // one kind of id gone, or a fifth of it, with every entry there
        for (const char *field : { "kitsu_id", "anilist_id", "tvdb_id", "imdb_id" }) for (int every : { 1, 5 }) {
            QJsonArray without; int n = 0;
            for (const QJsonValue &v : fribb()) {
                QJsonObject o = v.toObject();
                const int k = o.value("kitsu_id").toInt();
                if (k != 7442 && k != 8671 && k != 6550 && n++ % every == 0) o.remove(field);
                without << o;
            }
            const QString said = Index::unfit(*Index::read(QJsonDocument(without).toJson(QJsonDocument::Compact), &why), m_shipped.get());
            QVERIFY2(said.startsWith("it has "), field);
        }
        // every entry the one record, as ARM's GET was: one entry is left
        QJsonArray same; for (int k = 0; k < 30000; k++) same << fribb()[500];
        const auto one = Index::read(QJsonDocument(same).toJson(), &why);
        QCOMPARE(one->size(), 1);
        QVERIFY(!Index::unfit(*one, m_shipped.get()).isEmpty());
    }

    // ---- where the list comes from, and asking Fribb for a newer one ---------------------------------------
    void askingBeforeTheListIsInIsAnsweredOnceItIs() {
        QTemporaryDir dir;
        write(dir.filePath("bundled.json"), readAll(shipped()));
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), QString() });
        int answers = 0; Index::Ptr got;
        QObject here;
        m.ask(&here, [&](Index::Ptr i) { answers++; got = i; });
        QTest::qWait(50);
        QCOMPARE(answers, 0);
        m.start(false);
        QTRY_COMPARE_WITH_TIMEOUT(answers, 1, 20000);
        QCOMPARE(got->size(), m_shipped->size());
        QCOMPARE(look(m, "from"), QString("bundled"));
        // and the trimmed copy is kept for the next start, which reads it
        QTRY_VERIFY(QFile::exists(dir.filePath("kept.json")));
        Mappings next({ dir.filePath("bundled.json"), dir.filePath("kept.json"), QString() });
        next.start(false);
        QCOMPARE(asked(next)->ids("kitsu", 49002), m_shipped->ids("kitsu", 49002));
        QCOMPARE(look(next, "from"), QString("kept"));
    }
    void withNoListAtAllEveryIdIsNoEntry() {
        QTemporaryDir dir;
        Mappings m({ dir.filePath("none.json"), dir.filePath("kept.json"), QString() });
        m.start(false);
        const Index::Ptr i = asked(m);
        QVERIFY(i); QCOMPARE(i->size(), 0);
        QVERIFY(i->ids("kitsu", 7442).isEmpty());
        QVERIFY(!look(m, "unread").isEmpty());
    }
    void aNewerBundledListWinsOverAnOlderKeptOne() {
        QTemporaryDir dir;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "\"bundled\"", 2000));
        Index older = *m_shipped; older.etag = "\"kept\""; older.listed = 1000;
        write(dir.filePath("kept.json"), older.kept());
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), QString() });
        m.start(false);
        QCOMPARE(asked(m)->etag, QString("\"bundled\""));
        QCOMPARE(look(m, "from"), QString("bundled"));
    }
    void aKeptListThatCantBeReadGivesWayToTheBundledOne() {
        QTemporaryDir dir;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "\"bundled\"", 2000));
        write(dir.filePath("kept.json"), "{\"etag\":\"x\",\"listed\":9000,\"rows\":[[7442,16498,");     // cut off as it was written
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), QString() });
        m.start(false);
        QCOMPARE(asked(m)->etag, QString("\"bundled\""));
        QVERIFY(look(m, "unread").startsWith("kept: not JSON"));
    }

    void aNewerListIsTakenAndKept() {
        QTemporaryDir dir; Service s;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "\"old\"", 1000));
        QJsonArray newer = fribb(); newer << QJsonObject { { "kitsu_id", 49999990 }, { "anilist_id", 499999990 }, { "type", "TV" } };    // a title added
        s.lines["/list"] = { { 200, QJsonDocument(newer).toJson(QJsonDocument::Compact), "ETag: \"new\"\r\n", 0 } };
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), s.at("/list") });
        m.start(true, 0);
        const Index::Ptr first = asked(m);
        QCOMPARE(first->etag, QString("\"old\""));
        QTRY_COMPARE_WITH_TIMEOUT(look(m, "check"), QString("taken"), 20000);
        QVERIFY(s.heads.first().contains("If-None-Match: \"old\""));
        const Index::Ptr now = m.now();
        QCOMPARE(now->etag, QString("\"new\""));
        QCOMPARE(now->ids("kitsu", 49999990).value("anilist").toInt(), 499999990);
        QCOMPARE(look(m, "from"), QString("fribb"));
        // what was handed out before stays as it was
        QVERIFY(first->ids("kitsu", 49999990).isEmpty());
        // and the next start reads it
        QTRY_VERIFY(Index::read(readAll(dir.filePath("kept.json")), nullptr) && Index::read(readAll(dir.filePath("kept.json")), nullptr)->etag == "\"new\"");
        Mappings next({ dir.filePath("bundled.json"), dir.filePath("kept.json"), QString() });
        next.start(false);
        QCOMPARE(asked(next)->ids("kitsu", 49999990).value("anilist").toInt(), 499999990);
    }
    void anUnchangedListIsA304() {
        QTemporaryDir dir; Service s;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "W/\"same\"", 1000));
        s.lines["/list"] = { { 304, "", "", 0 } };
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), s.at("/list") });
        m.start(true, 0);
        const Index::Ptr first = asked(m);
        QTRY_COMPARE_WITH_TIMEOUT(look(m, "check"), QString("unchanged"), 20000);
        QVERIFY(s.heads.first().contains("If-None-Match: W/\"same\""));
        QVERIFY(m.now() == first);
    }
    void aBadListLeavesTheOneInHand() {
        QTemporaryDir dir; Service s;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "\"old\"", 1000));
        QJsonArray moved;
        for (const QJsonValue &v : fribb()) { QJsonObject o = v.toObject(); if (o.value("kitsu_id").toInt() == 7442) o["tvdb_id"] = 254653; moved << o; }
        s.lines["/list"] = { { 200, QJsonDocument(moved).toJson(QJsonDocument::Compact), "ETag: \"bad\"\r\n", 0 },
                             { 200, "{\"message\":\"Validation error\"}", "", 0 },
                             { 200, QJsonDocument(first(500)).toJson(QJsonDocument::Compact), "", 0 } };
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), s.at("/list") });
        m.start(true, 0);
        const Index::Ptr first = asked(m);
        QTRY_VERIFY_WITH_TIMEOUT(look(m, "check").startsWith("refused: Attack on Titan isn't"), 20000);
        QVERIFY(m.now() == first);
        m.check();
        QTRY_COMPARE_WITH_TIMEOUT(look(m, "check"), QString("refused: not a list"), 20000);
        m.check();
        QTRY_VERIFY_WITH_TIMEOUT(look(m, "check").startsWith("refused: it has "), 20000);
        QVERIFY(m.now() == first);
        QCOMPARE(m.now()->ids("kitsu", 7442).value("thetvdb").toInt(), 267440);
        // nothing of them is kept: the next start has the old list
        QTRY_VERIFY(QFile::exists(dir.filePath("kept.json")));        // (the trimmed copy of the bundled one)
        QCOMPARE(Index::read(readAll(dir.filePath("kept.json")), nullptr)->etag, QString("\"old\""));
    }
    void noAnswerLeavesTheOneInHand() {
        QTemporaryDir dir; Service s;
        write(dir.filePath("bundled.json"), wrapped(fribb(), "\"old\"", 1000));
        s.lines["/list"] = { { 0, "", "", 0 }, { 500, "down", "", 0 } };
        Mappings m({ dir.filePath("bundled.json"), dir.filePath("kept.json"), s.at("/list") });
        m.start(true, 0);
        const Index::Ptr first = asked(m);
        QTRY_VERIFY_WITH_TIMEOUT(look(m, "check").startsWith("no list"), 20000);
        m.check();
        QTRY_VERIFY_WITH_TIMEOUT(look(m, "check").startsWith("no list: 500"), 20000);
        QVERIFY(m.now() == first);
        // and no network: the TV can't find Fribb's host
        Mappings off({ dir.filePath("bundled.json"), dir.filePath("kept2.json"), "https://raw.githubusercontent.invalid/list" });
        off.start(true, 0);
        const Index::Ptr there = asked(off);
        QTRY_VERIFY_WITH_TIMEOUT(look(off, "check").startsWith("no list"), 20000);
        QVERIFY(off.now() == there);
        QCOMPARE(off.now()->ids("kitsu", 49002).value("thetvdb").toInt(), 371310);
    }
};

QTEST_MAIN(TestMappings)
#include "tst_mappings.moc"
