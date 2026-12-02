#pragma once

#include <QByteArray>
#include <QtGlobal>
#include <cstdint>
#include <vector>

namespace qs::plugins {

// Minimal protobuf wire reader: only varints and length-delimited fields are
// decoded, with strict bounds checks on every read.
struct ProtoField {
    uint32_t id = 0;
    uint8_t wire = 0;
    quint64 varint = 0;
    QByteArray bytes;
};

[[nodiscard]] bool parseProtoMessage(const QByteArray &buf, std::vector<ProtoField> &out);
[[nodiscard]] const ProtoField *findProtoField(const std::vector<ProtoField> &fields,
                                               uint32_t id,
                                               uint8_t wire);
[[nodiscard]] quint64 protoVarint(const std::vector<ProtoField> &fields, uint32_t id);
[[nodiscard]] qint64 parseProtoTimestampMs(const QByteArray &bytes);

} // namespace qs::plugins
