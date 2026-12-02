#pragma once

#include "TokenCollector.hpp"
#include "UsageMonitorBase.hpp"

#include <QtQml/qqmlregistration.h>

namespace qs::plugins {

class TokenUsage : public UsageMonitorBase {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit TokenUsage(QObject *parent = nullptr);
    ~TokenUsage() override = default;
};

} // namespace qs::plugins
