#include "TokenUsage.hpp"

#include <QAtomicInteger>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QVariant>
#include <algorithm>
#include <utility>
#include <vector>

namespace qs::plugins {

namespace {

QAtomicInteger<int> g_connectionCounter = 0;

// Matches opencode.db and opencode-<channel>.db, never WAL/SHM sidecars.
const QRegularExpression kDbNamePattern(QStringLiteral("^opencode(?:-[A-Za-z0-9._-]+)?\\.db$"));

QString openCodeDataDir() {
    const QString xdg = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME")).trimmed();
    const QString base = xdg.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : xdg;
    return base + QStringLiteral("/opencode");
}

bool checkMessageSchema(QSqlDatabase &db, QString &tableName) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    for (const char *tbl : {"message", "session_message"}) {
        if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(tbl)))) {
            continue;
        }
        bool hasSessionId = false;
        bool hasTimeCreated = false;
        bool hasData = false;
        while (query.next()) {
            const QString name = query.value(1).toString();
            if (name == QStringLiteral("session_id")) {
                hasSessionId = true;
            } else if (name == QStringLiteral("time_created")) {
                hasTimeCreated = true;
            } else if (name == QStringLiteral("data")) {
                hasData = true;
            }
        }
        if (hasSessionId && hasTimeCreated && hasData) {
            tableName = QLatin1String(tbl);
            return true;
        }
    }
    return false;
}

bool checkJsonSupport(QSqlDatabase &db) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT json_extract('{\"a\":1}','$.a')"))) {
        return false;
    }
    return query.next() && query.value(0).toInt() == 1;
}

bool queryAllWindows(QSqlDatabase &db,
                     const QString &tableName,
                     const TokenWindowBounds &bounds,
                     const QList<int> &rangeDays,
                     TokenRefreshResult *result,
                     QHash<int, TokenWindow> *rangeWindows,
                     QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);

    QStringList cols;
    cols.reserve(6 * (4 + rangeDays.size()));
    auto appendFilterCols = [&cols](const QString &cond) {
        cols << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)) %1, 0)").arg(cond);
    };

    appendFilterCols(QStringLiteral("FILTER (WHERE time_created >= ?)")); // today
    appendFilterCols(QStringLiteral("FILTER (WHERE time_created >= ?)")); // week
    appendFilterCols(QStringLiteral("FILTER (WHERE time_created >= ?)")); // month
    appendFilterCols(QString());                                         // allTime
    for (int i = 0; i < rangeDays.size(); ++i) {
        appendFilterCols(QStringLiteral("FILTER (WHERE time_created >= ?)"));
    }

    query.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE json_valid(data) AND time_created >= 0 AND time_created < ?")
                      .arg(cols.join(u','), tableName));
    auto bindSix = [&query](qint64 ts) {
        for (int k = 0; k < 6; ++k) {
            query.addBindValue(ts);
        }
    };
    bindSix(bounds.todayStart);
    bindSix(bounds.weekStart);
    bindSix(bounds.monthStart);
    for (int d : rangeDays) {
        bindSix(bounds.end - qint64(d) * 24 * 60 * 60 * 1000);
    }
    query.addBindValue(bounds.end);

    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }
    if (!query.next()) {
        *error = QStringLiteral("Aggregate query returned no rows");
        return false;
    }

    auto readWin = [&query](int offset, TokenWindow &out) {
        out.input += query.value(offset + 0).toLongLong();
        out.output += query.value(offset + 1).toLongLong();
        out.cacheRead += query.value(offset + 2).toLongLong();
        out.cacheWrite += query.value(offset + 3).toLongLong();
        out.reasoning += query.value(offset + 4).toLongLong();
        out.cost += query.value(offset + 5).toDouble();
    };

    readWin(0, result->today);
    readWin(6, result->week);
    readWin(12, result->month);
    readWin(18, result->allTime);
    for (int i = 0; i < rangeDays.size(); ++i) {
        readWin(24 + i * 6, (*rangeWindows)[rangeDays.at(i)]);
    }
    return true;
}

bool queryAllModels(QSqlDatabase &db,
                    const QString &tableName,
                    const TokenWindowBounds &bounds,
                    const QList<int> &rangeDays,
                    QHash<QString, TokenWindow> *allModels,
                    QHash<int, QHash<QString, TokenWindow>> *rangeModels,
                    QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);

    QStringList cols;
    cols << QStringLiteral("json_extract(data,'$.modelID')");
    auto appendFilterCols = [&cols](const QString &cond) {
        cols << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)) %1, 0)").arg(cond)
             << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)) %1, 0)").arg(cond);
    };

    appendFilterCols(QString()); // allTime
    for (int i = 0; i < rangeDays.size(); ++i) {
        appendFilterCols(QStringLiteral("FILTER (WHERE time_created >= ?)"));
    }

    query.prepare(QStringLiteral(
        "SELECT %1 FROM %2 WHERE json_valid(data) AND time_created >= 0 AND time_created < ? "
        "GROUP BY json_extract(data,'$.modelID')").arg(cols.join(u','), tableName));
    for (int d : rangeDays) {
        const qint64 ts = bounds.end - qint64(d) * 24 * 60 * 60 * 1000;
        for (int k = 0; k < 6; ++k) {
            query.addBindValue(ts);
        }
    }
    query.addBindValue(bounds.end);

    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }
    while (query.next()) {
        QString name = query.value(0).toString().trimmed();
        if (name.isEmpty()) {
            name = QStringLiteral("(unknown)");
        }
        auto addWin = [&query](int offset, TokenWindow &w) {
            w.input += query.value(offset + 0).toLongLong();
            w.output += query.value(offset + 1).toLongLong();
            w.cacheRead += query.value(offset + 2).toLongLong();
            w.cacheWrite += query.value(offset + 3).toLongLong();
            w.reasoning += query.value(offset + 4).toLongLong();
            w.cost += query.value(offset + 5).toDouble();
        };
        addWin(1, (*allModels)[name]);
        for (int i = 0; i < rangeDays.size(); ++i) {
            TokenWindow w;
            addWin(7 + i * 6, w);
            if (w.total() > 0 || w.cost > 0.0) {
                TokenWindow &dst = (*rangeModels)[rangeDays.at(i)][name];
                dst.input += w.input;
                dst.output += w.output;
                dst.cacheRead += w.cacheRead;
                dst.cacheWrite += w.cacheWrite;
                dst.reasoning += w.reasoning;
                dst.cost += w.cost;
            }
        }
    }
    return true;
}

bool queryDaily(QSqlDatabase &db,
                const QString &tableName,
                qint64 startMs,
                qint64 endMs,
                const QString &tzModifier,
                QHash<QString, TokenWindow> *out,
                QHash<QPair<QString, QString>, TokenWindow> *dailyModels,
                QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    const QString sql = QStringLiteral(
        "SELECT strftime('%Y-%m-%d', time_created / 1000, 'unixepoch', '%1') AS day,"
        " COALESCE(json_extract(data,'$.modelID'), '(unknown)'),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)),0)"
        " FROM %2"
        " WHERE json_valid(data) AND time_created >= ? AND time_created < ?"
        " GROUP BY day, json_extract(data,'$.modelID')").arg(tzModifier, tableName);
    query.prepare(sql);
    query.addBindValue(startMs);
    query.addBindValue(endMs);
    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }
    while (query.next()) {
        const QString day = query.value(0).toString();
        if (day.isEmpty()) {
            continue;
        }
        QString model = query.value(1).toString().trimmed();
        if (model.isEmpty()) {
            model = QStringLiteral("(unknown)");
        }
        const qlonglong inp = query.value(2).toLongLong();
        const qlonglong outTok = query.value(3).toLongLong();
        const qlonglong cr = query.value(4).toLongLong();
        const qlonglong cw = query.value(5).toLongLong();
        const qlonglong rz = query.value(6).toLongLong();
        const double cost = query.value(7).toDouble();

        TokenWindow &window = (*out)[day];
        window.input += inp;
        window.output += outTok;
        window.cacheRead += cr;
        window.cacheWrite += cw;
        window.reasoning += rz;
        window.cost += cost;

        TokenWindow &modelWindow = (*dailyModels)[qMakePair(day, model)];
        modelWindow.input += inp;
        modelWindow.output += outTok;
        modelWindow.cacheRead += cr;
        modelWindow.cacheWrite += cw;
        modelWindow.reasoning += rz;
        modelWindow.cost += cost;
    }
    return true;
}

struct ConversationSummary {
    QString id;
    QString title;
    QString workspace;
    QString model;
    qint64 timestampMs = 0;
    TokenWindow window;
};

bool hasSessionTable(QSqlDatabase &db) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("PRAGMA table_info(session)"))) {
        return false;
    }
    bool hasId = false;
    bool hasTitle = false;
    while (query.next()) {
        const QString name = query.value(1).toString();
        if (name == QStringLiteral("id")) {
            hasId = true;
        } else if (name == QStringLiteral("title")) {
            hasTitle = true;
        }
    }
    return hasId && hasTitle;
}

QString directoryBasename(const QString &dirPath) {
    QString clean = dirPath.trimmed();
    while (clean.endsWith(u'/') && clean.size() > 1) {
        clean.chop(1);
    }
    const int slash = clean.lastIndexOf(u'/');
    return slash >= 0 ? clean.mid(slash + 1) : clean;
}

bool queryRecentConversations(QSqlDatabase &db,
                              const QString &tableName,
                              qint64 endMs,
                              QList<ConversationSummary> *outList,
                              QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    const bool withSession = hasSessionTable(db);
    const QString sql = withSession
        ? QStringLiteral(
            "SELECT m.session_id,"
            " COALESCE(s.title, ''),"
            " COALESCE(s.directory, ''),"
            " MAX(m.time_created) AS last_ts,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.tokens.input') AS INTEGER)), 0) AS inp,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.tokens.output') AS INTEGER)), 0) AS outp,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.tokens.cache.read') AS INTEGER)), 0) AS cr,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.tokens.cache.write') AS INTEGER)), 0) AS cw,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.tokens.reasoning') AS INTEGER)), 0) AS reas,"
            " COALESCE(SUM(CAST(json_extract(m.data,'$.cost') AS REAL)), 0) AS cost,"
            " COALESCE(MAX(json_extract(m.data,'$.modelID')), '')"
            " FROM %1 m LEFT JOIN session s ON s.id = m.session_id"
            " WHERE json_valid(m.data) AND m.time_created >= 0 AND m.time_created < ?"
            " GROUP BY m.session_id"
            " HAVING (inp + outp + cr + cw) > 0"
            " ORDER BY last_ts DESC LIMIT 20").arg(tableName)
        : QStringLiteral(
            "SELECT session_id, '', '',"
            " MAX(time_created) AS last_ts,"
            " COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)), 0) AS inp,"
            " COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)), 0) AS outp,"
            " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)), 0) AS cr,"
            " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)), 0) AS cw,"
            " COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)), 0) AS reas,"
            " COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)), 0) AS cost,"
            " COALESCE(MAX(json_extract(data,'$.modelID')), '')"
            " FROM %1"
            " WHERE json_valid(data) AND time_created >= 0 AND time_created < ?"
            " GROUP BY session_id"
            " HAVING (inp + outp + cr + cw) > 0"
            " ORDER BY last_ts DESC LIMIT 20").arg(tableName);

    query.prepare(sql);
    query.addBindValue(endMs);
    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }

    while (query.next()) {
        ConversationSummary item;
        item.id = query.value(0).toString();
        item.title = query.value(1).toString().simplified();
        if (item.title.isEmpty()) {
            item.title = item.id.left(8);
        }
        item.workspace = directoryBasename(query.value(2).toString());
        item.timestampMs = query.value(3).toLongLong();
        item.window.input = query.value(4).toLongLong();
        item.window.output = query.value(5).toLongLong();
        item.window.cacheRead = query.value(6).toLongLong();
        item.window.cacheWrite = query.value(7).toLongLong();
        item.window.reasoning = query.value(8).toLongLong();
        item.window.cost = query.value(9).toDouble();
        item.model = query.value(10).toString().trimmed();
        outList->append(std::move(item));
    }
    return true;
}

bool collectFromDb(const QString &path,
                   const TokenWindowBounds &bounds,
                   const QList<int> &rangeDays,
                   qint64 dailyStartMs,
                   const QString &tzModifier,
                   TokenRefreshResult *result,
                   QHash<int, TokenWindow> *rangeWindows,
                   QHash<QString, TokenWindow> *allModels,
                   QHash<int, QHash<QString, TokenWindow>> *rangeModels,
                   QHash<QString, TokenWindow> *dailyMap,
                   QHash<QPair<QString, QString>, TokenWindow> *dailyModels,
                   QList<ConversationSummary> *recentConversations,
                   QString *error) {
    const QString connectionName = QStringLiteral("tokenusage-%1").arg(g_connectionCounter.fetchAndAddOrdered(1));
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(path);
        // QSQLITE_OPEN_READONLY is a flag (not key=value) documented in Qt SQL:
        // https://doc.qt.io/qt-6/sql-driver.html#qsqlite
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250"));
        if (!db.open()) {
            *error = db.lastError().text();
        } else {
            {
                QSqlQuery pragma(db);
                pragma.exec(QStringLiteral("PRAGMA mmap_size = 268435456"));
                pragma.exec(QStringLiteral("PRAGMA temp_store = MEMORY"));
                pragma.exec(QStringLiteral("PRAGMA cache_size = -64000"));
            }
            QString tableName;
            if (!checkMessageSchema(db, tableName)) {
                *error = QStringLiteral("Unexpected message table layout in %1").arg(path);
            } else if (!checkJsonSupport(db)) {
                *error = QStringLiteral("SQLite JSON functions unavailable");
            } else {
                ok = queryAllWindows(db, tableName, bounds, rangeDays, result, rangeWindows, error)
                    && queryAllModels(db, tableName, bounds, rangeDays, allModels, rangeModels, error)
                    && queryDaily(db, tableName, dailyStartMs, bounds.end, tzModifier, dailyMap, dailyModels, error)
                    && queryRecentConversations(db, tableName, bounds.end, recentConversations, error);
            }
            db.close();
        }
    }
    // Must run after the QSqlDatabase above is destroyed: Qt warns and leaves the
    // connection disabled while any handle still references it.
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

QVariantList buildRankedModels(const QHash<QString, TokenWindow> &modelMap, int limit) {
    std::vector<std::pair<QString, TokenWindow>> ranked;
    ranked.reserve(modelMap.size());
    for (auto it = modelMap.constBegin(); it != modelMap.constEnd(); ++it) {
        if (it.value().total() > 0) {
            ranked.emplace_back(it.key(), it.value());
        }
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto &left, const auto &right) {
        return left.second.total() > right.second.total();
    });
    if (limit > 0 && static_cast<int>(ranked.size()) > limit) {
        ranked.resize(limit);
    }
    QVariantList out;
    out.reserve(static_cast<qsizetype>(ranked.size()));
    for (const auto &entry : ranked) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), entry.first);
        item.insert(QStringLiteral("tokens"), entry.second.total());
        item.insert(QStringLiteral("input"), entry.second.input);
        item.insert(QStringLiteral("output"), entry.second.output);
        item.insert(QStringLiteral("cacheRead"), entry.second.cacheRead);
        item.insert(QStringLiteral("cacheWrite"), entry.second.cacheWrite);
        item.insert(QStringLiteral("reasoning"), entry.second.reasoning);
        item.insert(QStringLiteral("cost"), entry.second.cost);
        out.append(item);
    }
    return out;
}

} // namespace

QStringList discoverOpenCodeDbPaths() {
    const QString override = QString::fromLocal8Bit(qgetenv("OPENCODE_DB")).trimmed();
    if (!override.isEmpty()) {
        const QFileInfo info(override);
        if (info.isFile()) {
            return {info.absoluteFilePath()};
        }
    }
    const QDir dir(openCodeDataDir());
    if (!dir.exists()) {
        return {};
    }
    QStringList paths;
    const QStringList entries = dir.entryList(QDir::Files, QDir::Name);
    for (const QString &entry : entries) {
        if (kDbNamePattern.match(entry).hasMatch()) {
            paths.append(dir.absoluteFilePath(entry));
        }
    }
    return paths;
}

int clampLastDays(int days) {
    if (days < 1) {
        return 30;
    }
    if (days > 400) {
        return 400;
    }
    return days;
}

TokenRefreshResult collectTokenUsage(const TokenWindowBounds &bounds, int lastDays) {
    TokenRefreshResult result;
    result.lastDaysRequested = clampLastDays(lastDays);
    TokenWindowBounds rollingBounds = bounds;
    rollingBounds.lastDaysStart =
        bounds.end - qint64(result.lastDaysRequested) * 24 * 60 * 60 * 1000;
    result.dbPaths = discoverOpenCodeDbPaths();
    if (result.dbPaths.isEmpty()) {
        result.error = QStringLiteral("No OpenCode database found");
        return result;
    }
    result.configured = true;

    static const QTimeZone ist(QStringLiteral("Asia/Kolkata").toLatin1());
    const QTimeZone zone = ist.isValid() ? ist : QTimeZone::systemTimeZone();
    const QDateTime now = QDateTime::currentDateTimeUtc().toTimeZone(zone);
    const QDate today = now.date();
    const int offsetSec = zone.offsetFromUtc(now);
    const QString tzModifier = QStringLiteral("%1%2 seconds")
        .arg(offsetSec >= 0 ? QStringLiteral("+") : QStringLiteral("-"))
        .arg(qAbs(offsetSec));

    const int maxDailyDays = qMax(365, result.lastDaysRequested);
    const QDate fullStartDay = today.addDays(-(maxDailyDays - 1));
    const qint64 dailyStartMs = QDateTime(fullStartDay, QTime(0, 0), zone).toMSecsSinceEpoch();

    QList<int> rangeDays{10, 30, 90, 180, 365};
    if (!rangeDays.contains(result.lastDaysRequested)) {
        rangeDays.append(result.lastDaysRequested);
    }

    int readable = 0;
    QString firstError;
    QHash<int, TokenWindow> rangeWindows;
    QHash<QString, TokenWindow> allModels;
    QHash<int, QHash<QString, TokenWindow>> rangeModels;
    QHash<QString, TokenWindow> dailyMap;
    QHash<QPair<QString, QString>, TokenWindow> dailyModels;
    QList<ConversationSummary> recentConversations;
    for (const QString &path : result.dbPaths) {
        QString error;
        if (collectFromDb(path,
                          rollingBounds,
                          rangeDays,
                          dailyStartMs,
                          tzModifier,
                          &result,
                          &rangeWindows,
                          &allModels,
                          &rangeModels,
                          &dailyMap,
                          &dailyModels,
                          &recentConversations,
                          &error)) {
            ++readable;
        } else if (firstError.isEmpty()) {
            firstError = error;
        }
    }
    if (readable == 0) {
        result.error = firstError.isEmpty() ? QStringLiteral("Could not read OpenCode database") : firstError;
        return result;
    }

    result.lastDays = rangeWindows.value(result.lastDaysRequested);
    result.monthModels = buildRankedModels(rangeModels.value(result.lastDaysRequested), 8);
    result.allModels = buildRankedModels(allModels, 0);

    for (int d : rangeDays) {
        WindowSlice slice;
        slice.lastDays = rangeWindows.value(d);
        slice.monthModels = buildRankedModels(rangeModels.value(d), 8);
        result.rangeSlices.insert(d, std::move(slice));
    }

    QVariantList fullDailyList;
    fullDailyList.reserve(maxDailyDays);
    for (int d = 0; d < maxDailyDays; ++d) {
        const QDate day = fullStartDay.addDays(d);
        const QString dayKey = day.toString(QStringLiteral("yyyy-MM-dd"));
        const TokenWindow window = dailyMap.value(dayKey);
        QVariantMap point;
        point.insert(QStringLiteral("date"), dayKey);
        point.insert(QStringLiteral("label"), day.toString(QStringLiteral("d MMM")));
        point.insert(QStringLiteral("weekday"), day.toString(QStringLiteral("ddd")));
        point.insert(QStringLiteral("dayNumber"), day.day());
        point.insert(QStringLiteral("tokens"), window.total());
        point.insert(QStringLiteral("input"), window.input);
        point.insert(QStringLiteral("output"), window.output);
        point.insert(QStringLiteral("cacheRead"), window.cacheRead);
        point.insert(QStringLiteral("cacheWrite"), window.cacheWrite);
        point.insert(QStringLiteral("reasoning"), window.reasoning);
        point.insert(QStringLiteral("cost"), window.cost);
        fullDailyList.append(point);
    }
    result.fullDailyUsage = fullDailyList;
    result.dailyUsage = fullDailyList.mid(maxDailyDays - result.lastDaysRequested, result.lastDaysRequested);

    QVariantList dailyModelList;
    dailyModelList.reserve(dailyModels.size());
    for (auto it = dailyModels.constBegin(); it != dailyModels.constEnd(); ++it) {
        QVariantMap item;
        item.insert(QStringLiteral("date"), it.key().first);
        item.insert(QStringLiteral("name"), it.key().second);
        item.insert(QStringLiteral("tokens"), it.value().total());
        item.insert(QStringLiteral("input"), it.value().input);
        item.insert(QStringLiteral("output"), it.value().output);
        item.insert(QStringLiteral("cacheRead"), it.value().cacheRead);
        item.insert(QStringLiteral("cacheWrite"), it.value().cacheWrite);
        item.insert(QStringLiteral("reasoning"), it.value().reasoning);
        item.insert(QStringLiteral("cost"), it.value().cost);
        dailyModelList.append(item);
    }
    result.dailyModelUsage = dailyModelList;

    std::sort(recentConversations.begin(), recentConversations.end(), [](const auto &a, const auto &b) {
        return a.timestampMs > b.timestampMs;
    });
    if (recentConversations.size() > 20) {
        recentConversations.resize(20);
    }
    QVariantList recentList;
    recentList.reserve(recentConversations.size());
    for (const ConversationSummary &conv : recentConversations) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), conv.id);
        item.insert(QStringLiteral("title"), conv.title);
        item.insert(QStringLiteral("workspace"), conv.workspace);
        item.insert(QStringLiteral("source"), QStringLiteral("oc"));
        item.insert(QStringLiteral("model"), conv.model);
        item.insert(QStringLiteral("timestampMs"), conv.timestampMs);
        item.insert(QStringLiteral("tokens"), conv.window.total());
        item.insert(QStringLiteral("input"), conv.window.input);
        item.insert(QStringLiteral("output"), conv.window.output);
        item.insert(QStringLiteral("cacheRead"), conv.window.cacheRead);
        item.insert(QStringLiteral("cacheWrite"), conv.window.cacheWrite);
        item.insert(QStringLiteral("reasoning"), conv.window.reasoning);
        item.insert(QStringLiteral("cost"), conv.window.cost);
        recentList.append(item);
    }
    result.recentConversations = recentList;

    result.ok = true;
    result.refreshedAt = refreshedAtIst();
    return result;
}

TokenUsage::TokenUsage(QObject *parent)
    : UsageMonitorBase(QStringLiteral("quick-shell/token-usage.json"),
                       &collectTokenUsage,
                       parent) {}

} // namespace qs::plugins
