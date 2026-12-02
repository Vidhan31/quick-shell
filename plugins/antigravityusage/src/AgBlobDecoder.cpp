#include "AgBlobDecoder.hpp"
#include "ProtobufWire.hpp"
#include "UsageTypes.hpp"

#include <QRegularExpression>
#include <vector>

namespace qs::plugins {

namespace {

// Older or placeholder rows omit the explicit model field, so fall back to a
// generic model-id pattern scan rather than hardcoding model names.
QString fallbackModel(const QByteArray &blob) {
    static const QRegularExpression pattern(
        QStringLiteral("(gemini-[A-Za-z0-9_.\\-]+|MODEL_[A-Z0-9_]+)"));
    const QString text = QString::fromUtf8(blob);
    const QRegularExpressionMatch match = pattern.match(text);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString resolveTurnModel(const QString &primary, const QByteArray &rawBlob) {
    if (!primary.isEmpty()) {
        return primary;
    }
    const QString fb = fallbackModel(rawBlob);
    return fb.isEmpty() ? QStringLiteral("(unknown)") : fb;
}

bool parseUsageTokens(const QByteArray &usageBytes, AgTurn &out) {
    std::vector<ProtoField> tokens;
    if (!parseProtoMessage(usageBytes, tokens)) {
        return false;
    }
    const qlonglong inA = static_cast<qlonglong>(protoVarint(tokens, 1));
    const qlonglong inB = static_cast<qlonglong>(protoVarint(tokens, 2));
    out.input = inA + inB;
    out.cacheRead = static_cast<qlonglong>(protoVarint(tokens, 5));
    out.output = static_cast<qlonglong>(protoVarint(tokens, 9));
    out.reasoning = static_cast<qlonglong>(protoVarint(tokens, 10));

    if (const ProtoField *rid = findProtoField(tokens, 11, 2); rid && !rid->bytes.isEmpty()) {
        out.responseId = QString::fromUtf8(rid->bytes).trimmed();
    }
    if (out.input < 0 || out.cacheRead < 0 || out.output < 0 || out.reasoning < 0) {
        return false;
    }
    return !(out.input == 0 && out.cacheRead == 0 && out.output == 0 && out.reasoning == 0);
}

void appendRetryTurns(const std::vector<ProtoField> &fields,
                      uint32_t retryFieldId,
                      const AgTurn &baseTurn,
                      QList<AgTurn> &outTurns) {
    for (const ProtoField &f : fields) {
        if (f.id != retryFieldId || f.wire != 2) {
            continue;
        }
        std::vector<ProtoField> retryFields;
        if (!parseProtoMessage(f.bytes, retryFields)) {
            continue;
        }
        const ProtoField *rUsage = findProtoField(retryFields, 2, 2);
        if (!rUsage) {
            continue;
        }
        AgTurn rTurn;
        if (parseUsageTokens(rUsage->bytes, rTurn)) {
            rTurn.model = baseTurn.model;
            rTurn.timestampMs = baseTurn.timestampMs;
            outTurns.append(std::move(rTurn));
        }
    }
}

} // namespace

bool extractGenTurn(const QByteArray &data, QList<AgTurn> &outTurns) {
    std::vector<ProtoField> top;
    if (!parseProtoMessage(data, top)) {
        return false;
    }
    const ProtoField *outer = findProtoField(top, 1, 2);
    if (!outer) {
        return false;
    }
    std::vector<ProtoField> inner;
    if (!parseProtoMessage(outer->bytes, inner)) {
        return false;
    }
    const ProtoField *usage = findProtoField(inner, 4, 2);
    if (!usage) {
        return false;
    }

    AgTurn turn;
    if (!parseUsageTokens(usage->bytes, turn)) {
        return false;
    }

    QString model;
    if (const ProtoField *modelField = findProtoField(inner, 19, 2);
        modelField && !modelField->bytes.isEmpty()) {
        model = QString::fromUtf8(modelField->bytes).trimmed();
    }
    turn.model = resolveTurnModel(model, data);

    if (const ProtoField *f9 = findProtoField(inner, 9, 2)) {
        std::vector<ProtoField> f9Fields;
        if (parseProtoMessage(f9->bytes, f9Fields)) {
            if (const ProtoField *f4 = findProtoField(f9Fields, 4, 2)) {
                turn.timestampMs = parseProtoTimestampMs(f4->bytes);
            }
        }
    }
    if (turn.timestampMs == 0) {
        if (const ProtoField *f8 = findProtoField(inner, 8, 2)) {
            turn.timestampMs = parseProtoTimestampMs(f8->bytes);
        }
    }

    outTurns.append(turn);
    appendRetryTurns(inner, 17, turn, outTurns);
    return true;
}

bool extractStepTurn(const QByteArray &data, QList<AgTurn> &outTurns) {
    std::vector<ProtoField> root;
    if (!parseProtoMessage(data, root)) {
        return false;
    }
    const ProtoField *usage = findProtoField(root, 9, 2);
    if (!usage) {
        return false;
    }

    AgTurn turn;
    if (!parseUsageTokens(usage->bytes, turn)) {
        return false;
    }

    QString model;
    if (const ProtoField *mField = findProtoField(root, 24, 2)) {
        std::vector<ProtoField> mInner;
        if (parseProtoMessage(mField->bytes, mInner)) {
            const ProtoField *nameField = findProtoField(mInner, 12, 2);
            if (!nameField) {
                nameField = findProtoField(mInner, 8, 2);
            }
            if (nameField && !nameField->bytes.isEmpty()) {
                model = QString::fromUtf8(nameField->bytes).trimmed();
            }
        }
    }
    turn.model = resolveTurnModel(model, data);

    const ProtoField *tsField = findProtoField(root, 8, 2);
    if (!tsField) {
        tsField = findProtoField(root, 1, 2);
    }
    if (tsField) {
        turn.timestampMs = parseProtoTimestampMs(tsField->bytes);
    }

    outTurns.append(turn);
    appendRetryTurns(root, 28, turn, outTurns);
    return true;
}

qint64 extractTrajectoryTimestampMs(const QByteArray &blob) {
    std::vector<ProtoField> fields;
    if (!parseProtoMessage(blob, fields)) {
        return 0;
    }
    const ProtoField *f2 = findProtoField(fields, 2, 2);
    return f2 ? parseProtoTimestampMs(f2->bytes) : 0;
}

qint64 extractStepTimestampMs(const QByteArray &metadataBlob) {
    std::vector<ProtoField> fields;
    if (!parseProtoMessage(metadataBlob, fields)) {
        return 0;
    }
    const ProtoField *ts = findProtoField(fields, 8, 2);
    if (!ts) {
        ts = findProtoField(fields, 1, 2);
    }
    return ts ? parseProtoTimestampMs(ts->bytes) : 0;
}

QString extractWorkspaceBasename(const QByteArray &blob) {
    if (blob.isEmpty()) {
        return {};
    }
    std::vector<ProtoField> top;
    if (!parseProtoMessage(blob, top)) {
        return {};
    }
    const ProtoField *inner = findProtoField(top, 1, 2);
    if (!inner) {
        return {};
    }
    std::vector<ProtoField> fields;
    if (!parseProtoMessage(inner->bytes, fields)) {
        return {};
    }
    const ProtoField *uri = findProtoField(fields, 1, 2);
    if (!uri || uri->bytes.isEmpty()) {
        return {};
    }
    QString path = QString::fromUtf8(uri->bytes).trimmed();
    if (path.startsWith(QStringLiteral("file://"))) {
        path = path.mid(7);
    }
    return directoryBasename(path);
}

QString extractFirstPromptSnippet(const QByteArray &payload) {
    if (payload.isEmpty()) {
        return {};
    }
    std::vector<ProtoField> top;
    if (!parseProtoMessage(payload, top)) {
        return {};
    }
    const ProtoField *userInput = findProtoField(top, 19, 2);
    if (!userInput) {
        return {};
    }
    std::vector<ProtoField> fields;
    if (!parseProtoMessage(userInput->bytes, fields)) {
        return {};
    }
    QString text;
    if (const ProtoField *raw = findProtoField(fields, 2, 2); raw && !raw->bytes.isEmpty()) {
        text = QString::fromUtf8(raw->bytes);
    } else if (const ProtoField *chunk = findProtoField(fields, 3, 2); chunk && !chunk->bytes.isEmpty()) {
        std::vector<ProtoField> chunkFields;
        if (parseProtoMessage(chunk->bytes, chunkFields)) {
            if (const ProtoField *part = findProtoField(chunkFields, 1, 2); part && !part->bytes.isEmpty()) {
                text = QString::fromUtf8(part->bytes);
            }
        }
    }
    text = text.simplified();
    if (text.size() > 80) {
        text = text.left(77).trimmed() + QStringLiteral("...");
    }
    return text;
}

} // namespace qs::plugins
