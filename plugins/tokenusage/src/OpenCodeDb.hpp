#pragma once

#include "UsageResultBuilder.hpp"
#include "UsageTypes.hpp"

#include <QDate>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace qs::plugins {

struct OpenCodeAccumulator {
    TokenRefreshResult *result = nullptr;
    QHash<int, TokenWindow> *rangeWindows = nullptr;
    QHash<QString, TokenWindow> *allModels = nullptr;
    QHash<int, QHash<QString, TokenWindow>> *rangeModels = nullptr;
    QHash<QDate, TokenWindow> *dailyMap = nullptr;
    QHash<QPair<QDate, QString>, TokenWindow> *dailyModels = nullptr;
    QList<ConversationRecord> *recentConversations = nullptr;
};

[[nodiscard]] QStringList discoverOpenCodeDbPaths();

bool collectFromOpenCodeDb(const QString &path,
                           const TokenWindowBounds &bounds,
                           const QList<int> &rangeDays,
                           qint64 dailyStartMs,
                           const QString &tzModifier,
                           OpenCodeAccumulator &acc,
                           QString *error);

} // namespace qs::plugins
