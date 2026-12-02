#include "UsageTypes.hpp"

#include <QDate>
#include <QDateTime>
#include <QTimeZone>

namespace qs::plugins {

QTimeZone usageTimeZone() {
    static const QTimeZone ist(QStringLiteral("Asia/Kolkata").toLatin1());
    return ist.isValid() ? ist : QTimeZone::systemTimeZone();
}

TokenWindowBounds computeWindowBounds() {
    const QTimeZone zone = usageTimeZone();
    const QDate today = QDateTime::currentDateTimeUtc().toTimeZone(zone).date();
    auto dayStartMs = [&](const QDate &day) {
        return QDateTime(day, QTime(0, 0), zone).toMSecsSinceEpoch();
    };
    TokenWindowBounds bounds;
    bounds.todayStart = dayStartMs(today);
    bounds.weekStart = dayStartMs(today.addDays(-(today.dayOfWeek() - 1)));
    bounds.monthStart = dayStartMs(today.addDays(-29));
    bounds.end = QDateTime::currentMSecsSinceEpoch();
    bounds.lastDaysStart = bounds.end - qint64(10) * 24 * 60 * 60 * 1000;
    return bounds;
}

QString refreshedAtIst() {
    const QTimeZone zone = usageTimeZone();
    const QDateTime now = QDateTime::currentDateTimeUtc().toTimeZone(zone);
    const QString label = zone.id() == QByteArray("Asia/Kolkata")
        ? QStringLiteral(" IST")
        : QStringLiteral(" ") + QString::fromLatin1(zone.id());
    return now.toString(QStringLiteral("dd MMM yyyy, hh:mm AP")) + label;
}

QVariantMap splitMap(const TokenWindow &window) {
    QVariantMap map;
    map.insert(QStringLiteral("input"), window.input);
    map.insert(QStringLiteral("output"), window.output);
    map.insert(QStringLiteral("cacheRead"), window.cacheRead);
    map.insert(QStringLiteral("cacheWrite"), window.cacheWrite);
    map.insert(QStringLiteral("reasoning"), window.reasoning);
    return map;
}

int clampRequestedLastDays(int days) {
    if (days < 1) {
        return 30;
    }
    if (days > 400) {
        return 400;
    }
    return days;
}

QList<int> defaultRangeDays(int requestedDays) {
    QList<int> rangeDays{10, 30, 90, 180, 365};
    if (!rangeDays.contains(requestedDays)) {
        rangeDays.append(requestedDays);
    }
    return rangeDays;
}

QString directoryBasename(const QString &dirPath) {
    QString clean = dirPath.trimmed();
    while (clean.endsWith(u'/') && clean.size() > 1) {
        clean.chop(1);
    }
    const int slash = clean.lastIndexOf(u'/');
    return slash >= 0 ? clean.mid(slash + 1) : clean;
}

} // namespace qs::plugins
