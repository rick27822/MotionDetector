#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace camera {
// Explicit overrides are authoritative, including invalid paths reported to the user.
inline QDir runtimeDirectory() {
    if (qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR"))
        return QDir(qEnvironmentVariable("POSELAB_CAMERA_DIR"));
    QDir app(QCoreApplication::applicationDirPath());
    const auto bundled = app.absoluteFilePath("../Resources/camera");
    if (QFileInfo::exists(bundled + "/camera_runner.py")) return QDir(bundled);
    for (int i = 0; i < 8; ++i) {
        const auto candidate = app.absoluteFilePath("modules/camera");
        if (QFileInfo::exists(candidate + "/camera_runner.py")) return QDir(candidate);
        if (!app.cdUp()) break;
    }
#ifdef POSELAB_CAMERA_SOURCE_DIR
    return QDir(QString::fromUtf8(POSELAB_CAMERA_SOURCE_DIR));
#else
    return QDir("modules/camera");
#endif
}
inline QString runtimePython(const QDir &directory) {
    if (qEnvironmentVariableIsSet("POSELAB_PYTHON"))
        return qEnvironmentVariable("POSELAB_PYTHON");
#ifdef Q_OS_WIN
    return directory.absoluteFilePath(".venv/Scripts/python.exe");
#else
    return directory.absoluteFilePath(".venv/bin/python");
#endif
}
}
