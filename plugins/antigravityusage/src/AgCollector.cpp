#include "AgCollector.hpp"
#include "AgDbReader.hpp"
#include "AgFileCache.hpp"
#include "UsageCache.hpp"
#include "UsageResultBuilder.hpp"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTimeZone>
#include <QVector>
#include <algorithm>
#include <atomic>
#include <thread>
#include <utility>
#include <vector>

namespace qs::plugins {

namespace {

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

QString sourceIdForRoot(const QString &root) {
    if (root.contains(QStringLiteral("antigravity-cli")) && !root.contains(QStringLiteral("antigravity-acp"))) {
        return QStringLiteral("cli");
    }
    if (root.contains(QStringLiteral("antigravity-acp"))) {
        return QStringLiteral("t3-acp");
    }
    return QStringLiteral("antigravity");
}

QVector<AgFileTask> discoverAgFileTasks(const QStringList &roots, qint64 endMs) {
    QVector<AgFileTask> tasks;
    QSet<QString> visitedFiles;
    for (const QString &root : roots) {
        const QString sourceId = sourceIdForRoot(root);
        QDirIterator it(root,
                        QStringList{QStringLiteral("*.db")},
                        QDir::Files | QDir::Readable,
                        QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            const QString path = it.next();
            const QFileInfo info(path);
            const QString name = info.fileName();
            if (name.endsWith(QStringLiteral("-wal")) || name.endsWith(QStringLiteral("-shm"))
                || name.endsWith(QStringLiteral("-journal"))
                || name == QStringLiteral("conversation_summaries.db")) {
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
            task.clampedMtimeMs = qMin(rawMtime, endMs);
            tasks.append(std::move(task));
        }
    }
    return tasks;
}

void hydrateCacheMisses(QVector<AgFileTask> &tasks,
                        const QHash<QString, CachedFileEntry> &fileCache,
                        QVector<qsizetype> &missIndices,
                        QVector<bool> &missOk,
                        QVector<QString> &missErrors) {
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

    missOk.fill(false, missIndices.size());
    missErrors.resize(missIndices.size());
    if (missIndices.isEmpty()) {
        return;
    }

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
                task.entry = readAgConversationEntry(task.path,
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

QString buildConversationTitle(const CachedFileEntry &entry, const QString &fileStem) {
    if (!entry.workspace.isEmpty() && !entry.promptSnippet.isEmpty()) {
        return entry.workspace + QStringLiteral(": ") + entry.promptSnippet;
    }
    if (!entry.promptSnippet.isEmpty()) {
        return entry.promptSnippet;
    }
    if (!entry.workspace.isEmpty()) {
        return entry.workspace + QStringLiteral(" (") + fileStem.left(8) + QStringLiteral(")");
    }
    return fileStem.left(8);
}

void addTurnToWindow(const CachedTurn &turn, TokenWindow &window) {
    window.input += turn.input;
    window.output += turn.output;
    window.cacheRead += turn.cacheRead;
    window.reasoning += turn.reasoning;
}

} // namespace

QStringList discoverAgRoots() {
    QStringList roots;
    const QString geminiHome = QString::fromLocal8Bit(qgetenv("GEMINI_CLI_HOME")).trimmed();
    const QString base = geminiHome.isEmpty()
        ? QDir::homePath() + QStringLiteral("/.gemini")
        : geminiHome;
    roots.append(base + QStringLiteral("/antigravity/conversations"));
    roots.append(base + QStringLiteral("/antigravity-cli/conversations"));

    const QString t3base = QDir::homePath() + QStringLiteral("/.t3/userdata/providers/antigravity");
    QDir t3dir(t3base);
    if (t3dir.exists()) {
        const QStringList ids = t3dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &id : ids) {
            const QString candidate =
                t3dir.absoluteFilePath(id + QStringLiteral("/antigravity-acp/conversations"));
            if (QDir(candidate).exists()) {
                roots.append(candidate);
            }
        }
    }

    const QString extra = QString::fromLocal8Bit(qgetenv("ANTIGRAVITY_USAGE_ROOTS")).trimmed();
    if (!extra.isEmpty()) {
        const QStringList parts = extra.split(u':', Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            if (!roots.contains(part)) {
                roots.append(part);
            }
        }
    }
    return roots;
}

TokenRefreshResult collectAgUsage(const TokenWindowBounds &bounds, int lastDays) {
    TokenRefreshResult result;
    result.lastDaysRequested = clampRequestedLastDays(lastDays);
    for (const QString &root : discoverAgRoots()) {
        if (QDir(root).exists()) {
            result.roots.append(root);
        }
    }
    if (result.roots.isEmpty()) {
        result.error = QStringLiteral("No Antigravity conversations found");
        return result;
    }
    result.configured = true;

    const QTimeZone zone = usageTimeZone();
    const QDate today = QDateTime::currentDateTimeUtc().toTimeZone(zone).date();
    const int maxDailyDays = qMax(365, result.lastDaysRequested);
    const QDate fullStartDay = today.addDays(-(maxDailyDays - 1));

    const QList<int> rangeDays = defaultRangeDays(result.lastDaysRequested);
    QList<qint64> rangeStartMs;
    rangeStartMs.reserve(rangeDays.size());
    for (int d : rangeDays) {
        rangeStartMs.append(bounds.end - qint64(d) * 24 * 60 * 60 * 1000);
    }

    QVector<AgFileTask> tasks = discoverAgFileTasks(result.roots, bounds.end);
    const QString fileCachePath = resolveUsageCachePath(QStringLiteral("quick-shell/antigravity-files-v1.dat"));
    QHash<QString, CachedFileEntry> fileCache = loadAgFileCache(fileCachePath);

    QVector<qsizetype> missIndices;
    QVector<bool> missOk;
    QVector<QString> missErrors;
    hydrateCacheMisses(tasks, fileCache, missIndices, missOk, missErrors);

    QHash<int, TokenWindow> rangeWindows;
    QHash<int, QHash<QString, TokenWindow>> rangeModels;
    QHash<int, QHash<QString, TokenWindow>> rangeSources;
    QHash<QString, TokenWindow> allModels;
    QHash<QDate, TokenWindow> dailyMap;
    QHash<QPair<QDate, QString>, TokenWindow> dailyModels;
    QList<ConversationRecord> recentConversations;
    QSet<QString> seen;
    seen.reserve(tasks.size() * 6);

    int readable = 0;
    QString firstError;
    const bool cacheDirty = !missIndices.isEmpty() || fileCache.size() != tasks.size();

    for (const AgFileTask &task : tasks) {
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

        TokenWindow convWindow;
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

            if (actualTimeMs <= bounds.end) {
                addTurnToWindow(turn, convWindow);
                if (actualTimeMs > convLastMs) {
                    convLastMs = actualTimeMs;
                }
                if (!turn.model.isEmpty() && turn.model != QStringLiteral("(unknown)")) {
                    convModel = turn.model;
                }
            }

            if (actualTimeMs >= bounds.todayStart && actualTimeMs < bounds.end) {
                addTurnToWindow(turn, result.today);
            }
            if (actualTimeMs >= bounds.weekStart && actualTimeMs < bounds.end) {
                addTurnToWindow(turn, result.week);
            }
            if (actualTimeMs >= bounds.monthStart && actualTimeMs < bounds.end) {
                addTurnToWindow(turn, result.month);
            }
            if (actualTimeMs <= bounds.end) {
                addTurnToWindow(turn, result.allTime);
                if (!turn.model.isEmpty() && turn.model != QStringLiteral("(unknown)")) {
                    addTurnToWindow(turn, allModels[turn.model]);
                }
            }

            if (actualTimeMs < bounds.end) {
                for (int r = 0; r < rangeDays.size(); ++r) {
                    if (actualTimeMs >= rangeStartMs.at(r)) {
                        const int d = rangeDays.at(r);
                        addTurnToWindow(turn, rangeWindows[d]);
                        addTurnToWindow(turn, rangeModels[d][turn.model]);
                        addTurnToWindow(turn, rangeSources[d][task.sourceId]);
                    }
                }
            }

            const QDate fileDay = QDateTime::fromMSecsSinceEpoch(actualTimeMs, zone).date();
            if (fileDay >= fullStartDay && fileDay <= today) {
                addTurnToWindow(turn, dailyMap[fileDay]);
                const QString model = turn.model.isEmpty() ? QStringLiteral("(unknown)") : turn.model;
                addTurnToWindow(turn, dailyModels[qMakePair(fileDay, model)]);
            }
        }

        if (convWindow.total() > 0 && convLastMs > 0) {
            ConversationRecord conv;
            conv.id = task.fileStem;
            conv.title = buildConversationTitle(task.entry, task.fileStem);
            conv.workspace = task.entry.workspace;
            conv.source = QStringLiteral("agy");
            conv.subSource = task.sourceId;
            conv.model = convModel;
            conv.timestampMs = convLastMs;
            conv.window = convWindow;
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

    constexpr UsageFormatOptions kModelOpts{0, false};

    result.lastDays = rangeWindows.value(result.lastDaysRequested);
    result.monthModels = buildRankedModels(rangeModels.value(result.lastDaysRequested), kModelOpts);
    result.allModels = buildRankedModels(allModels, kModelOpts);
    result.monthSources = buildRankedSources(rangeSources.value(result.lastDaysRequested));

    for (int d : rangeDays) {
        WindowSlice slice;
        slice.lastDays = rangeWindows.value(d);
        slice.monthModels = buildRankedModels(rangeModels.value(d), kModelOpts);
        slice.monthSources = buildRankedSources(rangeSources.value(d));
        result.rangeSlices.insert(d, std::move(slice));
    }

    result.fullDailyUsage = buildFullDailyUsage(fullStartDay, maxDailyDays, dailyMap, false);
    result.dailyUsage = result.fullDailyUsage.mid(maxDailyDays - result.lastDaysRequested, result.lastDaysRequested);
    result.dailyModelUsage = buildDailyModelUsage(dailyModels, false);
    result.recentConversations = buildRecentConversations(recentConversations, 20);

    result.ok = true;
    result.refreshedAt = refreshedAtIst();
    return result;
}

} // namespace qs::plugins
