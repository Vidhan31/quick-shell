#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QtGlobal>

namespace qs::plugins {

struct AgTurn {
    qlonglong input = 0;
    qlonglong cacheRead = 0;
    qlonglong output = 0;
    qlonglong reasoning = 0;
    qint64 timestampMs = 0;
    QString responseId;
    QString model;
};

[[nodiscard]] bool extractGenTurn(const QByteArray &data, QList<AgTurn> &outTurns);
[[nodiscard]] bool extractStepTurn(const QByteArray &data, QList<AgTurn> &outTurns);
[[nodiscard]] qint64 extractTrajectoryTimestampMs(const QByteArray &blob);
[[nodiscard]] qint64 extractStepTimestampMs(const QByteArray &metadataBlob);
[[nodiscard]] QString extractWorkspaceBasename(const QByteArray &blob);
[[nodiscard]] QString extractFirstPromptSnippet(const QByteArray &payload);

} // namespace qs::plugins
