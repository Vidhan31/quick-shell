#include "OpenCodeDb.hpp"
#include "SqliteReadOnly.hpp"

#include <QDir>
#include <QFileInfo>
#include <QLatin1String>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <initializer_list>
#include <utility>

namespace qs::plugins {

namespace {

// Matches opencode.db and opencode-<channel>.db, never WAL/SHM sidecars.
const QRegularExpression kDbNamePattern(QStringLiteral("^opencode(?:-[A-Za-z0-9._-]+)?\\.db$"));

QString openCodeDataDir() {
    const QString xdg = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME")).trimmed();
    const QString base = xdg.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : xdg;
    return base + QStringLiteral("/opencode");
}

void appendWindowCols(QStringList &cols, const QString &filterClause) {
    cols << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)) %1, 0)").arg(filterClause)
         << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)) %1, 0)").arg(filterClause)
         << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)) %1, 0)").arg(filterClause)
         << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)) %1, 0)").arg(filterClause)
         << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)) %1, 0)").arg(filterClause)
         << QStringLiteral("COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)) %1, 0)").arg(filterClause);
}

void bindTimestampCols(QSqlQuery &query, qint64 ts) {
    for (int k = 0; k < 6; ++k) {
        query.addBindValue(ts);
    }
}

TokenWindow readWindowCols(const QSqlQuery &query, int offset) {
    TokenWindow w;
    w.input = query.value(offset + 0).toLongLong();
    w.output = query.value(offset + 1).toLongLong();
    w.cacheRead = query.value(offset + 2).toLongLong();
    w.cacheWrite = query.value(offset + 3).toLongLong();
    w.reasoning = query.value(offset + 4).toLongLong();
    w.cost = query.value(offset + 5).toDouble();
    return w;
}

QString modelIdExpr(const QString &prefix = QString()) {
    return QStringLiteral(
        "COALESCE(NULLIF(json_extract(%1data,'$.modelID'), ''), json_extract(%1data,'$.model.id'))")
        .arg(prefix);
}

bool hasTableColumns(QSqlDatabase &db, const char *tableName, std::initializer_list<QLatin1String> required) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(tableName)))) {
        return false;
    }
    int foundMask = 0;
    const int fullMask = (1 << required.size()) - 1;
    while (query.next()) {
        const QString name = query.value(1).toString();
        int bit = 0;
        for (const QLatin1String col : required) {
            if (name == col) {
                foundMask |= (1 << bit);
            }
            ++bit;
        }
        if (foundMask == fullMask) {
            return true;
        }
    }
    return false;
}

bool findMessageTable(QSqlDatabase &db, QString &tableName) {
    for (const char *tbl : {"session_message", "message"}) {
        if (hasTableColumns(db, tbl, {QLatin1String("session_id"), QLatin1String("time_created"), QLatin1String("data")})) {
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

bool findSessionTable(QSqlDatabase &db, QString &tableName) {
    for (const char *tbl : {"session_v2", "session"}) {
        if (hasTableColumns(db, tbl, {QLatin1String("id"), QLatin1String("title")})) {
            tableName = QLatin1String(tbl);
            return true;
        }
    }
    return false;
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
    const QString timeFilter = QStringLiteral("FILTER (WHERE time_created >= ?)");
    appendWindowCols(cols, timeFilter); // today
    appendWindowCols(cols, timeFilter); // week
    appendWindowCols(cols, timeFilter); // month
    appendWindowCols(cols, QString());  // allTime
    for (int i = 0; i < rangeDays.size(); ++i) {
        appendWindowCols(cols, timeFilter);
    }

    query.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE json_valid(data) AND time_created >= 0 AND time_created < ?")
                      .arg(cols.join(u','), tableName));
    bindTimestampCols(query, bounds.todayStart);
    bindTimestampCols(query, bounds.weekStart);
    bindTimestampCols(query, bounds.monthStart);
    for (int d : rangeDays) {
        bindTimestampCols(query, bounds.end - qint64(d) * 24 * 60 * 60 * 1000);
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

    result->today += readWindowCols(query, 0);
    result->week += readWindowCols(query, 6);
    result->month += readWindowCols(query, 12);
    result->allTime += readWindowCols(query, 18);
    for (int i = 0; i < rangeDays.size(); ++i) {
        (*rangeWindows)[rangeDays.at(i)] += readWindowCols(query, 24 + i * 6);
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
    cols.reserve(1 + 6 * (1 + rangeDays.size()));
    cols << QStringLiteral("%1 AS model_id").arg(modelIdExpr());
    appendWindowCols(cols, QString()); // allTime
    const QString timeFilter = QStringLiteral("FILTER (WHERE time_created >= ?)");
    for (int i = 0; i < rangeDays.size(); ++i) {
        appendWindowCols(cols, timeFilter);
    }

    query.prepare(QStringLiteral(
        "SELECT %1 FROM %2 WHERE json_valid(data) AND time_created >= 0 AND time_created < ? "
        "GROUP BY model_id").arg(cols.join(u','), tableName));
    for (int d : rangeDays) {
        bindTimestampCols(query, bounds.end - qint64(d) * 24 * 60 * 60 * 1000);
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
        (*allModels)[name] += readWindowCols(query, 1);
        for (int i = 0; i < rangeDays.size(); ++i) {
            const TokenWindow w = readWindowCols(query, 7 + i * 6);
            if (w.total() > 0 || w.cost > 0.0) {
                (*rangeModels)[rangeDays.at(i)][name] += w;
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
                QHash<QDate, TokenWindow> *out,
                QHash<QPair<QDate, QString>, TokenWindow> *dailyModels,
                QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    const QString sql = QStringLiteral(
        "SELECT strftime('%Y-%m-%d', time_created / 1000, 'unixepoch', '%1') AS day,"
        " COALESCE(%2, '(unknown)') AS model_id,"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.input') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.output') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.read') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.cache.write') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.tokens.reasoning') AS INTEGER)),0),"
        " COALESCE(SUM(CAST(json_extract(data,'$.cost') AS REAL)),0)"
        " FROM %3"
        " WHERE json_valid(data) AND time_created >= ? AND time_created < ?"
        " GROUP BY day, model_id").arg(tzModifier, modelIdExpr(), tableName);
    query.prepare(sql);
    query.addBindValue(startMs);
    query.addBindValue(endMs);
    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }
    while (query.next()) {
        const QDate day = QDate::fromString(query.value(0).toString(), Qt::ISODate);
        if (!day.isValid()) {
            continue;
        }
        QString model = query.value(1).toString().trimmed();
        if (model.isEmpty()) {
            model = QStringLiteral("(unknown)");
        }
        const TokenWindow w = readWindowCols(query, 2);
        (*out)[day] += w;
        (*dailyModels)[qMakePair(day, model)] += w;
    }
    return true;
}

bool queryRecentConversations(QSqlDatabase &db,
                              const QString &tableName,
                              qint64 endMs,
                              QList<ConversationRecord> *outList,
                              QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    QString sessionTable;
    const bool withSession = findSessionTable(db, sessionTable);
    const QString p = withSession ? QStringLiteral("m.") : QString();
    const QString sessionCols = withSession
        ? QStringLiteral("COALESCE(s.title, ''), COALESCE(s.directory, '')")
        : QStringLiteral("'', ''");
    const QString fromClause = withSession
        ? QStringLiteral("%1 m LEFT JOIN %2 s ON s.id = m.session_id").arg(tableName, sessionTable)
        : tableName;

    const QString sql = QStringLiteral(
        "SELECT %1session_id, %2,"
        " MAX(%1time_created) AS last_ts,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.tokens.input') AS INTEGER)), 0) AS inp,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.tokens.output') AS INTEGER)), 0) AS outp,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.tokens.cache.read') AS INTEGER)), 0) AS cr,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.tokens.cache.write') AS INTEGER)), 0) AS cw,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.tokens.reasoning') AS INTEGER)), 0) AS reas,"
        " COALESCE(SUM(CAST(json_extract(%1data,'$.cost') AS REAL)), 0) AS cost,"
        " COALESCE(MAX(%4), '')"
        " FROM %3"
        " WHERE json_valid(%1data) AND %1time_created >= 0 AND %1time_created < ?"
        " GROUP BY %1session_id"
        " HAVING (inp + outp + cr + cw) > 0"
        " ORDER BY last_ts DESC LIMIT 20").arg(p, sessionCols, fromClause, modelIdExpr(p));

    query.prepare(sql);
    query.addBindValue(endMs);
    if (!query.exec()) {
        *error = query.lastError().text();
        return false;
    }

    while (query.next()) {
        ConversationRecord item;
        item.id = query.value(0).toString();
        item.title = query.value(1).toString().simplified();
        if (item.title.isEmpty()) {
            item.title = item.id.left(8);
        }
        item.workspace = directoryBasename(query.value(2).toString());
        item.source = QStringLiteral("oc");
        item.timestampMs = query.value(3).toLongLong();
        item.window = readWindowCols(query, 4);
        item.model = query.value(10).toString().trimmed();
        outList->append(std::move(item));
    }
    return true;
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

bool collectFromOpenCodeDb(const QString &path,
                           const TokenWindowBounds &bounds,
                           const QList<int> &rangeDays,
                           qint64 dailyStartMs,
                           const QString &tzModifier,
                           OpenCodeAccumulator &acc,
                           QString *error) {
    constexpr qint64 kMmapBytes = 268435456;
    constexpr int kCacheSizeKb = -64000;
    ScopedReadOnlySqliteDb scopedDb(QStringLiteral("tokenusage"), path, kMmapBytes, kCacheSizeKb);
    if (!scopedDb.isOpen()) {
        *error = scopedDb.error();
        return false;
    }

    QSqlDatabase &db = scopedDb.db();
    QString tableName;
    if (!findMessageTable(db, tableName)) {
        *error = QStringLiteral("Unexpected message table layout in %1").arg(path);
        return false;
    }
    if (!checkJsonSupport(db)) {
        *error = QStringLiteral("SQLite JSON functions unavailable");
        return false;
    }

    return queryAllWindows(db, tableName, bounds, rangeDays, acc.result, acc.rangeWindows, error)
        && queryAllModels(db, tableName, bounds, rangeDays, acc.allModels, acc.rangeModels, error)
        && queryDaily(db, tableName, dailyStartMs, bounds.end, tzModifier, acc.dailyMap, acc.dailyModels, error)
        && queryRecentConversations(db, tableName, bounds.end, acc.recentConversations, error);
}

} // namespace qs::plugins
