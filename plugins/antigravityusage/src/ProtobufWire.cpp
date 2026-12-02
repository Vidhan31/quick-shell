#include "ProtobufWire.hpp"

namespace qs::plugins {

namespace {

bool readVarint(const QByteArray &buf, int &pos, quint64 &out) {
    quint64 result = 0;
    int shift = 0;
    while (pos < buf.size()) {
        const uint8_t byte = static_cast<uint8_t>(buf.at(pos++));
        if (shift >= 64) {
            return false;
        }
        result |= static_cast<quint64>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) {
            out = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

} // namespace

bool parseProtoMessage(const QByteArray &buf, std::vector<ProtoField> &out) {
    int pos = 0;
    while (pos < buf.size()) {
        quint64 key = 0;
        if (!readVarint(buf, pos, key)) {
            return false;
        }
        ProtoField field;
        field.id = static_cast<uint32_t>(key >> 3);
        field.wire = static_cast<uint8_t>(key & 0x07);
        if (field.id == 0) {
            return false;
        }
        if (field.wire == 0) {
            if (!readVarint(buf, pos, field.varint)) {
                return false;
            }
        } else if (field.wire == 2) {
            quint64 length = 0;
            if (!readVarint(buf, pos, length)) {
                return false;
            }
            if (length > static_cast<quint64>(buf.size() - pos)) {
                return false;
            }
            field.bytes = buf.mid(pos, static_cast<qsizetype>(length));
            pos += static_cast<int>(length);
        } else if (field.wire == 5) {
            if (pos + 4 > buf.size()) {
                return false;
            }
            pos += 4;
        } else if (field.wire == 1) {
            if (pos + 8 > buf.size()) {
                return false;
            }
            pos += 8;
        } else {
            return false;
        }
        out.push_back(std::move(field));
    }
    return true;
}

const ProtoField *findProtoField(const std::vector<ProtoField> &fields, uint32_t id, uint8_t wire) {
    for (const ProtoField &field : fields) {
        if (field.id == id && field.wire == wire) {
            return &field;
        }
    }
    return nullptr;
}

quint64 protoVarint(const std::vector<ProtoField> &fields, uint32_t id) {
    const ProtoField *field = findProtoField(fields, id, 0);
    return field ? field->varint : 0;
}

qint64 parseProtoTimestampMs(const QByteArray &bytes) {
    if (bytes.isEmpty()) {
        return 0;
    }
    std::vector<ProtoField> fields;
    if (!parseProtoMessage(bytes, fields)) {
        return 0;
    }
    const quint64 sec = protoVarint(fields, 1);
    const quint64 nanos = protoVarint(fields, 2);
    if (sec > 0) {
        return static_cast<qint64>(sec) * 1000 + static_cast<qint64>(nanos / 1000000);
    }
    return 0;
}

} // namespace qs::plugins
