#include "AgDbReader.hpp"
#include "AgBlobDecoder.hpp"
#include "SqliteReadOnly.hpp"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>
#include <utility>

namespace qs::plugins {

namespace {

struct AgFileRows {
    QList<AgTurn> turns;
    QList<QString> dedupeKeys;
    qlonglong skipped = 0;
};

struct AgDbRead {
    bool ok{false};
    qint64 trajectoryTimestamp{0};
    qint64 lastStepTimestamp{0};
    QString workspace;
    QString promptSnippet;
    AgFileRows rows;
};

bool tableHasColumn(QSqlDatabase &db, const QString &table, const QString &column) {
    QSqlQuery cols(db);
    cols.setForwardOnly(true);
    if (!cols.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
        return false;
    }
    while (cols.next()) {
        if (cols.value(1).toString() == column) {
            return true;
        }
    }
    return false;
}

bool checkAgSchema(QSqlDatabase &db, bool &hasGen, bool &hasSteps) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table'"))) {
        return false;
    }
    hasGen = false;
    hasSteps = false;
    while (query.next()) {
        const QString name = query.value(0).toString();
        if (name == QStringLiteral("gen_metadata")) {
            hasGen = true;
        } else if (name == QStringLiteral("steps")) {
            hasSteps = true;
        }
    }
    if (hasGen) {
        hasGen = tableHasColumn(db, QStringLiteral("gen_metadata"), QStringLiteral("data"));
    }
    if (hasSteps) {
        hasSteps = tableHasColumn(db, QStringLiteral("steps"), QStringLiteral("metadata"));
    }
    return hasGen || hasSteps;
}

qint64 readTrajectoryTimestamp(QSqlDatabase &db) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (query.exec(QStringLiteral("SELECT data FROM trajectory_metadata_blob LIMIT 1")) && query.next()) {
        return extractTrajectoryTimestampMs(query.value(0).toByteArray());
    }
    return 0;
}

void readConversationMeta(QSqlDatabase &db,
                          bool hasSteps,
                          QString &workspace,
                          QString &promptSnippet,
                          qint64 &lastStepTimestamp) {
    {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (q.exec(QStringLiteral("SELECT data FROM trajectory_metadata_blob LIMIT 1")) && q.next()) {
            workspace = extractWorkspaceBasename(q.value(0).toByteArray());
        }
    }
    if (!hasSteps) {
        return;
    }
    {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (q.exec(QStringLiteral("SELECT step_payload FROM steps WHERE step_type = 14 AND step_payload IS NOT NULL ORDER BY idx LIMIT 1"))
            && q.next()) {
            promptSnippet = extractFirstPromptSnippet(q.value(0).toByteArray());
        }
    }
    {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (q.exec(QStringLiteral("SELECT metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx DESC LIMIT 1"))
            && q.next()) {
            lastStepTimestamp = extractStepTimestampMs(q.value(0).toByteArray());
        }
    }
}

using TurnExtractorFn = bool (*)(const QByteArray &, QList<AgTurn> &);

void collectTableTurns(QSqlDatabase &db,
                       const QString &sql,
                       const QString &sourceId,
                       const QString &fileStem,
                       const QString &kindTag,
                       qint64 trajectoryTimestamp,
                       TurnExtractorFn extractor,
                       bool countSkipped,
                       AgFileRows &rows) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(sql)) {
        return;
    }
    while (query.next()) {
        const qlonglong idx = query.value(0).toLongLong();
        const QByteArray data = query.value(1).toByteArray();
        if (data.isEmpty()) {
            if (countSkipped) {
                ++rows.skipped;
            }
            continue;
        }
        QList<AgTurn> extracted;
        if (!extractor(data, extracted)) {
            if (countSkipped) {
                ++rows.skipped;
            }
            continue;
        }
        for (int t = 0; t < extracted.size(); ++t) {
            AgTurn &turn = extracted[t];
            if (turn.timestampMs == 0 && trajectoryTimestamp > 0) {
                turn.timestampMs = trajectoryTimestamp;
            }
            QString key = turn.responseId;
            if (key.isEmpty()) {
                key = QStringLiteral("%1:%2:%3:%4")
                    .arg(fileStem, kindTag)
                    .arg(idx)
                    .arg(t);
            } else {
                key = sourceId + QStringLiteral(":") + key;
            }
            rows.turns.append(std::move(turn));
            rows.dedupeKeys.append(std::move(key));
        }
    }
}

AgDbRead readAgRows(const QString &path,
                    const QString &sourceId,
                    const QString &fileStem,
                    QString *error) {
    constexpr qint64 kMmapBytes = 67108864;
    ScopedReadOnlySqliteDb scopedDb(QStringLiteral("agusage"), path, kMmapBytes);
    AgDbRead out;
    if (!scopedDb.isOpen()) {
        *error = scopedDb.error();
        return out;
    }

    QSqlDatabase &db = scopedDb.db();
    bool hasGen = false;
    bool hasSteps = false;
    if (!checkAgSchema(db, hasGen, hasSteps)) {
        *error = QStringLiteral("Unexpected conversation layout in %1").arg(path);
        return out;
    }

    out.trajectoryTimestamp = readTrajectoryTimestamp(db);
    readConversationMeta(db, hasSteps, out.workspace, out.promptSnippet, out.lastStepTimestamp);
    if (hasGen) {
        collectTableTurns(db,
                          QStringLiteral("SELECT idx, data FROM gen_metadata ORDER BY idx"),
                          sourceId,
                          fileStem,
                          QStringLiteral("gen"),
                          out.trajectoryTimestamp,
                          &extractGenTurn,
                          true,
                          out.rows);
    }
    if (hasSteps) {
        collectTableTurns(db,
                          QStringLiteral("SELECT idx, metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx"),
                          sourceId,
                          fileStem,
                          QStringLiteral("step"),
                          out.trajectoryTimestamp,
                          &extractStepTurn,
                          false,
                          out.rows);
    }
    out.ok = true;
    return out;
}

} // namespace

CachedFileEntry readAgConversationEntry(const QString &path,
                                        const QString &sourceId,
                                        const QString &fileStem,
                                        qint64 mtimeMs,
                                        qint64 fileSize,
                                        bool *ok,
                                        QString *error) {
    CachedFileEntry entry;
    entry.mtimeMs = mtimeMs;
    entry.fileSize = fileSize;
    const AgDbRead dbRead = readAgRows(path, sourceId, fileStem, error);
    *ok = dbRead.ok;
    if (!dbRead.ok) {
        return entry;
    }

    entry.trajectoryTimestamp = dbRead.trajectoryTimestamp;
    entry.lastStepTimestamp = dbRead.lastStepTimestamp;
    entry.skipped = dbRead.rows.skipped;
    entry.workspace = dbRead.workspace;
    entry.promptSnippet = dbRead.promptSnippet;

    const AgFileRows &rows = dbRead.rows;
    QHash<QString, qsizetype> keyToIndex;
    keyToIndex.reserve(rows.turns.size());
    entry.turns.reserve(rows.turns.size());
    for (int i = 0; i < rows.turns.size(); ++i) {
        const QString &key = rows.dedupeKeys.at(i);
        const AgTurn &turn = rows.turns.at(i);
        const auto found = keyToIndex.constFind(key);
        if (found == keyToIndex.constEnd()) {
            keyToIndex.insert(key, entry.turns.size());
            CachedTurn ct;
            ct.dedupeKey = key;
            ct.model = turn.model;
            ct.timestampMs = turn.timestampMs;
            ct.input = turn.input;
            ct.output = turn.output;
            ct.cacheRead = turn.cacheRead;
            ct.reasoning = turn.reasoning;
            entry.turns.append(std::move(ct));
        } else {
            CachedTurn &existing = entry.turns[found.value()];
            existing.input = std::max(existing.input, turn.input);
            existing.output = std::max(existing.output, turn.output);
            existing.cacheRead = std::max(existing.cacheRead, turn.cacheRead);
            existing.reasoning = std::max(existing.reasoning, turn.reasoning);
            if (existing.model.isEmpty() || existing.model == QStringLiteral("(unknown)")) {
                existing.model = turn.model;
            }
            if (existing.timestampMs == 0 && turn.timestampMs > 0) {
                existing.timestampMs = turn.timestampMs;
            }
        }
    }
    return entry;
}

} // namespace qs::plugins
