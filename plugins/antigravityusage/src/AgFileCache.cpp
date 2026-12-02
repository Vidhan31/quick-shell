#include "AgFileCache.hpp"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <utility>

namespace qs::plugins {

namespace {
constexpr quint32 kAgFileCacheMagic = 0x41474633; // "AGF3"
} // namespace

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
        in >> key >> entry.mtimeMs >> entry.fileSize >> entry.trajectoryTimestamp
           >> entry.lastStepTimestamp >> entry.skipped >> entry.workspace
           >> entry.promptSnippet >> turnCount;
        if (in.status() != QDataStream::Ok || turnCount > 100000) {
            cache.clear();
            return cache;
        }
        entry.turns.reserve(static_cast<qsizetype>(turnCount));
        for (quint32 t = 0; t < turnCount; ++t) {
            CachedTurn ct;
            in >> ct.dedupeKey >> ct.model >> ct.timestampMs
               >> ct.input >> ct.output >> ct.cacheRead >> ct.reasoning;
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
        out << it.key() << entry.mtimeMs << entry.fileSize << entry.trajectoryTimestamp
            << entry.lastStepTimestamp << entry.skipped << entry.workspace
            << entry.promptSnippet << static_cast<quint32>(entry.turns.size());
        for (const CachedTurn &ct : entry.turns) {
            out << ct.dedupeKey << ct.model << ct.timestampMs
                << ct.input << ct.output << ct.cacheRead << ct.reasoning;
        }
    }
    file.commit();
}

} // namespace qs::plugins
