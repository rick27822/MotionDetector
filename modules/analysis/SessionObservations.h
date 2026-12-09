#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>

namespace motion {
struct SessionObservation {
    QJsonObject angles;
    bool observed = true;
};
// Video capture and inference have independent cadences. An encoded frame with
// no inference is not a negative detection. Explicit invalid poses remain gaps.
class SessionObservations {
    QHash<qint64, QJsonObject> poses_;
    bool sparse_;
public:
    explicit SessionObservations(const QJsonObject &document)
        : sparse_(!document["poses"].toArray().isEmpty() ||
                  document["archiveOrigin"] == "application-recording") {
        for (const auto &value : document["poses"].toArray()) {
            const auto pose = value.toObject();
            poses_.insert(pose["sourceFrameId"].toInteger(), pose);
        }
    }
    SessionObservation at(const QJsonObject &frame) const {
        const auto found = poses_.constFind(frame["sourceFrameId"].toInteger());
        if (found != poses_.cend()) return {found.value()["anglesDeg"].toObject(), true};
        const auto angles = frame["anglesDeg"].toObject();
        // Legacy angle-only recordings have no full-pose sampling information.
        return {angles, !sparse_ || !angles.isEmpty()};
    }
};
}
