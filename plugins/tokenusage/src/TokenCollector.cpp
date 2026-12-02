#include "TokenCollector.hpp"
#include "OpenCodeDb.hpp"
#include "UsageResultBuilder.hpp"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QPair>
#include <QTimeZone>
#include <utility>

namespace qs::plugins {

TokenRefreshResult collectTokenUsage(const TokenWindowBounds &bounds, int lastDays) {
    TokenRefreshResult result;
    result.lastDaysRequested = clampRequestedLastDays(lastDays);
    TokenWindowBounds rollingBounds = bounds;
    rollingBounds.lastDaysStart =
        bounds.end - qint64(result.lastDaysRequested) * 24 * 60 * 60 * 1000;
    result.dbPaths = discoverOpenCodeDbPaths();
    if (result.dbPaths.isEmpty()) {
        result.error = QStringLiteral("No OpenCode database found");
        return result;
    }
    result.configured = true;

    const QTimeZone zone = usageTimeZone();
    const QDateTime now = QDateTime::currentDateTimeUtc().toTimeZone(zone);
    const QDate today = now.date();
    const int offsetSec = zone.offsetFromUtc(now);
    const QString tzModifier = QStringLiteral("%1%2 seconds")
        .arg(offsetSec >= 0 ? QStringLiteral("+") : QStringLiteral("-"))
        .arg(qAbs(offsetSec));

    const int maxDailyDays = qMax(365, result.lastDaysRequested);
    const QDate fullStartDay = today.addDays(-(maxDailyDays - 1));
    const qint64 dailyStartMs = QDateTime(fullStartDay, QTime(0, 0), zone).toMSecsSinceEpoch();
    const QList<int> rangeDays = defaultRangeDays(result.lastDaysRequested);

    int readable = 0;
    QString firstError;
    QHash<int, TokenWindow> rangeWindows;
    QHash<QString, TokenWindow> allModels;
    QHash<int, QHash<QString, TokenWindow>> rangeModels;
    QHash<QDate, TokenWindow> dailyMap;
    QHash<QPair<QDate, QString>, TokenWindow> dailyModels;
    QList<ConversationRecord> recentConversations;

    OpenCodeAccumulator acc{
        &result,
        &rangeWindows,
        &allModels,
        &rangeModels,
        &dailyMap,
        &dailyModels,
        &recentConversations,
    };

    for (const QString &path : result.dbPaths) {
        QString error;
        if (collectFromOpenCodeDb(path,
                                  rollingBounds,
                                  rangeDays,
                                  dailyStartMs,
                                  tzModifier,
                                  acc,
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

    constexpr UsageFormatOptions kMonthModelOpts{8, true};
    constexpr UsageFormatOptions kAllModelOpts{0, true};

    result.lastDays = rangeWindows.value(result.lastDaysRequested);
    result.monthModels = buildRankedModels(rangeModels.value(result.lastDaysRequested), kMonthModelOpts);
    result.allModels = buildRankedModels(allModels, kAllModelOpts);

    for (int d : rangeDays) {
        WindowSlice slice;
        slice.lastDays = rangeWindows.value(d);
        slice.monthModels = buildRankedModels(rangeModels.value(d), kMonthModelOpts);
        result.rangeSlices.insert(d, std::move(slice));
    }

    result.fullDailyUsage = buildFullDailyUsage(fullStartDay, maxDailyDays, dailyMap, true);
    result.dailyUsage = result.fullDailyUsage.mid(maxDailyDays - result.lastDaysRequested, result.lastDaysRequested);
    result.dailyModelUsage = buildDailyModelUsage(dailyModels, true);
    result.recentConversations = buildRecentConversations(recentConversations, 20);

    result.ok = true;
    result.refreshedAt = refreshedAtIst();
    return result;
}

} // namespace qs::plugins
