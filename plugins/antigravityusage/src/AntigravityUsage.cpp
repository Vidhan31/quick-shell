#include "AntigravityUsage.hpp"

namespace qs::plugins {

AntigravityUsage::AntigravityUsage(QObject *parent)
    : UsageMonitorBase(QStringLiteral("quick-shell/antigravity-usage.json"),
                       &collectAgUsage,
                       parent) {}

} // namespace qs::plugins
