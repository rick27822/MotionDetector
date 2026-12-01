#include "PoseResources.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
namespace pose {
namespace {
QStringList roots() {
    QDir directory(QCoreApplication::applicationDirPath());
    QStringList result{directory.absoluteFilePath("../Resources/pose")};
    for (int i=0; i<9; ++i) {
        result << directory.absoluteFilePath("output/pose-resources");
        if (!directory.cdUp()) break;
    }
    return result;
}
QString libraryName() {
#ifdef Q_OS_MACOS
    return "libonnxruntime.dylib";
#elif defined(Q_OS_WIN)
    return "onnxruntime.dll";
#else
    return "libonnxruntime.so";
#endif
}
}
QString modelResourcePath(const QString &configured) {
    if (!configured.trimmed().isEmpty()) return configured;
    if (qEnvironmentVariableIsSet("MOCAP_POSE_MODEL")) {
        const auto value=qEnvironmentVariable("MOCAP_POSE_MODEL");
        return value=="off" || value=="0" || value=="synthetic" ? QString() : value;
    }
    for (const auto &root : roots()) {
        const auto path=QDir(root).filePath("models/yolov8n-pose.onnx");
        if (QFileInfo(path).isFile()) return QDir::cleanPath(path);
    }
    return {};
}
QString runtimeResourcePath(const QString &configured, const QString &model) {
    if (!configured.trimmed().isEmpty()) return configured;
    if (qEnvironmentVariableIsSet("MOCAP_ORT_LIBRARY")) return qEnvironmentVariable("MOCAP_ORT_LIBRARY");
    QStringList candidates;
    if (!model.isEmpty()) candidates << QFileInfo(model).dir().filePath(libraryName());
    for (const auto &root : roots()) candidates << QDir(root).filePath("runtime/lib/"+libraryName());
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath(libraryName());
    for (const auto &path : candidates) if (QFileInfo(path).isFile()) return QDir::cleanPath(path);
    return {};
}
}
