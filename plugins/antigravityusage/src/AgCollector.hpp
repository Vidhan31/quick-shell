#pragma once

#include "UsageTypes.hpp"

#include <QStringList>

namespace qs::plugins {

[[nodiscard]] QStringList discoverAgRoots();
[[nodiscard]] TokenRefreshResult collectAgUsage(const TokenWindowBounds &bounds, int lastDays = 10);

} // namespace qs::plugins
