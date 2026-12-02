#include "UsageResultBuilder.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace qs::plugins {

namespace {

void insertWindowBreakdown(QVariantMap &item, const TokenWindow &window, bool includeWriteAndCost) {
    item.insert(QStringLiteral("tokens"), window.total());
    item.insert(QStringLiteral("input"), window.input);
    item.insert(QStringLiteral("output"), window.output);
    item.insert(QStringLiteral("cacheRead"), window.cacheRead);
    if (includeWriteAndCost) {
        item.insert(QStringLiteral("cacheWrite"), window.cacheWrite);
        item.insert(QStringLiteral("cost"), window.cost);
    }
    item.insert(QStringLiteral("reasoning"), window.reasoning);
}

std::vector<std::pair<QString, TokenWindow>> sortWindowsByTotal(const QHash<QString, TokenWindow> &map,
                                                                int limit) {
    std::vector<std::pair<QString, TokenWindow>> ranked;
    ranked.reserve(map.size());
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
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
    return ranked;
}

} // namespace

QVariantList buildRankedModels(const QHash<QString, TokenWindow> &modelMap,
                               const UsageFormatOptions &options) {
    const auto ranked = sortWindowsByTotal(modelMap, options.modelLimit);
    QVariantList out;
    out.reserve(static_cast<qsizetype>(ranked.size()));
    for (const auto &entry : ranked) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), entry.first);
        insertWindowBreakdown(item, entry.second, options.includeWriteAndCost);
        out.append(item);
    }
    return out;
}

QVariantList buildRankedSources(const QHash<QString, TokenWindow> &sourceMap) {
    const auto ranked = sortWindowsByTotal(sourceMap, 0);
    QVariantList out;
    out.reserve(static_cast<qsizetype>(ranked.size()));
    for (const auto &entry : ranked) {
        QVariantMap item;
        item.insert(QStringLiteral("name"), entry.first);
        item.insert(QStringLiteral("tokens"), entry.second.total());
        out.append(item);
    }
    return out;
}

QVariantList buildFullDailyUsage(const QDate &fullStartDay,
                                 int maxDailyDays,
                                 const QHash<QDate, TokenWindow> &dailyMap,
                                 bool includeWriteAndCost) {
    QVariantList out;
    out.reserve(maxDailyDays);
    for (int d = 0; d < maxDailyDays; ++d) {
        const QDate day = fullStartDay.addDays(d);
        const TokenWindow window = dailyMap.value(day);
        QVariantMap point;
        point.insert(QStringLiteral("date"), day.toString(QStringLiteral("yyyy-MM-dd")));
        point.insert(QStringLiteral("label"), day.toString(QStringLiteral("d MMM")));
        point.insert(QStringLiteral("weekday"), day.toString(QStringLiteral("ddd")));
        point.insert(QStringLiteral("dayNumber"), day.day());
        insertWindowBreakdown(point, window, includeWriteAndCost);
        out.append(point);
    }
    return out;
}

QVariantList buildDailyModelUsage(const QHash<QPair<QDate, QString>, TokenWindow> &dailyModels,
                                  bool includeWriteAndCost) {
    QVariantList out;
    out.reserve(dailyModels.size());
    for (auto it = dailyModels.constBegin(); it != dailyModels.constEnd(); ++it) {
        QVariantMap item;
        item.insert(QStringLiteral("date"), it.key().first.toString(QStringLiteral("yyyy-MM-dd")));
        item.insert(QStringLiteral("name"), it.key().second);
        insertWindowBreakdown(item, it.value(), includeWriteAndCost);
        out.append(item);
    }
    return out;
}

QVariantList buildRecentConversations(QList<ConversationRecord> &records, int limit) {
    std::sort(records.begin(), records.end(), [](const auto &a, const auto &b) {
        return a.timestampMs > b.timestampMs;
    });
    if (limit > 0 && records.size() > limit) {
        records.resize(limit);
    }
    QVariantList out;
    out.reserve(records.size());
    for (const ConversationRecord &conv : records) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), conv.id);
        item.insert(QStringLiteral("title"), conv.title);
        item.insert(QStringLiteral("workspace"), conv.workspace);
        item.insert(QStringLiteral("source"), conv.source);
        if (!conv.subSource.isEmpty()) {
            item.insert(QStringLiteral("subSource"), conv.subSource);
        }
        item.insert(QStringLiteral("model"), conv.model);
        item.insert(QStringLiteral("timestampMs"), conv.timestampMs);
        insertWindowBreakdown(item, conv.window, true);
        out.append(item);
    }
    return out;
}

} // namespace qs::plugins
