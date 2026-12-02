#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QtGlobal>

namespace qs::plugins {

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

[[nodiscard]] QHash<QString, CachedFileEntry> loadAgFileCache(const QString &filePath);
void saveAgFileCache(const QString &filePath, const QHash<QString, CachedFileEntry> &cache);

} // namespace qs::plugins
