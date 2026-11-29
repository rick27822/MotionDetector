#pragma once
#include "CameraManager.h"
namespace ui {
class CameraStream : public camera::CameraManager {
    Q_OBJECT
public:
    explicit CameraStream(QObject *parent = nullptr) : CameraManager(parent) {
        connect(this, &CameraManager::previewReady, this, &CameraStream::frameReady);
    }
signals:
    void frameReady(const QImage &image, const QString &sessionId, qint64 sourceFrameId, qint64 timestampMs);
};
}
