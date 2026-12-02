#pragma once

#include "AgFileCache.hpp"

#include <QString>
#include <QtGlobal>

namespace qs::plugins {

[[nodiscard]] CachedFileEntry readAgConversationEntry(const QString &path,
                                                      const QString &sourceId,
                                                      const QString &fileStem,
                                                      qint64 mtimeMs,
                                                      qint64 fileSize,
                                                      bool *ok,
                                                      QString *error);

} // namespace qs::plugins
