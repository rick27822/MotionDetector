#include "RecordingPlayer.h"
#include "CameraRuntime.h"
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <limits>
#include <cmath>

namespace ui {
RecordingPlayer::RecordingPlayer(QObject *parent) : QObject(parent) {
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] { target = now(); request(); });
}
RecordingPlayer::~RecordingPlayer() { close(); }
void RecordingPlayer::close() {
    timer.stop();
    running = busy = false;
    length = target = anchor = displayed = 0;
    angles = {};
    ++generation;
    buffer.clear();
    if (worker) {
        disconnect(worker, nullptr, this, nullptr);
        worker->closeWriteChannel();
        // Decoder is read-only. Switching sessions can cancel an outstanding seek.
        if (worker->state() != QProcess::NotRunning) {
            worker->kill();
            worker->waitForFinished(1000);
        }
        worker->deleteLater();
        worker = nullptr;
    }
}
void RecordingPlayer::fail(const QString &message) {
    close();
    emit failed(message);
}
void RecordingPlayer::open(const QString &path, bool plainVideo) {
    close();
    worker = new QProcess(this);
    worker->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(worker, &QProcess::readyReadStandardOutput, this, &RecordingPlayer::readMessages);
    auto *openedWorker = worker;
    connect(worker, &QProcess::errorOccurred, this, [this, openedWorker] {
        if (worker == openedWorker) fail(openedWorker->errorString());
    });
    connect(worker, &QProcess::finished, this, [this, openedWorker] {
        if (worker != openedWorker) return;
        readMessages();
        if (worker == openedWorker) fail("录像解码进程已退出");
    });
    const QDir dir = camera::runtimeDirectory();
    QStringList arguments{dir.absoluteFilePath("playback_runner.py"), path};
    if (plainVideo) arguments.append("--plain-video");
    worker->start(camera::runtimePython(dir), arguments);
}
int RecordingPlayer::now() const {
    return int(qBound(qint64(0), anchor + qint64(clock.elapsed() * speed), qint64(length)));
}
void RecordingPlayer::seek(int ms) {
    if (!length) return;
    timer.stop();
    anchor = target = qBound(0, ms, length);
    clock.restart();
    ++generation;
    if (target != displayed) emit seeking();
    request();
}
void RecordingPlayer::toggle() {
    if (!length) return;
    running = !running;
    seek(running && displayed == length ? 0 : displayed);
    emit playingChanged(running);
}
void RecordingPlayer::setRate(double rate) {
    if (!std::isfinite(rate) || rate < .25 || rate > 4.) return;
    int pos = running ? now() : displayed;
    speed = rate;
    if (running) seek(pos);
}
void RecordingPlayer::request() {
    if (!worker || busy || !length) return;
    busy = true;
    QJsonObject cmd{{"ms",target},{"id",generation}};
    worker->write(QJsonDocument(cmd).toJson(QJsonDocument::Compact) + '\n');
}
void RecordingPlayer::readMessages() {
    if (!worker) return;
    auto *currentWorker = worker;
    buffer += worker->readAllStandardOutput();
    while (worker == currentWorker && buffer.size() >= 4) {
        auto n = qFromBigEndian<quint32>(buffer.constData());
        if (!n || n > 65536) return fail("无效的录像消息头");
        if (buffer.size() < 4+n) return;
        auto h = QJsonDocument::fromJson(buffer.mid(4,n)).object();
        auto bytes = h["payloadLength"].toInteger(-1);
        if (h["version"].toInt() != 1 || bytes < 0 || bytes > 32*1024*1024)
            return fail("无效的录像载荷");
        if (buffer.size() < 4+n+bytes) return;
        auto type = h["type"].toString();
        const auto payload = buffer.mid(4+n, bytes);
        buffer.remove(0,4+n+bytes);
        if (type == "error") return fail(h["message"].toString());
        if (type == "opened") {
            auto ms = h["durationMs"].toInteger();
            if (ms <= 0 || ms > std::numeric_limits<int>::max()) return fail("录像时长无效");
            length = int(ms);
            emit opened(length);
            if (worker != currentWorker) return;
            seek(0);
        } else if (type == "frame") {
            busy = false;
            if (h["requestId"].toInteger(-1) != generation) request();
            else {
                int w = h["width"].toInt(), ht = h["height"].toInt();
                if (w <= 0 || ht <= 0 || w > bytes/3 || qint64(w)*3*ht != bytes)
                    return fail("录像图像尺寸无效");
                auto data = reinterpret_cast<const uchar *>(payload.constData());
                auto img = QImage(data,w,ht,w*3,QImage::Format_BGR888).copy();
                displayed = h["ms"].toInt();
                angles = h["anglesDeg"].toObject();
                emit frameReady(img, displayed, h["sourceFrameId"].toInteger(), h["timestampMs"].toInteger());
                if (worker != currentWorker) return;
                if (running && displayed >= length) {
                    running = false;
                    emit playingChanged(false);
                } else if (running) {
                    int delay = int(std::ceil((h["nextMs"].toInt() - now())/speed));
                    timer.start(qMax(0,delay));
                }
            }
        } else return fail("不支持的录像消息");
    }
}
}
