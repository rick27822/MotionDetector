#pragma once
#include "SessionStore.h"
#include "Exercise.h"

namespace motion {
QJsonObject defaultActionScoringRule(Exercise exercise = Exercise::Squat);
StoreResult normalizeActionScoringRule(const QJsonObject &input, QJsonObject &rule);
StoreResult calculateActionScores(const QJsonObject &document, const QJsonObject &rule, QJsonObject &out);
QString actionScoringReason(const QString &code);
QString actionScoringHtml(const QJsonObject &score);
QString actionScoringMarkdown(const QJsonObject &score);
}
