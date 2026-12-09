#include "SessionDataService.h"
#include "../../../../modules/analysis/SessionStore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QHash>
#include <QMap>

namespace ui {
SessionDataService::SessionDataService(QString directory, QObject *parent)
    : QObject(parent), m_directory(std::move(directory)), m_worker(new QObject) {
    m_thread.setObjectName("SessionStorage");
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}
SessionDataService::~SessionDataService() {
    drain();
    m_thread.quit();
    m_thread.wait();
}
void SessionDataService::drain() {
    QMetaObject::invokeMethod(m_worker, [] {}, Qt::BlockingQueuedConnection);
}
void SessionDataService::list() {
    QMetaObject::invokeMethod(m_worker, [this] {
        motion::SessionStore store(m_directory);
        QJsonArray items;
        const auto result = store.listSessions(items);
        emit listed(items, result.ok() ? QString() : result.message);
    }, Qt::QueuedConnection);
}
void SessionDataService::load(const QString &id, quint64 request) {
    QMetaObject::invokeMethod(m_worker, [this, id, request] {
        motion::SessionStore store(m_directory);
        QJsonObject document;
        const auto result = store.loadSession(id, document);
        emit loaded(id, request, document, result.ok() ? QString() : result.message);
    }, Qt::QueuedConnection);
}
void SessionDataService::importRecording(const QString &path, const QJsonArray &poses,
                                       const QJsonObject &context, quint64 request) {
    QMetaObject::invokeMethod(m_worker, [this, path, poses, context, request] {
        const QString directory = QFileInfo(path).isDir() ? QFileInfo(path).absoluteFilePath()
                                                        : QFileInfo(path).absolutePath();
        motion::SessionStore store(m_directory);
        auto work = [&]() -> motion::StoreResult {
            if (!store.status().ok()) return store.status();
            QFile manifest(QDir(directory).filePath("recording.json"));
            if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 1024*1024)
                return {motion::StoreStatus::IoError, "无法读取录像清单或清单超过1MiB"};
            const auto summary = QJsonDocument::fromJson(manifest.readAll()).object();
            const auto id = summary["recordingId"].toString();
            QJsonObject existing;
            const auto found = store.loadSession(id, existing);
            if (found.ok()) {
                // Opening an already archived recording must never erase its full poses/rules.
                if (QDir::cleanPath(existing["videoPath"].toString()) !=
                    QDir::cleanPath(QDir(directory).filePath("video.mp4")))
                    return {motion::StoreStatus::InvalidData, "同一录像ID已指向其他目录，请先恢复原录像路径"};
                if (poses.isEmpty() && context["archiveOrigin"] != "application-recording") return {};
            }
            if (!found.ok() && found.status != motion::StoreStatus::NotFound) return found;
            QFile index(QDir(directory).filePath("frames.jsonl"));
            if (!index.open(QIODevice::ReadOnly) || index.size() > 128*1024*1024)
                return {motion::StoreStatus::IoError, "无法读取录像索引或索引超过128MiB"};
            QHash<qint64, qint64> frames;
            while (!index.atEnd()) {
                const auto row = QJsonDocument::fromJson(index.readLine()).object();
                frames.insert(row["sourceFrameId"].toInteger(-1), row["timestampMs"].toInteger(-1));
                if (frames.size() > 100000)
                    return {motion::StoreStatus::InvalidData, "录像超过100000帧短片段上限"};
            }
            // Only completed inference for frames actually written into this recording is archived.
            QMap<qint64, QJsonObject> matched;
            if (found.ok()) for (const auto &v : existing["poses"].toArray()) {
                const auto p = v.toObject(); matched.insert(p["sourceFrameId"].toInteger(), p);
            }
            for (const auto &value : poses) {
                const auto pose = value.toObject();
                const auto frame = pose["sourceFrameId"].toInteger(-1);
                if (pose["sourceSessionId"] == summary["sessionId"] && frames.contains(frame) &&
                    frames[frame] == pose["timestampMs"].toInteger(-1)) matched.insert(frame, pose);
            }
            QJsonArray filtered;
            for (const auto &pose : matched) filtered.append(pose);
            auto metadata = found.ok() ? existing : context;
            if (found.ok() && context["archiveOrigin"] == "application-recording")
                for (auto i = context.begin(); i != context.end(); ++i) metadata[i.key()] = i.value();
            return store.importRecording(directory, filtered, metadata);
        };
        const auto result = work();
        QJsonObject document;
        if (result.ok()) {
            QFile file(QDir(directory).filePath("recording.json"));
            if (!file.open(QIODevice::ReadOnly)) {
                emit imported(request, {}, "归档已写入，但无法重新读取录像清单"); return;
            }
            const auto id = QJsonDocument::fromJson(file.readAll()).object()["recordingId"].toString();
            const auto loaded = store.loadSession(id, document);
            emit imported(request, document, loaded.ok() ? QString() : loaded.message);
        } else emit imported(request, {}, result.message);
    }, Qt::QueuedConnection);
}
void SessionDataService::exportFile(const QString &id, const QString &path, const QString &format) {
    QMetaObject::invokeMethod(m_worker, [this, id, path, format] {
        motion::SessionStore store(m_directory);
        const auto result = format == "scores-csv" ? store.exportScoresCsv(id,path) : format == "csv" ? store.exportCsv(id, path)
                                             : store.exportReport(id, path, format);
        emit exported(id, path, result.ok() ? QString() : result.message);
    }, Qt::QueuedConnection);
}
void SessionDataService::score(const QString &id,const QJsonObject &rule,quint64 request) {
    QMetaObject::invokeMethod(m_worker,[this,id,rule,request] {
        motion::SessionStore store(m_directory);QJsonObject document;
        const auto result=store.scoreSession(id,rule,document);
        emit scored(id,request,document,result.ok()?QString():result.message);
    },Qt::QueuedConnection);
}
}
