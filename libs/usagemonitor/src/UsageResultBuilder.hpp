#pragma once

#include "UsageTypes.hpp"

#include <QDate>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QVariantList>

namespace qs::plugins {

struct UsageFormatOptions {
    int modelLimit = 0;
    bool includeWriteAndCost = true;
};

struct ConversationRecord {
    QString id;
    QString title;
    QString workspace;
    QString source;
    QString subSource;
    QString model;
    qint64 timestampMs = 0;
    TokenWindow window;
};

[[nodiscard]] QVariantList buildRankedModels(const QHash<QString, TokenWindow> &modelMap,
                                             const UsageFormatOptions &options = {});
[[nodiscard]] QVariantList buildRankedSources(const QHash<QString, TokenWindow> &sourceMap);
[[nodiscard]] QVariantList buildFullDailyUsage(const QDate &fullStartDay,
                                               int maxDailyDays,
                                               const QHash<QDate, TokenWindow> &dailyMap,
                                               bool includeWriteAndCost);
[[nodiscard]] QVariantList buildDailyModelUsage(const QHash<QPair<QDate, QString>, TokenWindow> &dailyModels,
                                                bool includeWriteAndCost);
[[nodiscard]] QVariantList buildRecentConversations(QList<ConversationRecord> &records,
                                                    int limit = 20);

} // namespace qs::plugins
