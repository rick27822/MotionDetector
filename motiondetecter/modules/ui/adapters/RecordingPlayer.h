#pragma once
#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

namespace ui {
class RecordingPlayer : public QObject {
    Q_OBJECT
  public:
    explicit RecordingPlayer(QObject *parent);
    ~RecordingPlayer() override;
    void open(const QString &path, bool plainVideo = false);
    void close();
    void seek(int ms);
    void toggle();
    void setRate(double rate);
    int duration() const { return length; }
    bool playing() const { return running; }
    QJsonObject anglesDeg() const { return angles; }
  signals:
    void opened(int ms);
    void seeking();
    void frameReady(const QImage &, int ms, qint64 sourceFrameId, qint64 captureMs);
    void playingChanged(bool playing);
    void failed(const QString &message);
  private:
    QProcess *worker = nullptr;
    QJsonObject angles;
    QByteArray buffer;
    QTimer timer;
    QElapsedTimer clock;
    int length = 0, target = 0, anchor = 0, displayed = 0;
    qint64 generation = 0;
    double speed = 1.;
    bool running = false, busy = false;
    void request();
    void readMessages();
    void fail(const QString &message);
    int now() const;
};
}
