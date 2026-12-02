#include "TokenUsage.hpp"

namespace qs::plugins {

TokenUsage::TokenUsage(QObject *parent)
    : UsageMonitorBase(QStringLiteral("quick-shell/token-usage.json"),
                       &collectTokenUsage,
                       parent) {}

} // namespace qs::plugins
