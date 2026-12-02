#pragma once

#include "UsageTypes.hpp"

#include <QStringList>

namespace qs::plugins {

[[nodiscard]] QStringList discoverOpenCodeDbPaths();
[[nodiscard]] TokenRefreshResult collectTokenUsage(const TokenWindowBounds &bounds, int lastDays = 10);

} // namespace qs::plugins
