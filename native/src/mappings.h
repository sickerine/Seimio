#pragma once
// Mappings: an anime's ids in the services the app joins (Kitsu, AniList, IMDb, and its TVDB show with
// its season there), and every entry of a TVDB show. They come from Fribb's anime-lists
// (github.com/Fribb/anime-lists, anime-list-mini.json), the community list behind ARM, held here, so a
// franchise, the Anime tab's Kitsu ids and the streams' "is this anime" ask nothing of the network.
//
// Why held: on 2026-12-29 ARM (arm.haglund.dev), which served this list, answered every GET with
// whatever record it had last served (asked for any Kitsu, AniList or MAL id, it gave Toilet-bound
// Hanako-kun; for any TVDB or IMDb id, Attack on Titan), and its Cloudflare cache kept each wrong answer
// six hours. Every anime the TV opened came up as High School DxD, the record of the moment, and every
// film counted as anime. ARM's POST answered right all along: its data was Fribb's, as this is.
//
// The list is read with ARM's rules (its src/update.ts, 2026-12-17), so an answer here is the one ARM
// gives when it works: a value of "", "unknown", "tv special" or one with a comma is none; an entry's
// IMDb id is the first of its list; a later entry that repeats an id of an earlier one (any but its IMDb
// and TVDB ids, its TMDB ids and its type) is left out whole. Checked against ARM's POST on 300 random
// Kitsu and AniList ids the day it was written: the same on every field the app reads.
//
// Where it comes from, newest first:
//   - the list as last taken from Fribb, in the app's data folder (`kept`, trimmed to what is read);
//   - the one the app ships with (`bundled`, native/data/anime-ids.json, tools/anime-ids.sh);
// and once those are in, Fribb is asked whether it has a newer one (by its ETag, so an unchanged list
// is a 304 of no bytes): a minute after the app starts, then once a day. Fribb takes its sources in
// once a week. A new list is taken only when it is fit (`unfit`): long enough, not much shorter than
// the last in entries or in any kind of id, and with the titles every list has where they belong (Attack on Titan and High School DxD
// at their TVDB shows and seasons). A list that isn't, or no answer, leaves the one in hand as it was.
//
// Every answer is for the id it was asked about: an entry is given only when its own id is that one,
// and an id the list doesn't have is no entry (ARM gave a record for an id nobody has). A Kitsu title
// with none is still a page, of its own Kitsu listing alone (Franchise).
//
// Ask with `ask`, from any thread: the answer comes on the asker's thread, on a later turn, once the list
// is in. The list is never changed in hand: a newer one replaces it whole, and what was handed out stays
// as it was for whoever holds it (a franchise is put together from one list throughout).
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <functional>
#include <memory>
#include <tuple>
#include "net.h"

namespace mappings {

// one title as the list has it; 0 (a season: -1) and empty for what it doesn't say
struct Entry { int kitsu = 0, anilist = 0, tvdb = 0, season = -1; QString media; QStringList imdb; };

class Index {
public:
    using Ptr = std::shared_ptr<const Index>;
    QString etag;                       // Fribb's for this list: asked with, an unchanged list is a 304
    qint64 listed = 0;                  // when it was taken from Fribb (ms since 1970)

    int size() const { return m_entries.size(); }
    // An entry as ARM gives it ("kitsu", "anilist", "imdb", "thetvdb", "thetvdb-season", "media"; null for
    // what it doesn't say), by its Kitsu or AniList id (`source`: "kitsu", "anilist"); {} when the list
    // has no entry of that id.
    QJsonObject ids(const QString &source, int id) const {
        const QHash<int, int> &by = source == QLatin1String("kitsu") ? m_kitsu : source == QLatin1String("anilist") ? m_anilist : m_none;
        const int at = id > 0 ? by.value(id, -1) : -1;
        if (at < 0) return QJsonObject();
        const Entry &e = m_entries[at];
        if ((source == QLatin1String("kitsu") ? e.kitsu : e.anilist) != id) return QJsonObject();       // (never: by how it is made)
        return shape(e);
    }
    // every entry of a TVDB show, in the list's order (ARM's GET /thetvdb)
    QJsonArray show(int tvdb) const {
        QJsonArray out;
        for (int at : m_tvdb.value(tvdb)) if (m_entries[at].tvdb == tvdb) out << shape(m_entries[at]);
        return out;
    }
    // whether an IMDb id is an anime's: any entry lists it among its IMDb ids
    bool anime(const QString &imdb) const { return !imdb.isEmpty() && m_imdb.contains(imdb); }

    // A list as it is written: Fribb's own (an array of its entries), the one the app ships with (that
    // array as `list`, with its `etag` and `listed`), or the app's own trimmed copy (`rows`). Null, and
    // why, when it is none of those.
    static std::shared_ptr<Index> read(const QByteArray &json, QString *why) {
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
        auto index = std::make_shared<Index>();
        if (doc.isArray()) index->fromFribb(doc.array());
        else if (doc.isObject() && doc.object().value("list").isArray()) index->fromFribb(doc.object().value("list").toArray());
        else if (doc.isObject() && doc.object().value("rows").isArray()) index->fromRows(doc.object().value("rows").toArray());
        else { if (why) *why = error.error != QJsonParseError::NoError ? "not JSON: " + error.errorString() : QStringLiteral("not a list"); return nullptr; }
        index->etag = doc.object().value("etag").toString();
        index->listed = qint64(doc.object().value("listed").toDouble());
        index->link();
        return index;
    }
    // the trimmed copy kept on disk: what is read and nothing else (a fifth of Fribb's size)
    QByteArray kept() const {
        QJsonArray rows;
        for (const Entry &e : m_entries) {
            QJsonArray r { e.kitsu, e.anilist, e.tvdb, e.season, e.media };
            for (const QString &i : e.imdb) r << i;
            rows << r;
        }
        return QJsonDocument(QJsonObject { { "etag", etag }, { "listed", double(listed) }, { "rows", rows } }).toJson(QJsonDocument::Compact);
    }
    // Why `next` is no list to take, after `last` (none: the first), or "" when it is one. A list that ARM's
    // way of failing had made, or one cut short, fails here.
    static QString unfit(const Index &next, const Index *last) {
        if (next.size() < kAtLeast) return QString("it has %1 entries").arg(next.size());
        if (last && next.size() < last->size() * 9 / 10) return QString("it has %1 entries, the last had %2").arg(next.size()).arg(last->size());
        // (and each kind of id by itself: a list whose IMDb ids had gone would have every entry and no anime by them)
        const auto kinds = { std::make_tuple("Kitsu ids", next.m_kitsu.size(), last ? last->m_kitsu.size() : 0), std::make_tuple("AniList ids", next.m_anilist.size(), last ? last->m_anilist.size() : 0),
                             std::make_tuple("TVDB shows", next.m_tvdb.size(), last ? last->m_tvdb.size() : 0), std::make_tuple("IMDb ids", next.m_imdb.size(), last ? last->m_imdb.size() : 0) };
        for (const auto &k : kinds)
            if (!std::get<1>(k) || std::get<1>(k) < std::get<2>(k) * 9 / 10) return QString("it has %1 %2, the last had %3").arg(std::get<1>(k)).arg(std::get<0>(k)).arg(std::get<2>(k));
        struct Known { int kitsu, anilist, tvdb, season; const char *name; };
        static const Known known[] = { { 7442, 16498, 267440, 1, "Attack on Titan" }, { 8671, 20958, 267440, 2, "Attack on Titan season 2" },
                                       { 6550, 11617, 254653, 1, "High School DxD" } };
        for (const Known &k : known) {
            const QJsonObject e = next.ids("kitsu", k.kitsu);
            if (e.value("anilist").toInt() != k.anilist || e.value("thetvdb").toInt() != k.tvdb || e.value("thetvdb-season").toInt(-1) != k.season)
                return QString("%1 isn't Kitsu %2, AniList %3, TVDB %4 season %5 in it").arg(k.name).arg(k.kitsu).arg(k.anilist).arg(k.tvdb).arg(k.season);
            bool listed = false;
            for (const QJsonValue &v : next.show(k.tvdb)) listed = listed || v.toObject().value("kitsu").toInt() == k.kitsu;
            if (!listed) return QString("%1 isn't among TVDB %2's entries").arg(k.name).arg(k.tvdb);
        }
        return QString();
    }
    static constexpr int kAtLeast = 20000;          // Fribb's had 40,072 on 2026-12-29

private:
    QVector<Entry> m_entries;
    QHash<int, int> m_kitsu, m_anilist, m_none;
    QHash<int, QVector<int>> m_tvdb;
    QSet<QString> m_imdb;

    static QJsonObject shape(const Entry &e) {
        auto id = [](int v) { return v > 0 ? QJsonValue(v) : QJsonValue(); };
        return QJsonObject { { "kitsu", id(e.kitsu) }, { "anilist", id(e.anilist) }, { "thetvdb", id(e.tvdb) },
                             { "thetvdb-season", e.season >= 0 ? QJsonValue(e.season) : QJsonValue() },
                             { "imdb", e.imdb.isEmpty() || e.imdb.first().isEmpty() ? QJsonValue() : QJsonValue(e.imdb.first()) },
                             { "media", e.media.isEmpty() ? QJsonValue() : QJsonValue(e.media) } };
    }
    // ARM's handleBadValues: a word that means none, or a value that is several
    static QJsonValue good(const QJsonValue &v) {
        if (!v.isString()) return v;
        const QString s = v.toString();
        return s.isEmpty() || s == QLatin1String("unknown") || s == QLatin1String("tv special") || s.contains(',') ? QJsonValue() : v;
    }
    static int number(const QJsonValue &v) { const QJsonValue g = good(v); return g.isNull() || g.isUndefined() ? 0 : g.toVariant().toInt(); }
    void fromFribb(const QJsonArray &list) {
        // the ids a title has alone (ARM's Source less its NonUniqueFields): a later entry with one taken is left out
        static const char *own[] = { "anidb_id", "anilist_id", "anime-planet_id", "animecountdown_id", "animenewsnetwork_id", "anisearch_id",
                                     "kitsu_id", "livechart_id", "mal_id", "simkl_id" };
        QSet<QString> seen;
        QHash<QString, QString> media;              // (one copy of each word)
        m_entries.reserve(list.size());
        for (const QJsonValue &v : list) {
            const QJsonObject o = v.toObject();
            QStringList mine; bool taken = false;
            for (const char *f : own) {
                const QJsonValue g = good(o.value(QLatin1String(f)));
                if (g.isNull() || g.isUndefined()) continue;
                // (by the value and its kind, as a JavaScript Set tells them: 5 and "5" are two)
                const QString k = QLatin1String(f) + (g.isDouble() ? "#" + QString::number(g.toDouble(), 'g', 17) : "$" + g.toString());
                if (seen.contains(k)) { taken = true; break; }
                mine << k;
            }
            if (taken) continue;
            for (const QString &k : mine) seen << k;
            Entry e;
            e.kitsu = number(o.value("kitsu_id")); e.anilist = number(o.value("anilist_id")); e.tvdb = number(o.value("tvdb_id"));
            const QJsonValue season = good(o.value("season").toObject().value("tvdb"));
            e.season = season.isDouble() || season.isString() ? season.toVariant().toInt() : -1;
            const QJsonValue type = good(o.value("type"));
            if (type.isString()) e.media = media.insert(type.toString(), type.toString()).value();
            // (the first is ARM's, none when it means none; all of them say the title is anime)
            const QJsonValue imdb = o.value("imdb_id");
            const QJsonArray ids = imdb.isArray() ? imdb.toArray() : imdb.isString() ? QJsonArray { imdb } : QJsonArray();
            for (const QJsonValue &i : ids) { const QJsonValue g = good(i); e.imdb << (g.isString() ? g.toString() : QString()); }
            while (!e.imdb.isEmpty() && e.imdb.last().isEmpty()) e.imdb.removeLast();
            add(e);
        }
    }
    void fromRows(const QJsonArray &rows) {
        QHash<QString, QString> media;
        m_entries.reserve(rows.size());
        for (const QJsonValue &v : rows) {
            const QJsonArray r = v.toArray();
            Entry e; e.kitsu = r.at(0).toInt(); e.anilist = r.at(1).toInt(); e.tvdb = r.at(2).toInt(); e.season = r.at(3).toInt(-1);
            const QString m = r.at(4).toString(); if (!m.isEmpty()) e.media = media.insert(m, m).value();
            for (int i = 5; i < r.size(); i++) e.imdb << r.at(i).toString();
            add(e);
        }
    }
    // an entry nothing here asks by, or that says nothing of what is read, is not kept
    void add(const Entry &e) {
        const bool any = std::any_of(e.imdb.begin(), e.imdb.end(), [](const QString &i) { return !i.isEmpty(); });
        if (e.kitsu || e.anilist || e.tvdb || any) m_entries << e;
    }
    void link() {
        for (int at = 0; at < m_entries.size(); at++) {
            const Entry &e = m_entries[at];
            // (an id two entries have, as 10 and "10", is the first's: ARM's first row)
            if (e.kitsu && !m_kitsu.contains(e.kitsu)) m_kitsu.insert(e.kitsu, at);
            if (e.anilist && !m_anilist.contains(e.anilist)) m_anilist.insert(e.anilist, at);
            if (e.tvdb) m_tvdb[e.tvdb] << at;
            for (const QString &i : e.imdb) if (!i.isEmpty()) m_imdb << i;
        }
    }
};

class Mappings : public QObject {
public:
    // `bundled`: the list the app ships with; `kept`: where the last one taken is kept; `url`: Fribb's
    struct Places { QString bundled, kept, url; };
    static constexpr const char *kFribb = "https://raw.githubusercontent.com/Fribb/anime-lists/master/anime-list-mini.json";
    static constexpr int kFirstCheckMs = 60 * 1000, kEveryMs = 24 * 60 * 60 * 1000;

    explicit Mappings(const Places &places, QObject *parent = nullptr) : QObject(parent), m_places(places), m_net(nullptr, this) {
        m_every.setInterval(kEveryMs);
        connect(&m_every, &QTimer::timeout, this, [this] { check(); });
        m_look = QVariantMap { { "bundled", places.bundled }, { "kept", places.kept } };
    }

    // Reads the list it has (the newer of the kept and the bundled one that is fit), then, with `checks`,
    // asks Fribb `firstMs` later and every day after. Call once, on this object's thread.
    void start(bool checks, int firstMs = kFirstCheckMs) {
        const Places places = m_places;
        QPointer<Mappings> self(this);
        query::onPool([self, places, checks, firstMs] {
            QString from, why;
            auto index = readFirst(places, &from, &why);
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, index, from, why, checks, firstMs] {
                if (!self) return;
                self->took(index, from, why);
                if (index && from == "bundled" && !self->m_places.kept.isEmpty()) self->keep(index);     // (the next start reads the trimmed copy)
                if (checks) { QTimer::singleShot(firstMs, self, [self] { if (self) self->check(); }); self->m_every.start(); }
            }, Qt::QueuedConnection);
        });
    }
    // `use(list)` on `context`'s thread, on a later turn, once the list is in (an empty one if none could be read)
    void ask(QObject *context, std::function<void(Index::Ptr)> use) {
        QMutexLocker here(&m_lock);
        if (m_ready) { answer(context, std::move(use), m_index); return; }
        m_waiting.push_back({ QPointer<QObject>(context), std::move(use) });
    }
    Index::Ptr now() const { QMutexLocker here(&m_lock); return m_index; }
    // what the lab report shows (`mappings`): where the list in hand came from, its size and date, and how
    // the last check of Fribb went
    QVariantMap look() const { QMutexLocker here(&m_lock); return m_look; }

    // Asks Fribb whether it has a newer list than the one in hand, and takes it if it is fit.
    void check() {
        if (m_checking) return;
        m_checking = true;
        const Index::Ptr last = now();
        Net::Headers with;
        if (last && !last->etag.isEmpty()) with << qMakePair(QByteArray("If-None-Match"), last->etag.toUtf8());
        QPointer<Mappings> self(this);
        m_net.get(m_places.url, with, [self, last](const Net::Received &r) {
            if (!self) return;
            const QString at = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            if (r.status == 304) { self->noted(at, "unchanged"); return; }
            if (!r.ok) { self->noted(at, "no list: " + (r.status ? QString::number(r.status) + " " : QString()) + r.error); return; }
            QString etag;
            for (const auto &h : r.headers) if (h.first.toLower() == "etag") etag = QString::fromUtf8(h.second);
            const QByteArray body = r.body;
            query::onPool([self, body, etag, last, at] {
                QString why;
                std::shared_ptr<Index> next = Index::read(body, &why);
                if (next) { why = Index::unfit(*next, last.get()); next->etag = etag; next->listed = QDateTime::currentMSecsSinceEpoch(); }
                if (!self) return;
                QMetaObject::invokeMethod(self, [self, next, why, at] {
                    if (!self) return;
                    if (!next || !why.isEmpty()) { self->noted(at, "refused: " + why); return; }
                    self->took(next, "fribb", QString());
                    self->keep(next);
                    self->noted(at, "taken");
                }, Qt::QueuedConnection);
            });
        });
    }

    // The app's: the one the plugin was told it ships with (`bundle`), kept in the app's data folder,
    // checked against Fribb except in a preview (whose renders are made from the bundled list alone).
    static void bundle(const QString &path) { bundledPath() = path; }
    static Mappings *app() {
        static Mappings *one = [] {
            const bool fixed = Net::replaying();
            auto *m = new Mappings({ bundledPath(), fixed ? QString() : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/anime-ids.json", kFribb });
            if (QCoreApplication *a = QCoreApplication::instance()) { m->moveToThread(a->thread()); m->setParent(a); }
            QMetaObject::invokeMethod(m, [m, fixed] { m->start(!fixed); }, Qt::QueuedConnection);
            return m;
        }();
        return one;
    }
    // `use(list)` with the app's list, as `ask`
    static void with(QObject *context, std::function<void(Index::Ptr)> use) { app()->ask(context, std::move(use)); }

private:
    struct Waiting { QPointer<QObject> context; std::function<void(Index::Ptr)> use; };
    Places m_places;
    Net m_net;
    QTimer m_every { this };
    bool m_checking = false;
    mutable QMutex m_lock;                          // over what follows: asked from any thread
    bool m_ready = false;
    Index::Ptr m_index;
    std::vector<Waiting> m_waiting;
    QVariantMap m_look;

    static QString &bundledPath() { static QString path; return path; }
    static void answer(QObject *context, std::function<void(Index::Ptr)> use, Index::Ptr index) {
        if (context) QMetaObject::invokeMethod(context, [use, index] { use(index); }, Qt::QueuedConnection);
    }
    // when a list file was taken, from its first or last bytes (`listed` is written before the entries or,
    // in key order, after them), without reading it all
    static qint64 listedIn(const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return -1;
        QByteArray ends = f.read(512);
        if (f.size() > 512) { f.seek(qMax<qint64>(512, f.size() - 512)); ends += f.read(512); }
        const QRegularExpressionMatch m = QRegularExpression("\"listed\":(\\d+)").match(QString::fromUtf8(ends));
        return m.hasMatch() ? m.captured(1).toLongLong() : 0;
    }
    static std::shared_ptr<Index> readFit(const QString &path, QString *why) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { *why = "can't read " + path; return nullptr; }
        std::shared_ptr<Index> index = Index::read(f.readAll(), why);
        if (index) { *why = Index::unfit(*index, nullptr); if (!why->isEmpty()) index = nullptr; }
        return index;
    }
    // the newer of the kept list and the bundled one, or the other when that one can't be read or isn't fit
    static std::shared_ptr<Index> readFirst(const Places &places, QString *from, QString *why) {
        const qint64 kept = places.kept.isEmpty() ? -1 : listedIn(places.kept), bundled = listedIn(places.bundled);
        QStringList order;
        if (kept >= 0 && kept >= bundled) order << "kept" << "bundled"; else order << "bundled" << "kept";
        QStringList whys;
        for (const QString &which : order) {
            const QString path = which == "kept" ? places.kept : places.bundled;
            if (path.isEmpty() || (which == "kept" ? kept : bundled) < 0) continue;
            QString w;
            if (auto index = readFit(path, &w)) { *from = which; *why = whys.join("; "); return index; }
            whys << which + ": " + w;
        }
        *why = whys.isEmpty() ? QStringLiteral("no list to read") : whys.join("; ");
        return nullptr;
    }
    void took(std::shared_ptr<Index> index, const QString &from, const QString &why) {
        std::vector<Waiting> waiting;
        {
            QMutexLocker here(&m_lock);
            if (index) {
                m_index = index;
                m_look["from"] = from; m_look["entries"] = index->size(); m_look["etag"] = index->etag;
                m_look["listed"] = QDateTime::fromMSecsSinceEpoch(index->listed, Qt::UTC).toString(Qt::ISODate);
                if (why.isEmpty()) m_look.remove("unread");
            } else if (!m_index) m_index = std::make_shared<Index>();
            if (!why.isEmpty()) m_look["unread"] = why;
            m_ready = true;
            waiting.swap(m_waiting);
        }
        for (Waiting &w : waiting) answer(w.context, std::move(w.use), now());
    }
    void noted(const QString &at, const QString &how) {
        m_checking = false;
        QMutexLocker here(&m_lock);
        m_look["checked"] = at; m_look["check"] = how;
    }
    // the list as the next start reads it (a list not written stays in hand, and the next start reads the older one)
    void keep(Index::Ptr index) {
        if (m_places.kept.isEmpty()) return;
        const QString path = m_places.kept;
        QPointer<Mappings> self(this);
        query::onPool([self, index, path] {
            const QByteArray bytes = index->kept();
            QDir().mkpath(QFileInfo(path).path());
            QSaveFile f(path);
            const bool ok = f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, ok, path] { if (self && !ok) { QMutexLocker here(&self->m_lock); self->m_look["unkept"] = "can't write " + path; } }, Qt::QueuedConnection);
        });
    }
};

}   // namespace mappings
