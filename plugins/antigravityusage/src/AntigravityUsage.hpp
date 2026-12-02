#pragma once

#include "AgCollector.hpp"
#include "UsageMonitorBase.hpp"

#include <QtQml/qqmlregistration.h>

namespace qs::plugins {

class AntigravityUsage : public UsageMonitorBase {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit AntigravityUsage(QObject *parent = nullptr);
    ~AntigravityUsage() override = default;
};

} // namespace qs::plugins
