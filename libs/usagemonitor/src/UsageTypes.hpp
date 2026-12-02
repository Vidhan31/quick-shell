#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

namespace qs::plugins {

struct TokenWindow {
    qlonglong input = 0;
    qlonglong output = 0;
    qlonglong cacheRead = 0;
    qlonglong cacheWrite = 0;
    qlonglong reasoning = 0;
    double cost = 0.0;

    [[nodiscard]] qlonglong total() const {
        return input + output + cacheRead + cacheWrite;
    }

    TokenWindow &operator+=(const TokenWindow &other) {
        input += other.input;
        output += other.output;
        cacheRead += other.cacheRead;
        cacheWrite += other.cacheWrite;
        reasoning += other.reasoning;
        cost += other.cost;
        return *this;
    }
};

struct TokenWindowBounds {
    qint64 todayStart = 0;
    qint64 weekStart = 0;
    qint64 monthStart = 0;
    qint64 end = 0;
    qint64 lastDaysStart = 0;
};

struct WindowSlice {
    TokenWindow lastDays;
    QVariantList monthModels;
    QVariantList monthSources;
};

struct TokenRefreshResult {
    bool ok = false;
    bool configured = false;
    QString error;
    QStringList paths;
    QStringList dbPaths;
    QStringList roots;
    qlonglong filesScanned = 0;
    qlonglong rowsSkipped = 0;
    TokenWindow today;
    TokenWindow week;
    TokenWindow month;
    TokenWindow lastDays;
    TokenWindow allTime;
    int lastDaysRequested = 10;
    QString refreshedAt;
    QVariantList monthModels;
    QVariantList allModels;
    QVariantList monthSources;
    QVariantList dailyUsage;
    QVariantList dailyModelUsage;
    QVariantList fullDailyUsage;
    QVariantList recentConversations;
    QHash<int, WindowSlice> rangeSlices;
};

[[nodiscard]] QTimeZone usageTimeZone();
[[nodiscard]] TokenWindowBounds computeWindowBounds();
[[nodiscard]] QString refreshedAtIst();
[[nodiscard]] QVariantMap splitMap(const TokenWindow &window);
[[nodiscard]] int clampRequestedLastDays(int days);
[[nodiscard]] QList<int> defaultRangeDays(int requestedDays);
[[nodiscard]] QString directoryBasename(const QString &dirPath);

} // namespace qs::plugins

Q_DECLARE_METATYPE(qs::plugins::TokenWindowBounds)
Q_DECLARE_METATYPE(qs::plugins::TokenRefreshResult)
