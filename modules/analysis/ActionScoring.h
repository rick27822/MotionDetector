#pragma once
#include "SessionStore.h"

namespace motion {
QJsonObject defaultActionScoringRule();
StoreResult normalizeActionScoringRule(const QJsonObject &input, QJsonObject &rule);
StoreResult calculateActionScores(const QJsonObject &document, const QJsonObject &rule, QJsonObject &out);
QString actionScoringReason(const QString &code);
QString actionScoringHtml(const QJsonObject &score);
QString actionScoringMarkdown(const QJsonObject &score);
}
