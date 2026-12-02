#include "AntigravityUsage.hpp"

#include <QAtomicInteger>
#include <QDataStream>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QVariant>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <utility>
#include <vector>

namespace qs::plugins {

namespace {

// Minimal protobuf wire reader. Only what gen_metadata blobs need: varints
// and length-delimited fields. Every read is bounds checked; anything
// malformed fails the row instead of the scan.

struct ProtoField {
    uint32_t id = 0;
    uint8_t wire = 0;
    quint64 varint = 0;
    QByteArray bytes;
};

bool readVarint(const QByteArray &buf, int &pos, quint64 &out) {
    quint64 result = 0;
    int shift = 0;
    while (pos < buf.size()) {
        const uint8_t byte = static_cast<uint8_t>(buf.at(pos++));
        if (shift >= 64) {
            return false;
        }
        result |= static_cast<quint64>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) {
            out = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

bool parseMessage(const QByteArray &buf, std::vector<ProtoField> &out) {
    int pos = 0;
    while (pos < buf.size()) {
        quint64 key = 0;
        if (!readVarint(buf, pos, key)) {
            return false;
        }
        ProtoField field;
        field.id = static_cast<uint32_t>(key >> 3);
        field.wire = static_cast<uint8_t>(key & 0x07);
        if (field.id == 0) {
            return false;
        }
        if (field.wire == 0) {
            if (!readVarint(buf, pos, field.varint)) {
                return false;
            }
        } else if (field.wire == 2) {
            quint64 length = 0;
            if (!readVarint(buf, pos, length)) {
                return false;
            }
            if (length > static_cast<quint64>(buf.size() - pos)) {
                return false;
            }
            field.bytes = buf.mid(pos, static_cast<qsizetype>(length));
            pos += static_cast<int>(length);
        } else if (field.wire == 5) {
            if (pos + 4 > buf.size()) {
                return false;
            }
            pos += 4;
        } else if (field.wire == 1) {
            if (pos + 8 > buf.size()) {
                return false;
            }
            pos += 8;
        } else {
            return false;
        }
        out.push_back(std::move(field));
    }
    return true;
}

const ProtoField *findField(const std::vector<ProtoField> &fields, uint32_t id, uint8_t wire) {
    for (const ProtoField &field : fields) {
        if (field.id == id && field.wire == wire) {
            return &field;
        }
    }
    return nullptr;
}

quint64 fieldVarint(const std::vector<ProtoField> &fields, uint32_t id) {
    const ProtoField *field = findField(fields, id, 0);
    return field ? field->varint : 0;
}

// Model ids are derived from the blob itself. Field #19 of the inner message
// carries the plain model string; older or placeholder rows fall back to a
// generic pattern scan so no model list is ever hardcoded.
QString fallbackModel(const QByteArray &blob) {
    static const QRegularExpression pattern(
        QStringLiteral("(gemini-[A-Za-z0-9_.\\-]+|MODEL_[A-Z0-9_]+)"));
    const QString text = QString::fromUtf8(blob);
    const QRegularExpressionMatch match = pattern.match(text);
    if (match.hasMatch()) {
        return match.captured(1).trimmed();
    }
    return {};
}

struct AgTurn {
    qlonglong input = 0;
    qlonglong cacheRead = 0;
    qlonglong output = 0;
    qlonglong reasoning = 0;
    qint64 timestampMs = 0;
    QString responseId;
    QString model;
};

qint64 parseProtoTimestamp(const QByteArray &bytes) {
    if (bytes.isEmpty()) {
        return 0;
    }
    std::vector<ProtoField> fields;
    if (!parseMessage(bytes, fields)) {
        return 0;
    }
    const quint64 sec = fieldVarint(fields, 1);
    const quint64 nanos = fieldVarint(fields, 2);
    if (sec > 0) {
        return static_cast<qint64>(sec) * 1000 + static_cast<qint64>(nanos / 1000000);
    }
    return 0;
}

bool parseUsageTokens(const QByteArray &usageBytes,
                      qlonglong &input,
                      qlonglong &cacheRead,
                      qlonglong &output,
                      qlonglong &reasoning,
                      QString &responseId) {
    std::vector<ProtoField> tokens;
    if (!parseMessage(usageBytes, tokens)) {
        return false;
    }
    const qlonglong inA = static_cast<qlonglong>(fieldVarint(tokens, 1));
    const qlonglong inB = static_cast<qlonglong>(fieldVarint(tokens, 2));
    input = inA + inB;
    cacheRead = static_cast<qlonglong>(fieldVarint(tokens, 5));
    output = static_cast<qlonglong>(fieldVarint(tokens, 9));
    reasoning = static_cast<qlonglong>(fieldVarint(tokens, 10));

    const ProtoField *rid = findField(tokens, 11, 2);
    if (rid && !rid->bytes.isEmpty()) {
        responseId = QString::fromUtf8(rid->bytes).trimmed();
    }
    if (input < 0 || cacheRead < 0 || output < 0 || reasoning < 0) {
        return false;
    }
    if (input == 0 && cacheRead == 0 && output == 0 && reasoning == 0) {
        return false;
    }
    return true;
}

bool extractGenTurn(const QByteArray &data, QList<AgTurn> &outTurns) {
    std::vector<ProtoField> top;
    if (!parseMessage(data, top)) {
        return false;
    }
    const ProtoField *outer = findField(top, 1, 2);
    if (!outer) {
        return false;
    }
    std::vector<ProtoField> inner;
    if (!parseMessage(outer->bytes, inner)) {
        return false;
    }
    const ProtoField *usage = findField(inner, 4, 2);
    if (!usage) {
        return false;
    }
    AgTurn turn;
    if (!parseUsageTokens(usage->bytes, turn.input, turn.cacheRead, turn.output, turn.reasoning, turn.responseId)) {
        return false;
    }
    const ProtoField *modelField = findField(inner, 19, 2);
    if (modelField && !modelField->bytes.isEmpty()) {
        turn.model = QString::fromUtf8(modelField->bytes).trimmed();
    }
    if (turn.model.isEmpty()) {
        turn.model = fallbackModel(data);
    }
    if (turn.model.isEmpty()) {
        turn.model = QStringLiteral("(unknown)");
    }
    const ProtoField *f9 = findField(inner, 9, 2);
    if (f9) {
        std::vector<ProtoField> f9Fields;
        if (parseMessage(f9->bytes, f9Fields)) {
            const ProtoField *f4 = findField(f9Fields, 4, 2);
            if (f4) {
                turn.timestampMs = parseProtoTimestamp(f4->bytes);
            }
        }
    }
    if (turn.timestampMs == 0) {
        const ProtoField *f8 = findField(inner, 8, 2);
        if (f8) {
            turn.timestampMs = parseProtoTimestamp(f8->bytes);
        }
    }
    outTurns.append(turn);

    for (const ProtoField &f : inner) {
        if (f.id == 17 && f.wire == 2) {
            std::vector<ProtoField> retryFields;
            if (parseMessage(f.bytes, retryFields)) {
                const ProtoField *rUsage = findField(retryFields, 2, 2);
                if (rUsage) {
                    AgTurn rTurn;
                    if (parseUsageTokens(rUsage->bytes, rTurn.input, rTurn.cacheRead, rTurn.output, rTurn.reasoning, rTurn.responseId)) {
                        rTurn.model = turn.model;
                        rTurn.timestampMs = turn.timestampMs;
                        outTurns.append(rTurn);
                    }
                }
            }
        }
    }
    return true;
}

bool extractStepTurn(const QByteArray &data, QList<AgTurn> &outTurns) {
    std::vector<ProtoField> root;
    if (!parseMessage(data, root)) {
        return false;
    }
    const ProtoField *usage = findField(root, 9, 2);
    if (!usage) {
        return false;
    }
    AgTurn turn;
    if (!parseUsageTokens(usage->bytes, turn.input, turn.cacheRead, turn.output, turn.reasoning, turn.responseId)) {
        return false;
    }
    const ProtoField *mField = findField(root, 24, 2);
    if (mField) {
        std::vector<ProtoField> mInner;
        if (parseMessage(mField->bytes, mInner)) {
            const ProtoField *nameField = findField(mInner, 12, 2);
            if (!nameField) nameField = findField(mInner, 8, 2);
            if (nameField && !nameField->bytes.isEmpty()) {
                turn.model = QString::fromUtf8(nameField->bytes).trimmed();
            }
        }
    }
    if (turn.model.isEmpty()) {
        turn.model = fallbackModel(data);
    }
    if (turn.model.isEmpty()) {
        turn.model = QStringLiteral("(unknown)");
    }
    const ProtoField *tsField = findField(root, 8, 2);
    if (!tsField) tsField = findField(root, 1, 2);
    if (tsField) {
        turn.timestampMs = parseProtoTimestamp(tsField->bytes);
    }
    outTurns.append(turn);

    for (const ProtoField &f : root) {
        if (f.id == 28 && f.wire == 2) {
            std::vector<ProtoField> retryFields;
            if (parseMessage(f.bytes, retryFields)) {
                const ProtoField *rUsage = findField(retryFields, 2, 2);
                if (rUsage) {
                    AgTurn rTurn;
                    if (parseUsageTokens(rUsage->bytes, rTurn.input, rTurn.cacheRead, rTurn.output, rTurn.reasoning, rTurn.responseId)) {
                        rTurn.model = turn.model;
                        rTurn.timestampMs = turn.timestampMs;
                        outTurns.append(rTurn);
                    }
                }
            }
        }
    }
    return true;
}

qint64 readTrajectoryTimestamp(QSqlDatabase &db) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT data FROM trajectory_metadata_blob LIMIT 1"))) {
        return 0;
    }
    if (query.next()) {
        const QByteArray blob = query.value(0).toByteArray();
        std::vector<ProtoField> fields;
        if (parseMessage(blob, fields)) {
            const ProtoField *f2 = findField(fields, 2, 2);
            if (f2) {
                return parseProtoTimestamp(f2->bytes);
            }
        }
    }
    return 0;
}

QAtomicInteger<int> g_agConnectionCounter = 0;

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
    if (!hasGen && !hasSteps) {
        return false;
    }
    if (hasGen) {
        QSqlQuery cols(db);
        cols.setForwardOnly(true);
        if (cols.exec(QStringLiteral("PRAGMA table_info(gen_metadata)"))) {
            bool hasData = false;
            while (cols.next()) {
                if (cols.value(1).toString() == QStringLiteral("data")) {
                    hasData = true;
                }
            }
            if (!hasData) hasGen = false;
        } else {
            hasGen = false;
        }
    }
    if (hasSteps) {
        QSqlQuery cols(db);
        cols.setForwardOnly(true);
        if (cols.exec(QStringLiteral("PRAGMA table_info(steps)"))) {
            bool hasMetadata = false;
            while (cols.next()) {
                if (cols.value(1).toString() == QStringLiteral("metadata")) {
                    hasMetadata = true;
                }
            }
            if (!hasMetadata) hasSteps = false;
        } else {
            hasSteps = false;
        }
    }
    return hasGen || hasSteps;
}

struct AgFileRows {
    QList<AgTurn> turns;
    QList<QString> dedupeKeys;
    QList<qlonglong> idxs;
    qlonglong skipped = 0;
};

struct AgScoredTurn {
    qint64 fileTimeMs = 0;
    qlonglong idx = 0;
    AgTurn turn;
};

int clampAgLastDays(int days) {
    if (days < 1) {
        return 30;
    }
    if (days > 400) {
        return 400;
    }
    return days;
}

bool collectFileTurns(QSqlDatabase &db,
                      const QString &sourceId,
                      const QString &fileStem,
                      bool hasGen,
                      bool hasSteps,
                      qint64 trajectoryTimestamp,
                      AgFileRows &rows) {
    if (hasGen) {
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if (query.exec(QStringLiteral("SELECT idx, data FROM gen_metadata ORDER BY idx"))) {
            while (query.next()) {
                const qlonglong idx = query.value(0).toLongLong();
                const QByteArray data = query.value(1).toByteArray();
                if (data.isEmpty()) {
                    ++rows.skipped;
                    continue;
                }
                QList<AgTurn> extracted;
                if (!extractGenTurn(data, extracted)) {
                    ++rows.skipped;
                    continue;
                }
                for (int t = 0; t < extracted.size(); ++t) {
                    AgTurn &turn = extracted[t];
                    if (turn.timestampMs == 0 && trajectoryTimestamp > 0) {
                        turn.timestampMs = trajectoryTimestamp;
                    }
                    QString key = turn.responseId;
                    if (key.isEmpty()) {
                        key = fileStem + QStringLiteral(":gen:") + QString::number(idx) + QStringLiteral(":") + QString::number(t);
                    } else {
                        key = sourceId + QStringLiteral(":") + key;
                    }
                    rows.turns.append(std::move(turn));
                    rows.dedupeKeys.append(std::move(key));
                    rows.idxs.append(idx);
                }
            }
        }
    }

    if (hasSteps) {
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if (query.exec(QStringLiteral("SELECT idx, metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx"))) {
            while (query.next()) {
                const qlonglong idx = query.value(0).toLongLong();
                const QByteArray data = query.value(1).toByteArray();
                if (data.isEmpty()) {
                    continue;
                }
                QList<AgTurn> extracted;
                if (!extractStepTurn(data, extracted)) {
                    continue;
                }
                for (int t = 0; t < extracted.size(); ++t) {
                    AgTurn &turn = extracted[t];
                    if (turn.timestampMs == 0 && trajectoryTimestamp > 0) {
                        turn.timestampMs = trajectoryTimestamp;
                    }
                    QString key = turn.responseId;
                    if (key.isEmpty()) {
                        key = fileStem + QStringLiteral(":step:") + QString::number(idx) + QStringLiteral(":") + QString::number(t);
                    } else {
                        key = sourceId + QStringLiteral(":") + key;
                    }
                    rows.turns.append(std::move(turn));
                    rows.dedupeKeys.append(std::move(key));
                    rows.idxs.append(idx);
                }
            }
        }
    }
    return true;
}

struct AgDbRead {
    bool ok{false};
    qint64 trajectoryTimestamp{0};
    qint64 lastStepTimestamp{0};
    QString workspace;
    QString promptSnippet;
    AgFileRows rows;
};

QString extractWorkspaceBasename(const QByteArray &blob) {
    if (blob.isEmpty()) {
        return {};
    }
    std::vector<ProtoField> top;
    if (!parseMessage(blob, top)) {
        return {};
    }
    const ProtoField *inner = findField(top, 1, 2);
    if (!inner) {
        return {};
    }
    std::vector<ProtoField> fields;
    if (!parseMessage(inner->bytes, fields)) {
        return {};
    }
    const ProtoField *uri = findField(fields, 1, 2);
    if (!uri || uri->bytes.isEmpty()) {
        return {};
    }
    QString path = QString::fromUtf8(uri->bytes).trimmed();
    if (path.startsWith(QStringLiteral("file://"))) {
        path = path.mid(7);
    }
    while (path.endsWith(u'/') && path.size() > 1) {
        path.chop(1);
    }
    const int slash = path.lastIndexOf(u'/');
    return slash >= 0 ? path.mid(slash + 1) : path;
}

QString extractFirstPromptSnippet(const QByteArray &payload) {
    if (payload.isEmpty()) {
        return {};
    }
    std::vector<ProtoField> top;
    if (!parseMessage(payload, top)) {
        return {};
    }
    const ProtoField *userInput = findField(top, 19, 2);
    if (!userInput) {
        return {};
    }
    std::vector<ProtoField> fields;
    if (!parseMessage(userInput->bytes, fields)) {
        return {};
    }
    QString text;
    if (const ProtoField *raw = findField(fields, 2, 2); raw && !raw->bytes.isEmpty()) {
        text = QString::fromUtf8(raw->bytes);
    } else if (const ProtoField *chunk = findField(fields, 3, 2); chunk && !chunk->bytes.isEmpty()) {
        std::vector<ProtoField> chunkFields;
        if (parseMessage(chunk->bytes, chunkFields)) {
            if (const ProtoField *part = findField(chunkFields, 1, 2); part && !part->bytes.isEmpty()) {
                text = QString::fromUtf8(part->bytes);
            }
        }
    }
    text = text.simplified();
    if (text.size() > 80) {
        text = text.left(77).trimmed() + QStringLiteral("...");
    }
    return text;
}

void readConversationMeta(QSqlDatabase &db, bool hasSteps, QString &workspace, QString &promptSnippet, qint64 &lastStepTimestamp) {
    {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (q.exec(QStringLiteral("SELECT data FROM trajectory_metadata_blob LIMIT 1")) && q.next()) {
            workspace = extractWorkspaceBasename(q.value(0).toByteArray());
        }
    }
    if (hasSteps) {
        {
            QSqlQuery q(db);
            q.setForwardOnly(true);
            if (q.exec(QStringLiteral("SELECT step_payload FROM steps WHERE step_type = 14 AND step_payload IS NOT NULL ORDER BY idx LIMIT 1")) && q.next()) {
                promptSnippet = extractFirstPromptSnippet(q.value(0).toByteArray());
            }
        }
        {
            QSqlQuery q(db);
            q.setForwardOnly(true);
            if (q.exec(QStringLiteral("SELECT metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx DESC LIMIT 1")) && q.next()) {
                std::vector<ProtoField> fields;
                if (parseMessage(q.value(0).toByteArray(), fields)) {
                    const ProtoField *ts = findField(fields, 8, 2);
                    if (!ts) ts = findField(fields, 1, 2);
                    if (ts) {
                        lastStepTimestamp = parseProtoTimestamp(ts->bytes);
                    }
                }
            }
        }
    }
}

// Owns the whole connection lifetime so callers never hold a QSqlDatabase while
// removeDatabase() runs. Qt warns and disables the connection if any handle is
// still referenced at that point.
AgDbRead readAgRows(const QString &path,
                    const QString &sourceId,
                    const QString &fileStem,
                    QString *error) {
    const QString connectionName =
        QStringLiteral("agusage-%1").arg(g_agConnectionCounter.fetchAndAddOrdered(1));

    AgDbRead out;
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
                pragma.exec(QStringLiteral("PRAGMA mmap_size = 67108864"));
                pragma.exec(QStringLiteral("PRAGMA temp_store = MEMORY"));
            }
            bool hasGen = false;
            bool hasSteps = false;
            if (!checkAgSchema(db, hasGen, hasSteps)) {
                *error = QStringLiteral("Unexpected conversation layout in %1").arg(path);
            } else {
                out.trajectoryTimestamp = readTrajectoryTimestamp(db);
                readConversationMeta(db, hasSteps, out.workspace, out.promptSnippet, out.lastStepTimestamp);
                if (!collectFileTurns(db, sourceId, fileStem, hasGen, hasSteps, out.trajectoryTimestamp, out.rows)) {
                    *error = QStringLiteral("Could not read turns in %1").arg(path);
                } else {
                    out.ok = true;
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return out;
}

struct CachedTurn {
    QString dedupeKey;
    QString model;
    qint64 timestampMs{0};
    qlonglong input{0};
    qlonglong output{0};
    qlonglong cacheRead{0};
    qlonglong reasoning{0};
};

struct CachedFileEntry {
    qint64 mtimeMs{0};
    qint64 fileSize{0};
    qint64 trajectoryTimestamp{0};
    qint64 lastStepTimestamp{0};
    qlonglong skipped{0};
    QString workspace;
    QString promptSnippet;
    QList<CachedTurn> turns;
};

constexpr quint32 kAgFileCacheMagic = 0x41474633; // "AGF3"

QHash<QString, CachedFileEntry> loadAgFileCache(const QString &filePath) {
    QHash<QString, CachedFileEntry> cache;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return cache;
    }
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_5);
    quint32 magic = 0;
    quint32 count = 0;
    in >> magic >> count;
    if (in.status() != QDataStream::Ok || magic != kAgFileCacheMagic || count > 200000) {
        return cache;
    }
    cache.reserve(static_cast<qsizetype>(count));
    for (quint32 i = 0; i < count; ++i) {
        QString key;
        CachedFileEntry entry;
        quint32 turnCount = 0;
        in >> key >> entry.mtimeMs >> entry.fileSize >> entry.trajectoryTimestamp >> entry.lastStepTimestamp >> entry.skipped >> entry.workspace >> entry.promptSnippet >> turnCount;
        if (in.status() != QDataStream::Ok || turnCount > 100000) {
            cache.clear();
            return cache;
        }
        entry.turns.reserve(static_cast<qsizetype>(turnCount));
        for (quint32 t = 0; t < turnCount; ++t) {
            CachedTurn ct;
            in >> ct.dedupeKey >> ct.model >> ct.timestampMs >> ct.input >> ct.output >> ct.cacheRead >> ct.reasoning;
            entry.turns.append(std::move(ct));
        }
        if (in.status() != QDataStream::Ok) {
            cache.clear();
            return cache;
        }
        cache.insert(key, std::move(entry));
    }
    return cache;
}

void saveAgFileCache(const QString &filePath, const QHash<QString, CachedFileEntry> &cache) {
    const int slash = filePath.lastIndexOf(u'/');
    if (slash > 0 && !QDir().mkpath(filePath.left(slash))) {
        return;
    }
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_5);
    out << kAgFileCacheMagic << static_cast<quint32>(cache.size());
    for (auto it = cache.constBegin(); it != cache.constEnd(); ++it) {
        const CachedFileEntry &entry = it.value();
        out << it.key() << entry.mtimeMs << entry.fileSize << entry.trajectoryTimestamp << entry.lastStepTimestamp << entry.skipped
            << entry.workspace << entry.promptSnippet
            << static_cast<quint32>(entry.turns.size());
        for (const CachedTurn &ct : entry.turns) {
            out << ct.dedupeKey << ct.model << ct.timestampMs << ct.input << ct.output << ct.cacheRead << ct.reasoning;
        }
    }
    file.commit();
}

CachedFileEntry buildCachedEntryFromDb(const QString &path,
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

QVariantList buildRankedAgModels(const QHash<QString, AgTokenWindow> &map) {
    std::vector<std::pair<QString, AgTokenWindow>> list;
    list.reserve(map.size());
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        if (it.value().total() > 0) {
            list.emplace_back(it.key(), it.value());
        }
    }
    std::sort(list.begin(), list.end(), [](const auto &left, const auto &right) {
        return left.second.total() > right.second.total();
    });
    QVariantList out;
    out.reserve(static_cast<qsizetype>(list.size()));
    for (const auto &entry : list) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), entry.first);
        item.insert(QStringLiteral("tokens"), entry.second.total());
        item.insert(QStringLiteral("input"), entry.second.input);
        item.insert(QStringLiteral("output"), entry.second.output);
        item.insert(QStringLiteral("cacheRead"), entry.second.cacheRead);
        item.insert(QStringLiteral("reasoning"), entry.second.reasoning);
        out.append(item);
    }
    return out;
}

QVariantList buildRankedAgSources(const QHash<QString, AgTokenWindow> &map) {
    std::vector<std::pair<QString, AgTokenWindow>> list;
    list.reserve(map.size());
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        if (it.value().total() > 0) {
            list.emplace_back(it.key(), it.value());
        }
    }
    std::sort(list.begin(), list.end(), [](const auto &left, const auto &right) {
        return left.second.total() > right.second.total();
    });
    QVariantList out;
    out.reserve(static_cast<qsizetype>(list.size()));
    for (const auto &entry : list) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), entry.first);
        item.insert(QStringLiteral("tokens"), entry.second.total());
        out.append(item);
    }
    return out;
}

struct AgRoot {
    QString id;
    QString dir;
};

} // namespace


QStringList discoverAgRoots() {
    QStringList roots;
    const QString geminiHome =
        QString::fromLocal8Bit(qgetenv("GEMINI_CLI_HOME")).trimmed();
    const QString base = geminiHome.isEmpty()
        ? QDir::homePath() + QStringLiteral("/.gemini")
        : geminiHome;
    roots.append(base + QStringLiteral("/antigravity/conversations"));
    roots.append(base + QStringLiteral("/antigravity-cli/conversations"));
    const QString t3base =
        QDir::homePath() + QStringLiteral("/.t3/userdata/providers/antigravity");
    QDir t3dir(t3base);
    if (t3dir.exists()) {
        const QStringList ids =
            t3dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &id : ids) {
            const QString candidate =
                t3dir.absoluteFilePath(id + QStringLiteral("/antigravity-acp/conversations"));
            if (QDir(candidate).exists()) {
                roots.append(candidate);
            }
        }
    }
    const QString extra =
        QString::fromLocal8Bit(qgetenv("ANTIGRAVITY_USAGE_ROOTS")).trimmed();
    if (!extra.isEmpty()) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QStringList parts = extra.split(u':', Qt::SkipEmptyParts);
#else
        const QStringList parts = extra.split(QStringLiteral(":"), QString::SkipEmptyParts);
#endif
        for (const QString &part : parts) {
            if (!roots.contains(part)) {
                roots.append(part);
            }
        }
    }
    return roots;
}

AgRefreshResult collectAgUsage(const AgWindowBounds &bounds, int lastDays) {
    AgRefreshResult result;
    result.lastDaysRequested = clampAgLastDays(lastDays);
    const QStringList roots = discoverAgRoots();
    for (const QString &root : roots) {
        if (QDir(root).exists()) {
            result.roots.append(root);
        }
    }
    if (result.roots.isEmpty()) {
        result.error = QStringLiteral("No Antigravity conversations found");
        return result;
    }
    result.configured = true;

    static const QTimeZone ist(QStringLiteral("Asia/Kolkata").toLatin1());
    const QTimeZone zone = ist.isValid() ? ist : QTimeZone::systemTimeZone();
    const QDate today = QDateTime::currentDateTimeUtc().toTimeZone(zone).date();
    const int maxDailyDays = qMax(365, result.lastDaysRequested);
    const QDate fullStartDay = today.addDays(-(maxDailyDays - 1));

    QList<int> rangeDays{10, 30, 90, 180, 365};
    if (!rangeDays.contains(result.lastDaysRequested)) {
        rangeDays.append(result.lastDaysRequested);
    }
    QList<qint64> rangeStartMs;
    rangeStartMs.reserve(rangeDays.size());
    for (int d : rangeDays) {
        rangeStartMs.append(bounds.end - qint64(d) * 24 * 60 * 60 * 1000);
    }

    struct AgFileTask {
        QString path;
        QString canonical;
        QString sourceId;
        QString fileStem;
        qint64 mtimeMs{0};
        qint64 fileSize{0};
        qint64 clampedMtimeMs{0};
        qsizetype cacheMissIdx{-1};
        CachedFileEntry entry;
    };

    QVector<AgFileTask> tasks;
    QSet<QString> visitedFiles;
    for (const QString &root : result.roots) {
        const QString sourceId =
            root.contains(QStringLiteral("antigravity-cli")) && !root.contains(QStringLiteral("antigravity-acp"))
            ? QStringLiteral("cli")
            : (root.contains(QStringLiteral("antigravity-acp")) ? QStringLiteral("t3-acp")
                                                                : QStringLiteral("antigravity"));
        QDirIterator it(root,
                        QStringList{QStringLiteral("*.db")},
                        QDir::Files | QDir::Readable,
                        QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            const QString path = it.next();
            const QFileInfo info(path);
            const QString name = info.fileName();
            if (name.endsWith(QStringLiteral("-wal")) || name.endsWith(QStringLiteral("-shm"))
                || name.endsWith(QStringLiteral("-journal"))) {
                continue;
            }
            if (name == QStringLiteral("conversation_summaries.db")) {
                continue;
            }
            const QString canonical = info.canonicalFilePath().isEmpty()
                ? info.absoluteFilePath()
                : info.canonicalFilePath();
            if (visitedFiles.contains(canonical)) {
                continue;
            }
            visitedFiles.insert(canonical);
            const QFileInfo walInfo(path + QStringLiteral("-wal"));
            const qint64 dbMtime = info.lastModified().toMSecsSinceEpoch();
            const qint64 walMtime = walInfo.exists() ? walInfo.lastModified().toMSecsSinceEpoch() : 0;
            const qint64 rawMtime = qMax(dbMtime, walMtime);
            const qint64 totalSize = info.size() + (walInfo.exists() ? walInfo.size() : 0);
            AgFileTask task;
            task.path = path;
            task.canonical = canonical;
            task.sourceId = sourceId;
            task.fileStem = info.completeBaseName();
            task.mtimeMs = rawMtime;
            task.fileSize = totalSize;
            task.clampedMtimeMs = qMin(rawMtime, bounds.end);
            tasks.append(std::move(task));
        }
    }

    const QString fileCachePath = resolveUsageCachePath(QStringLiteral("quick-shell/antigravity-files-v1.dat"));
    QHash<QString, CachedFileEntry> fileCache = loadAgFileCache(fileCachePath);

    QVector<qsizetype> missIndices;
    for (qsizetype i = 0; i < tasks.size(); ++i) {
        const auto cachedIt = fileCache.constFind(tasks[i].canonical);
        if (cachedIt != fileCache.constEnd()
            && cachedIt->mtimeMs == tasks[i].mtimeMs
            && cachedIt->fileSize == tasks[i].fileSize) {
            tasks[i].entry = *cachedIt;
        } else {
            tasks[i].cacheMissIdx = missIndices.size();
            missIndices.append(i);
        }
    }

    QVector<bool> missOk(missIndices.size(), false);
    QVector<QString> missErrors(missIndices.size());
    if (!missIndices.isEmpty()) {
        const unsigned hw = std::thread::hardware_concurrency();
        const size_t threadCount = std::min<size_t>(
            static_cast<size_t>(missIndices.size()),
            std::max<size_t>(1, std::min<size_t>(8, hw == 0 ? 4 : hw)));
        std::atomic<size_t> nextWork{0};
        std::vector<std::thread> workers;
        workers.reserve(threadCount);
        for (size_t t = 0; t < threadCount; ++t) {
            workers.emplace_back([&]() {
                while (true) {
                    const size_t idx = nextWork.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= static_cast<size_t>(missIndices.size())) {
                        break;
                    }
                    AgFileTask &task = tasks[missIndices[static_cast<qsizetype>(idx)]];
                    bool ok = false;
                    QString err;
                    task.entry = buildCachedEntryFromDb(task.path,
                                                        task.sourceId,
                                                        task.fileStem,
                                                        task.mtimeMs,
                                                        task.fileSize,
                                                        &ok,
                                                        &err);
                    missOk[static_cast<qsizetype>(idx)] = ok;
                    missErrors[static_cast<qsizetype>(idx)] = std::move(err);
                }
            });
        }
        for (auto &w : workers) {
            w.join();
        }
    }

    QHash<int, AgTokenWindow> rangeWindows;
    QHash<int, QHash<QString, AgTokenWindow>> rangeModels;
    QHash<int, QHash<QString, AgTokenWindow>> rangeSources;
    QHash<QString, AgTokenWindow> allModels;
    QHash<QDate, AgTokenWindow> dailyMap;
    QHash<QPair<QDate, QString>, AgTokenWindow> dailyModels;
    QSet<QString> seen;
    seen.reserve(tasks.size() * 6);

    struct AgConversationSummary {
        QString id;
        QString title;
        QString workspace;
        QString subSource;
        QString model;
        qint64 timestampMs = 0;
        AgTokenWindow window;
    };
    QList<AgConversationSummary> recentConversations;

    int readable = 0;
    QString firstError;
    bool cacheDirty = !missIndices.isEmpty() || fileCache.size() != tasks.size();

    for (qsizetype i = 0; i < tasks.size(); ++i) {
        const AgFileTask &task = tasks[i];
        if (task.cacheMissIdx >= 0) {
            if (!missOk[task.cacheMissIdx]) {
                if (firstError.isEmpty()) {
                    firstError = missErrors[task.cacheMissIdx];
                }
                continue;
            }
            fileCache.insert(task.canonical, task.entry);
        }

        ++readable;
        ++result.filesScanned;
        result.rowsSkipped += task.entry.skipped;
        const qint64 trajectoryTimestamp = task.entry.trajectoryTimestamp;

        AgTokenWindow convWindow;
        qint64 convLastMs = qMin(task.entry.lastStepTimestamp, bounds.end);
        QString convModel;

        for (const CachedTurn &turn : task.entry.turns) {
            if (seen.contains(turn.dedupeKey)) {
                continue;
            }
            seen.insert(turn.dedupeKey);
            const qint64 actualTimeMs = turn.timestampMs > 0
                ? turn.timestampMs
                : (trajectoryTimestamp > 0 ? trajectoryTimestamp : task.clampedMtimeMs);

            auto addTo = [&](AgTokenWindow &window) {
                window.input += turn.input;
                window.output += turn.output;
                window.cacheRead += turn.cacheRead;
                window.reasoning += turn.reasoning;
            };

            if (actualTimeMs <= bounds.end) {
                addTo(convWindow);
                if (actualTimeMs > convLastMs) {
                    convLastMs = actualTimeMs;
                }
                if (!turn.model.isEmpty() && turn.model != QStringLiteral("(unknown)")) {
                    convModel = turn.model;
                }
            }

            if (actualTimeMs >= bounds.todayStart && actualTimeMs < bounds.end) {
                addTo(result.today);
            }
            if (actualTimeMs >= bounds.weekStart && actualTimeMs < bounds.end) {
                addTo(result.week);
            }
            if (actualTimeMs >= bounds.monthStart && actualTimeMs < bounds.end) {
                addTo(result.month);
            }
            if (actualTimeMs <= bounds.end) {
                addTo(result.allTime);
                if (!turn.model.isEmpty() && turn.model != QStringLiteral("(unknown)")) {
                    addTo(allModels[turn.model]);
                }
            }

            if (actualTimeMs < bounds.end) {
                for (int r = 0; r < rangeDays.size(); ++r) {
                    if (actualTimeMs >= rangeStartMs.at(r)) {
                        const int d = rangeDays.at(r);
                        addTo(rangeWindows[d]);
                        addTo(rangeModels[d][turn.model]);
                        addTo(rangeSources[d][task.sourceId]);
                    }
                }
            }

            const QDate fileDay = QDateTime::fromMSecsSinceEpoch(actualTimeMs, zone).date();
            if (fileDay >= fullStartDay && fileDay <= today) {
                addTo(dailyMap[fileDay]);
                const QString model = turn.model.isEmpty() ? QStringLiteral("(unknown)") : turn.model;
                addTo(dailyModels[qMakePair(fileDay, model)]);
            }
        }

        if (convWindow.total() > 0 && convLastMs > 0) {
            AgConversationSummary conv;
            conv.id = task.fileStem;
            conv.workspace = task.entry.workspace;
            conv.subSource = task.sourceId;
            conv.model = convModel;
            conv.timestampMs = convLastMs;
            conv.window = convWindow;
            if (!task.entry.workspace.isEmpty() && !task.entry.promptSnippet.isEmpty()) {
                conv.title = task.entry.workspace + QStringLiteral(": ") + task.entry.promptSnippet;
            } else if (!task.entry.promptSnippet.isEmpty()) {
                conv.title = task.entry.promptSnippet;
            } else if (!task.entry.workspace.isEmpty()) {
                conv.title = task.entry.workspace + QStringLiteral(" (") + task.fileStem.left(8) + QStringLiteral(")");
            } else {
                conv.title = task.fileStem.left(8);
            }
            recentConversations.append(std::move(conv));
        }
    }

    if (readable == 0) {
        result.error = firstError.isEmpty()
            ? QStringLiteral("Could not read Antigravity conversations")
            : firstError;
        return result;
    }

    if (cacheDirty) {
        saveAgFileCache(fileCachePath, fileCache);
    }

    result.lastDays = rangeWindows.value(result.lastDaysRequested);
    result.monthModels = buildRankedAgModels(rangeModels.value(result.lastDaysRequested));
    result.allModels = buildRankedAgModels(allModels);
    result.monthSources = buildRankedAgSources(rangeSources.value(result.lastDaysRequested));

    for (int d : rangeDays) {
        WindowSlice slice;
        slice.lastDays = rangeWindows.value(d);
        slice.monthModels = buildRankedAgModels(rangeModels.value(d));
        slice.monthSources = buildRankedAgSources(rangeSources.value(d));
        result.rangeSlices.insert(d, std::move(slice));
    }

    QVariantList fullDailyList;
    fullDailyList.reserve(maxDailyDays);
    for (int d = 0; d < maxDailyDays; ++d) {
        const QDate day = fullStartDay.addDays(d);
        const QString dayKey = day.toString(QStringLiteral("yyyy-MM-dd"));
        const AgTokenWindow window = dailyMap.value(day);
        QVariantMap point;
        point.insert(QStringLiteral("date"), dayKey);
        point.insert(QStringLiteral("label"), day.toString(QStringLiteral("d MMM")));
        point.insert(QStringLiteral("weekday"), day.toString(QStringLiteral("ddd")));
        point.insert(QStringLiteral("dayNumber"), day.day());
        point.insert(QStringLiteral("tokens"), window.total());
        point.insert(QStringLiteral("input"), window.input);
        point.insert(QStringLiteral("output"), window.output);
        point.insert(QStringLiteral("cacheRead"), window.cacheRead);
        point.insert(QStringLiteral("reasoning"), window.reasoning);
        fullDailyList.append(point);
    }
    result.fullDailyUsage = fullDailyList;
    result.dailyUsage = fullDailyList.mid(maxDailyDays - result.lastDaysRequested, result.lastDaysRequested);

    QVariantList dailyModelList;
    dailyModelList.reserve(dailyModels.size());
    for (auto it = dailyModels.constBegin(); it != dailyModels.constEnd(); ++it) {
        QVariantMap item;
        item.insert(QStringLiteral("date"), it.key().first.toString(QStringLiteral("yyyy-MM-dd")));
        item.insert(QStringLiteral("name"), it.key().second);
        item.insert(QStringLiteral("tokens"), it.value().total());
        item.insert(QStringLiteral("input"), it.value().input);
        item.insert(QStringLiteral("output"), it.value().output);
        item.insert(QStringLiteral("cacheRead"), it.value().cacheRead);
        item.insert(QStringLiteral("reasoning"), it.value().reasoning);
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
    for (const AgConversationSummary &conv : recentConversations) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), conv.id);
        item.insert(QStringLiteral("title"), conv.title);
        item.insert(QStringLiteral("workspace"), conv.workspace);
        item.insert(QStringLiteral("source"), QStringLiteral("agy"));
        item.insert(QStringLiteral("subSource"), conv.subSource);
        item.insert(QStringLiteral("model"), conv.model);
        item.insert(QStringLiteral("timestampMs"), conv.timestampMs);
        item.insert(QStringLiteral("tokens"), conv.window.total());
        item.insert(QStringLiteral("input"), conv.window.input);
        item.insert(QStringLiteral("output"), conv.window.output);
        item.insert(QStringLiteral("cacheRead"), conv.window.cacheRead);
        item.insert(QStringLiteral("cacheWrite"), conv.window.cacheWrite);
        item.insert(QStringLiteral("reasoning"), conv.window.reasoning);
        item.insert(QStringLiteral("cost"), 0.0);
        recentList.append(item);
    }
    result.recentConversations = recentList;

    result.ok = true;
    result.refreshedAt = agRefreshedAtIst();
    return result;
}

AntigravityUsage::AntigravityUsage(QObject *parent)
    : UsageMonitorBase(QStringLiteral("quick-shell/antigravity-usage.json"),
                       &collectAgUsage,
                       parent) {}

} // namespace qs::plugins
