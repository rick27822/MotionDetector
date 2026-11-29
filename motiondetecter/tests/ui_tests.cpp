#include "mainwindow.h"
#include "modules/ui/adapters/AnalysisM0Adapter.h"
#include "modules/ui/adapters/PoseSampleReader.h"
#include "CameraRuntime.h"
#include "modules/ui/pages/DetectionConfigPage.h"
#include "modules/ui/pages/RealtimePage.h"
#include "modules/ui/pages/PlaybackPage.h"
#include <QJsonDocument>
#include "modules/ui/theme/Theme.h"
#include "modules/ui/widgets/ChartView.h"
#include "modules/ui/widgets/Controls.h"
#include "modules/ui/widgets/VideoView.h"
#include <QButtonGroup>
#include <QComboBox>
#include <QFile>
#include <QPainter>
#include <QInputDialog>
#include <QFileDialog>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <thread>
#include <limits>
using namespace ui;
class PreviewPaintCounter : public QObject {
public:
    int latest = 0, painted = 0, lastPainted = 0;
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::Paint && latest != lastPainted) {
            ++painted;
            lastPainted = latest;
        }
        return false;
    }
};
class UiTests : public QObject {
    Q_OBJECT
    static void snapshot(MainWindow &w, const QString &name) {
        QString dir = qEnvironmentVariable("POSELAB_EVIDENCE_DIR");
        if (dir.isEmpty())
            return;
        QDir().mkpath(dir);
        w.resize(1440, 900);
        w.show();
        QApplication::processEvents();
        QImage image(w.centralWidget()->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        w.centralWidget()->render(&image);
        image.save(QDir(dir).filePath(name + ".png"));
    }
    static core::PoseResult livePose(qint64 t, float knee, int frame = -1) {
        core::PoseResult p;
        p.timestampMs = t;
        p.frameId = frame;
        p.detected = true;
        p.setAngle(core::JointAngle::LeftKnee, knee);
        p.setAngle(core::JointAngle::Trunk, 0);
        return p;
    }
    static void completeRep(RealtimeController *c, const QString &token, qint64 start = 0) {
        const float angles[] = {170, 140, 90, 140, 170};
        for (int i = 0; i < 5; ++i)
            c->onPoseReady(livePose(start + i * 200, angles[i]), token);
    }
  private slots:
    void cameraRuntimeDoesNotDependOnWorkingDirectory() {
        const auto before = camera::runtimeDirectory().absolutePath();
        const auto cwd = QDir::currentPath();
        QTemporaryDir dir;
        QVERIFY(QDir::setCurrent(dir.path()));
        const auto after = camera::runtimeDirectory().absolutePath();
        const bool restored = QDir::setCurrent(cwd);
        QVERIFY(restored);
        QCOMPARE(after, before);
        QVERIFY(QFileInfo::exists(QDir(after).filePath("camera_runner.py")));
    }
    void replayCanSwitchToCameraAndRejectOldResults() {
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR"))
            QSKIP("Requires the configured camera Python environment");
        QTemporaryDir dir;
        MainWindow w(dir.path());
        QString error;
        QVERIFY(w.startPoseReplay(":/fixtures/pose.json", error));
        const auto oldToken = w.realtime()->sessionId();
        auto page = w.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        QVERIFY(source->isEnabled());
        QSignalSpy frames(page->camera, &CameraStream::frameReady);
        source->setCurrentIndex(source->findData(-4));
        QVERIFY(!w.replay()->loaded());
        QVERIFY(!w.realtime()->enabled());
        QVERIFY(!w.detection()->realtimeMode());
        w.realtime()->onPoseReady(livePose(800, 170), oldToken);
        QVERIFY(!w.realtime()->pose().detected);
        QTRY_VERIFY_WITH_TIMEOUT(frames.size() >= 3, 10000);
        QVERIFY(page->findChild<QPushButton *>("toggleRecording")->isEnabled());
        const auto session = frames.last()[1].toString();
        page->disconnectCamera();
        const auto count = frames.size();
        QTest::qWait(100);
        QCOMPARE(frames.size(), count);
        page->findChild<QPushButton *>("toggleDetection")->click();
        QTRY_VERIFY_WITH_TIMEOUT(frames.size() > count, 10000);
        QVERIFY(frames.last()[1].toString() != session);
        source->setCurrentIndex(0);
        QVERIFY(!page->cameraSelected());
        QVERIFY(w.startPoseReplay(":/fixtures/pose.json", error));
        QVERIFY(w.replay()->loaded());
        QVERIFY(!w.state()->cameraInput);
        QVERIFY(w.realtime()->sessionId() != oldToken);
    }
    void recordingFailureRecoveryAndCloseFromFrameCallback() {
        const auto recording = qEnvironmentVariable("POSELAB_TEST_RECORDING");
        if (recording.isEmpty()) QSKIP("Requires an indexed test recording");
        QTemporaryDir dir;
        RecordingPlayer player(nullptr);
        QSignalSpy errors(&player, &RecordingPlayer::failed);
        QSignalSpy frames(&player, &RecordingPlayer::frameReady);
        player.open(dir.filePath("missing/video.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(errors.size(), 1, 10000);
        QCOMPARE(player.duration(), 0);
        QVERIFY(player.anglesDeg().isEmpty());
        player.open(recording);
        QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty(), 10000);
        QVERIFY(player.duration() > 0);
        connect(&player, &RecordingPlayer::frameReady, &player,
                [&] { player.close(); });
        const auto count = frames.size();
        player.seek(player.duration());
        QTRY_VERIFY_WITH_TIMEOUT(frames.size() > count, 5000);
        QCOMPARE(player.duration(), 0);
        QVERIFY(player.anglesDeg().isEmpty());
        QVERIFY(!player.playing());
        QTest::qWait(100);
        QCOMPARE(errors.size(), 1);
    }
    void captureSettingsReachDemoAndPersist() {
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR"))
            QSKIP("Requires the configured camera Python environment");
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.show();
        auto resolution = w.findChild<QComboBox *>("captureResolution");
        auto fps = w.findChild<QComboBox *>("captureFps");
        resolution->setCurrentText("640 × 480");
        fps->setCurrentIndex(fps->findData(15));
        auto adaptive = w.findChild<ToggleField *>("cameraAdaptiveQuality");
        adaptive->setChecked(false);
        auto page = w.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        QSignalSpy frames(page->camera, &CameraStream::frameReady);
        source->setCurrentIndex(source->findData(-4));
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().resolution, QSize(640,480),10000);
        const auto session = frames.last()[1].toString();
        resolution->setCurrentText("1280 × 720");
        fps->setCurrentIndex(fps->findData(30));
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().resolution, QSize(1280,720),5000);
        QCOMPARE(frames.last()[1].toString(),session);
        auto protocol = w.findChild<QComboBox *>("networkProtocol");
        protocol->setCurrentText("RTSP");
        w.navigate(PageId::Devices);
        snapshot(w,"camera-devices");
        page->disconnectCamera();
        MainWindow restarted(dir.path());
        QCOMPARE(restarted.state()->config.resolution,QString("1280 × 720"));
        QCOMPARE(restarted.state()->config.fps,30);
        QCOMPARE(restarted.state()->config.networkProtocol,QString("RTSP"));
        QVERIFY(!restarted.state()->config.adaptiveQuality);
    }
    void recordDemoInRealtimePage() {
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR"))
            QSKIP("Set POSELAB_CAMERA_DIR to run the camera process integration test");
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.show();
        auto page = window.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        auto record = page->findChild<QPushButton *>("toggleRecording");
        QJsonObject result;
        connect(page->camera, &CameraStream::recordingChanged, this,
                [&](const QJsonObject &event){ result = event; });
        // Both selections occur before the child announces ready. Only demo starts.
        source->setCurrentIndex(source->findData(-4));
        page->camera->start("demo");
        QTRY_VERIFY_WITH_TIMEOUT(record->isEnabled(), 10000);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QTimer::singleShot(150, [&] {
            auto picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(picker);
            page->camera->stop();
            QFileInfo chosen(dir.path());
            picker->setDirectory(chosen.absolutePath());
            picker->selectFile(chosen.fileName());
            picker->QDialog::accept();
        });
        QTest::mouseClick(record, Qt::LeftButton);
        QVERIFY(page->findChild<QLabel *>("cameraRecordingResult")->text().contains("录像未开始"));
        QVERIFY(record->text() != "处理中…");
        page->camera->start("demo");
        QTRY_VERIFY_WITH_TIMEOUT(record->isEnabled(), 10000);
        QTimer::singleShot(150, [&] {
            auto picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(picker);
            QFileInfo chosen(dir.path());
            picker->setDirectory(chosen.absolutePath());
            picker->selectFile(chosen.fileName());
            picker->QDialog::accept();
        });
        QTest::mouseClick(record, Qt::LeftButton);
        QVERIFY(!page->camera->startRecording(dir.path()));
        QTRY_COMPARE_WITH_TIMEOUT(result["state"].toString(), QString("started"), 10000);
        QVERIFY(!page->camera->startRecording(dir.path()));
        const QString token = window.beginRealtimeInput("录像角度联测");
        connect(page->camera,&CameraStream::frameReady,&window,
                [&](const QImage &, const QString &, qint64 id,qint64 ms) {
            window.realtime()->onPoseReady(livePose(ms,92.5f,int(id)),token);
        });
        QTest::qWait(1200);
        snapshot(window,"camera-recording");
        QTest::mouseClick(record, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(result["state"].toString(), QString("finished"), 10000);
        const QFileInfo file(result["path"].toString());
        QVERIFY(file.size() > 1000);
        QVERIFY(result["frames"].toInt() >= 2);
        QVERIFY(result["framesWithAngles"].toInt() > 0);
        QVERIFY(QFile::exists(file.dir().filePath("frames.jsonl")));
        QVERIFY(page->findChild<QLabel *>("cameraRecordingResult")->text().contains("打开录像"));
        qInfo() << "P1 recorded H.264 frames" << result["frames"].toInt();
        auto playback = window.findChild<PlaybackPage *>();
        auto player = playback->findChild<RecordingPlayer *>();
        QSignalSpy decoded(player, &RecordingPlayer::frameReady);
        auto link = page->findChild<QLabel *>("cameraRecordingResult");
        emit link->linkActivated(QUrl::fromLocalFile(file.absoluteFilePath()).toString());
        QCOMPARE(window.currentPage(), PageId::Playback);
        QTRY_VERIFY_WITH_TIMEOUT(!decoded.isEmpty(), 10000);
        QFile index(file.dir().filePath("frames.jsonl"));
        QVERIFY(index.open(QIODevice::ReadOnly));
        while (!index.atEnd()) {
            const auto row = QJsonDocument::fromJson(index.readLine()).object();
            if (row["anglesDeg"].toObject().contains("leftKnee")) {
                player->seek(int((row["pts"].toInteger()+89)/90));
                QTRY_COMPARE_WITH_TIMEOUT(player->anglesDeg().value("leftKnee").toDouble(),92.5,5000);
                snapshot(window,"camera-playback");
                return;
            }
        }
        QFAIL("No indexed knee angle");
    }
    void recordingSeekPauseAndResume() {
        QString path = qEnvironmentVariable("POSELAB_TEST_RECORDING");
        if (path.isEmpty()) QSKIP("Requires a 4.2 MP4 recording");
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.show();
        window.navigate(PageId::Playback);
        auto page = window.findChild<PlaybackPage *>();
        auto player = page->findChild<RecordingPlayer *>();
        auto slider = page->findChild<QSlider *>("playbackPosition");
        auto play = page->findChild<QPushButton *>("playPause");
        int at = -1;
        qint64 id = -1, stamp = -1;
        QImage last;
        connect(player, &RecordingPlayer::frameReady, this, [&](const QImage &img, int ms, qint64 i, qint64 t) {
            last = img; at = ms; id = i; stamp = t;
        });
        page->openRecording(path);
        QTRY_COMPARE_WITH_TIMEOUT(at, 0, 10000);
        QFile index(QFileInfo(path).dir().filePath("frames.jsonl"));
        QVERIFY(index.open(QIODevice::ReadOnly));
        QList<QJsonObject> rows;
        while (!index.atEnd()) rows.append(QJsonDocument::fromJson(index.readLine()).object());
        for (int ms : {player->duration()/2, player->duration(), 0}) {
            slider->setValue(ms);
            QTRY_COMPARE_WITH_TIMEOUT(at, ms, 5000);
            auto expected = rows.first();
            for (const auto &row : rows) {
                if (row["pts"].toInteger() > ms*90LL) break;
                expected = row;
            }
            QCOMPARE(id, expected["sourceFrameId"].toInteger());
            QCOMPARE(stamp, expected["timestampMs"].toInteger());
            const auto size = page->video->size();
            QSize fitted = last.size().scaled(size, Qt::KeepAspectRatio);
            QImage reference(size,QImage::Format_ARGB32);
            QPainter p(&reference);
            p.drawImage(QRect(QPoint((size.width()-fitted.width())/2,(size.height()-fitted.height())/2),fitted),last);
            p.end();
            const QPoint center(size.width()/2,size.height()/2);
            QCOMPARE(page->video->grab().toImage().pixelColor(center), reference.pixelColor(center));
            qInfo() << "P4 seek" << at << "sourceFrameId" << id << "captureMs" << stamp;
        }
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(at > 0, 3000);
        QTest::mouseClick(play, Qt::LeftButton);
        int paused = at;
        QTest::qWait(150);
        QCOMPARE(at, paused);
        page->findChild<QComboBox *>("playbackRate")->setCurrentIndex(3);
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(!player->playing(), player->duration()+3000);
        QCOMPARE(at,player->duration());
        auto sample = page->findChild<QPushButton *>("session");
        QVERIFY(sample);
        QTest::mouseClick(sample, Qt::LeftButton);
        QVERIFY(page->chart->isVisible());
    }
    void settingsReachDevicePage_data() {
        QTest::addColumn<bool>("phone");
        QTest::newRow("desktop") << false;
        QTest::newRow("phone") << true;
    }
    void settingsReachDevicePage() {
        QFETCH(bool, phone);
        const QString host = qEnvironmentVariable("POSELAB_DEVICE_PHONE_HOST");
        if ((phone && host.isEmpty()) || (!phone && !qEnvironmentVariableIsSet("POSELAB_TEST_CAMERA")))
            QSKIP("Requires the selected physical camera");
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.show();
        window.navigate(PageId::Settings);
        window.findChild<QComboBox *>("captureResolution")->setCurrentText("640 × 480");
        auto fps = window.findChild<QComboBox *>("captureFps");
        fps->setCurrentIndex(fps->findData(15));
        QCOMPARE(window.state()->config.fps, 15);
        QCOMPARE(window.state()->config.resolution, QString("640 × 480"));
        window.navigate(PageId::Devices);
        auto camera = window.findChild<RealtimePage *>()->camera;
        const bool profile = phone && qEnvironmentVariableIsSet("POSELAB_PHONE_PROFILE");
        if (profile) {
            window.findChild<QComboBox *>("captureResolution")->setCurrentText("1280 × 720");
            fps->setCurrentIndex(fps->findData(30));
        }
        PreviewPaintCounter paints;
        window.findChild<RealtimePage *>()->video->installEventFilter(&paints);
        int count = 0;
        QString currentSession;
        QSize size;
        connect(camera,&CameraStream::frameReady,&window,
                [&](const QImage &img,const QString &session,qint64,qint64) {
            ++count;
            ++paints.latest;
            size = img.size();
            currentSession = session;
        });
        auto metrics = window.findChild<QLabel *>("liveDeviceMetrics");
        if (phone) {
            connect(camera, &CameraStream::pairingReady, &window, [&](const QImage &image) {
                QVERIFY(!image.isNull());
                const QString path = qEnvironmentVariable("POSELAB_TEST_QR_FILE");
                if (!path.isEmpty()) QVERIFY(image.save(path));
                qInfo() << "P2 pairing QR ready";
            });
            QTimer::singleShot(100, [host] {
                auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->setTextValue(host);
                dialog->accept();
            });
        }
        window.findChild<QPushButton *>(phone ? "liveConnectPhone" : "liveConnectPC")->click();
        QTRY_VERIFY_WITH_TIMEOUT(count >= 30, phone ? 600000 : 30000);
        QTRY_VERIFY_WITH_TIMEOUT(metrics->text().contains("fps"), 5000);
        qInfo().noquote() << "P2 received" << count << "frames;" << metrics->text();
        QVERIFY(metrics->text().startsWith(QString("%1 × %2").arg(size.width()).arg(size.height())));
        if (profile) {
            QCOMPARE(qMax(size.height(),size.width()),1280);
            window.navigate(PageId::Realtime);
            QJsonObject recording;
            connect(camera,&CameraStream::recordingChanged,&window,[&](const QJsonObject &r){recording=r;});
            QVERIFY(camera->startRecording(dir.path()));
            QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(),QString("started"),5000);
            const auto sid = currentSession;
            QElapsedTimer timer;
            timer.start();
            for (int i=0; i<=20; ++i) {
                const auto sample = camera->property("pipelineSample").toJsonObject();
                qInfo().noquote() << "PROFILE" << timer.elapsed() << count << paints.painted
                                  << QJsonDocument(sample).toJson(QJsonDocument::Compact).trimmed();
                if (i<20) QTest::qWait(1000);
            }
            QCOMPARE(currentSession,sid);
            camera->stopRecording();
            QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(),QString("finished"),15000);
            QProcess verification;
            const QDir module(qEnvironmentVariable("POSELAB_CAMERA_DIR"));
            verification.start(qEnvironmentVariable("POSELAB_PYTHON",module.filePath(".venv/Scripts/python.exe")),
                               {module.filePath("tests/check_recorded_frames.py"),recording["path"].toString()});
            QVERIFY(verification.waitForFinished(30000));
            QVERIFY2(verification.exitCode()==0,verification.readAllStandardError().constData());
            qInfo().noquote() << verification.readAllStandardOutput().trimmed();
        } else if (phone && qEnvironmentVariableIsSet("POSELAB_PHONE_LIVE_SETTINGS")) {
            const auto sid = currentSession;
            QElapsedTimer elapsed;
            elapsed.start();
            window.findChild<QComboBox *>("captureResolution")->setCurrentText("1280 × 720");
            fps->setCurrentIndex(fps->findData(30));
            QTRY_VERIFY_WITH_TIMEOUT(qMax(camera->deviceInfo().resolution.width(),
                                          camera->deviceInfo().resolution.height()) >= 1000,30000);
            qInfo() << "Resize observed after ms:" << elapsed.elapsed() << size;
            count = 0;
            QTRY_VERIFY_WITH_TIMEOUT(count >= 60,15000);
            QCOMPARE(currentSession,sid);
            qInfo().noquote() << "Phone after P6 change:" << metrics->text();
        } else if (!phone) {
            QCOMPARE(size,QSize(640,480));
            const auto session = currentSession;
            window.navigate(PageId::Settings);
            window.findChild<QComboBox *>("captureResolution")->setCurrentText("1280 × 720");
            QTRY_VERIFY_WITH_TIMEOUT(camera->deviceInfo().resolution == QSize(1280,720),8000);
            QCOMPARE(currentSession,session);
            qInfo() << "P6 live resize without restart:" << camera->deviceInfo().resolution;
            window.navigate(PageId::Devices);
        }
        window.findChild<QPushButton *>("liveDisconnectDevice")->click();
        QCOMPARE(window.findChild<QLabel *>("liveDeviceName")->text(), QString("未连接"));
        QCOMPARE(metrics->text(), QString("—"));
        int stopped = count;
        QTest::qWait(250);
        QCOMPARE(count, stopped);
    }
    void phoneInRealtimePage() {
        const QString host = qEnvironmentVariable("POSELAB_TEST_PHONE_HOST");
        if (host.isEmpty()) QSKIP("Requires a phone on the same Wi-Fi");
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.show();
        auto page = window.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        QString session;
        int frames = 0, completed = 0;
        bool disconnected = false;
        connect(page->camera, &CameraStream::pairingReady, this, [](const QImage &qr) {
            QVERIFY(!qr.isNull());
            qInfo() << "P1 pairing QR ready";
        });
        connect(page->camera, &CameraStream::statusChanged, this, [&](const QString &status) {
            qInfo().noquote() << "P1 phone:" << status;
            if (frames >= 30 && status.contains("断开")) disconnected = true;
        });
        connect(page->camera, &CameraStream::frameReady, this,
                [&](const QImage &image, const QString &sid, qint64, qint64) {
            if (session != sid) {
                if (completed) QVERIFY(disconnected);
                session = sid;
                frames = 0;
            }
            if (++frames == 30) {
                ++completed;
                qInfo() << "P1 phone received" << frames << image.size() << session.left(8);
            }
        });
        QTimer::singleShot(100, [host] {
            auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setTextValue(host);
            dialog->accept();
        });
        source->setCurrentIndex(source->findData(-3));
        QTRY_VERIFY_WITH_TIMEOUT(completed >= 2, 300000);
        source->setCurrentIndex(0);
    }
    void cameraInRealtimePage() {
        if (!qEnvironmentVariableIsSet("POSELAB_TEST_CAMERA"))
            QSKIP("Set POSELAB_TEST_CAMERA to enable the physical camera test");
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.show();
        auto page = window.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        auto toggle = page->findChild<QPushButton *>("toggleDetection");
        int count = 0;
        QString session;
        QImage last;
        qint64 id = -1, ms = -1;
        connect(page->camera, &CameraStream::frameReady, this,
                [&](const QImage &image, const QString &sid, qint64 seq, qint64 stamp) {
            QVERIFY(!sid.isEmpty());
            QVERIFY(seq > id && stamp > ms);
            QVERIFY(session.isEmpty() || sid == session);
            session = sid;
            last = image;
            id = seq;
            ms = stamp;
            ++count;
        });
        source->setCurrentIndex(source->findData(-2));
        QString previous;
        for (int run = 0; run < 2; ++run) {
            QTRY_VERIFY_WITH_TIMEOUT(count >= 30, 15000);
            QVERIFY(session != previous);
            previous = session;
            const auto size = page->video->size();
            QSize drawn = last.size().scaled(size, Qt::KeepAspectRatioByExpanding);
            QImage expected(size, QImage::Format_ARGB32);
            QPainter painter(&expected);
            if (window.state()->config.mirror) { painter.translate(size.width(),0); painter.scale(-1,1); }
            painter.drawImage(QRect(QPoint((size.width()-drawn.width())/2, (size.height()-drawn.height())/2), drawn), last);
            painter.end();
            const QImage actual = page->video->grab().toImage();
            for (int x : {1, 2, 3})
                QCOMPARE(actual.pixelColor(size.width()*x/4, size.height()/2),
                         expected.pixelColor(size.width()*x/4, size.height()/2));
            qInfo() << "P1 rendered" << count << "frames" << last.size() << session.left(8);
            QTest::mouseClick(toggle, Qt::LeftButton);
            int stopped = count;
            QTest::qWait(200);
            QCOMPARE(count, stopped);
            if (!run) {
                count = 0; id = ms = -1; session.clear();
                QTest::mouseClick(toggle, Qt::LeftButton);
            }
        }
        source->setCurrentIndex(0);
        QVERIFY(page->findChild<QPushButton *>("toggleRecording")->isVisible());
    }
    void retryCameraAndProcessPoseOnSameStream() {
        if (!qEnvironmentVariableIsSet("POSELAB_TEST_CAMERA"))
            QSKIP("Requires a physical camera");
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.show();
        w.navigate(PageId::Devices);
        auto page = w.findChild<RealtimePage *>();
        auto connectPC = w.findChild<QPushButton *>("liveConnectPC");
        auto disconnectPC = w.findChild<QPushButton *>("liveDisconnectDevice");
        const auto cameraDir = qgetenv("POSELAB_CAMERA_DIR");
        qputenv("POSELAB_CAMERA_DIR", dir.path().toUtf8());
        connectPC->click();
        qputenv("POSELAB_CAMERA_DIR", cameraDir);
        QVERIFY(!disconnectPC->isEnabled());
        QVERIFY(w.findChild<QLabel *>("liveDeviceStatus")->text().contains("camera_runner.py"));
        int count = 0, phase = 0;
        QString session, token;
        qint64 lastPoseMs = -1;
        bool sameSession = true;
        const float knees[] = {170, 140, 90, 140, 170};
        connect(page->camera, &CameraStream::frameReady, &w,
                [&](const QImage &, const QString &sid, qint64 id, qint64 ms) {
            if (session.isEmpty()) session = sid;
            sameSession &= session == sid;
            ++count;
            if (token.isEmpty() || phase >= 5 || (lastPoseMs >= 0 && ms - lastPoseMs < 180)) return;
            w.realtime()->onPoseReady(livePose(ms, knees[phase++], int(id)), token);
            lastPoseMs = ms;
        });
        connectPC->click();
        QTRY_VERIFY_WITH_TIMEOUT(count >= 3, 20000);
        w.navigate(PageId::Realtime);
        token = w.beginRealtimeInput("测试姿态 · 同一摄像头");
        const int before = count;
        QTRY_COMPARE_WITH_TIMEOUT(phase, 5, 5000);
        QCOMPARE(w.findChild<QProgressBar *>("realtimeKneeProgress")->value(), 170);
        QCOMPARE(w.findChild<QLabel *>("realtimeRepCount")->text(), QString("累计次数：1"));
        QTRY_VERIFY_WITH_TIMEOUT(count >= before + 12, 5000);
        QVERIFY(sameSession);
        QVERIFY(w.findChild<QPushButton *>("toggleRecording")->isEnabled());
        qInfo() << "P1 camera + injected poses:" << count << "frames, 1 rep in one capture session";
        disconnectPC->click();
        QVERIFY(w.realtime()->sessionId().isEmpty());
        w.realtime()->onPoseReady(livePose(lastPoseMs+200, 90), token);
        QVERIFY(!w.realtime()->pose().detected);
        QVERIFY(connectPC->isEnabled());
    }
    void realtimeStagesCountAndPageShareInput() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        const auto token = w.beginRealtimeInput("测试姿态输入");
        auto c = w.realtime();
        QSignalSpy reps(c, &RealtimeController::repCompleted);
        const float angles[] = {170, 140, 90, 140, 170};
        const motion::RealtimeHintCode codes[] = {motion::RealtimeHintCode::Ready,
            motion::RealtimeHintCode::Descending, motion::RealtimeHintCode::Bottom,
            motion::RealtimeHintCode::Rising, motion::RealtimeHintCode::RepCompleted};
        for (int i = 0; i < 5; ++i) {
            c->onPoseReady(livePose(5000 + i * 200, angles[i], i), token);
            QCOMPARE(c->result().code, codes[i]);
            QCOMPARE(c->pose().angle(core::JointAngle::LeftKnee), angles[i]);
            QCOMPARE(w.findChild<QLabel *>("realtimeHintText")->text(),
                     QString::fromStdString(c->result().message));
        }
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
        QCOMPARE(w.findChild<QLabel *>("realtimeRepCount")->text(), QString("累计次数：1"));
        QCOMPARE(reps.size(), 1);
        c->poll(); c->poll();
        QCOMPARE(reps.size(), 1);
        QVERIFY(!w.findChild<QPushButton *>("toggleRecording")->isEnabled());
        const auto sessions = w.state()->sessions.size();
        w.detection()->toggleRecording();
        QCOMPARE(w.state()->sessions.size(), sessions);
        QVERIFY(!w.state()->recording);
        snapshot(w, "realtime-completed");
    }
    void realtimeTwelveReps() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto token = w.beginRealtimeInput("12次合成动作");
        QSignalSpy reps(w.realtime(), &RealtimeController::repCompleted);
        const float angles[] = {170, 140, 90, 140, 170};
        for (int rep = 0; rep < 12; ++rep)
            for (int i = rep ? 1 : 0; i < 5; ++i)
                w.realtime()->onPoseReady(livePose(rep * 800 + i * 200, angles[i]), token);
        QCOMPARE(w.realtime()->result().completedReps, std::uint64_t(12));
        QCOMPARE(reps.size(), 12);
    }
    void realtimeTimeoutClearsHudAndIncompleteCycle() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto token = w.beginRealtimeInput("超时测试");
        auto c = w.realtime();
        c->onPoseReady(livePose(900000, 170), token);
        c->onPoseReady(livePose(900200, 90), token);
        QTRY_COMPARE_WITH_TIMEOUT(c->result().code, motion::RealtimeHintCode::DataLost, 900);
        QVERIFY(!c->pose().detected);
        QCOMPARE(c->pose().validAngles, quint32(0));
        QVERIFY(w.findChild<QLabel *>("realtimeHintText")->text().contains("中断"));
        snapshot(w, "realtime-timeout");
        c->onPoseReady(livePose(900400, 170), token);
        QCOMPARE(c->result().code, motion::RealtimeHintCode::Ready);
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        completeRep(c, token, 901000);
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
        QTRY_COMPARE_WITH_TIMEOUT(c->result().code, motion::RealtimeHintCode::DataLost, 900);
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
    }
    void realtimeInitialSilenceIsVisible() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.beginRealtimeInput("无帧输入");
        QTRY_COMPARE_WITH_TIMEOUT(w.realtime()->result().code, motion::RealtimeHintCode::DataLost, 900);
        QVERIFY(w.findChild<QLabel *>("realtimeHintText")->text().contains("未收到"));
    }
    void realtimeStopDisconnectAndOldGeneration() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto token = w.beginRealtimeInput("会话测试");
        auto c = w.realtime();
        QSignalSpy ended(c, &RealtimeController::sessionEnded);
        completeRep(c, token);
        c->submitPose(livePose(1000, 90), token); // Pending callback from old generation.
        w.detection()->stop();
        QVERIFY(!c->active());
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        QCOMPARE(ended.size(), 1);
        QCOMPARE(ended[0][1].toULongLong(), qulonglong(1));
        snapshot(w, "realtime-stopped");
        w.detection()->toggleDetection();
        auto restarted = c->sessionId();
        QVERIFY(!restarted.isEmpty() && restarted != token);
        c->onPoseReady(livePose(1100, 170), token);
        QApplication::processEvents();
        QVERIFY(!c->pose().detected);
        completeRep(c, restarted);
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
        w.endRealtimeInput(restarted);
        QVERIFY(!c->active());
        QVERIFY(c->sessionId().isEmpty());
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        QVERIFY(w.findChild<QLabel *>("realtimeHintText")->text().contains("断开"));
        snapshot(w, "realtime-disconnected");
        auto reconnected = w.beginRealtimeInput("重新绑定输入");
        w.endRealtimeInput(restarted);
        QVERIFY(c->active());
        QVERIFY(reconnected != restarted);
        c->onPoseReady(livePose(9000, 170), restarted);
        QVERIFY(!c->pose().detected);
        completeRep(c, reconnected);
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
    }
    void realtimeInvalidPoseAndDuplicateDoNotCount() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto token = w.beginRealtimeInput("有效性测试");
        auto c = w.realtime();
        c->onPoseReady(livePose(0, 170, 0), token);
        auto absent = livePose(200, 90, 1);
        absent.detected = false;
        c->onPoseReady(absent, token);
        QCOMPARE(c->result().code, motion::RealtimeHintCode::DataLost);
        QCOMPARE(c->pose().validAngles, quint32(0));
        c->onPoseReady(livePose(800, 170, 2), token);
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        c->onPoseReady(livePose(1000, 90, 3), token);
        c->onPoseReady(livePose(1000, 90, 3), token);
        QCOMPARE(c->result().code, motion::RealtimeHintCode::InvalidInput);
        QVERIFY(!c->pose().detected);
        c->onPoseReady(livePose(1400, 170, 4), token);
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        c->onPoseReady(livePose(1600, 0, 5), token);
        QCOMPARE(c->result().code, motion::RealtimeHintCode::Bottom); // Zero is valid.
        c->onPoseReady(livePose(1800, std::numeric_limits<float>::quiet_NaN(), 6), token);
        QCOMPARE(c->result().code, motion::RealtimeHintCode::DataLost);
        QVERIFY(!c->pose().hasAngle(core::JointAngle::LeftKnee));
    }
    void realtimeWorkerMailboxIsBoundedAndUpdatesGuiThread() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto token = w.beginRealtimeInput("工作线程输入");
        auto c = w.realtime();
        bool guiOnly = true;
        connect(c, &RealtimeController::changed, c, [&] {
            guiOnly = guiOnly && QThread::currentThread() == qApp->thread();
        }, Qt::DirectConnection);
        std::thread worker([=] {
            for (int i = 0; i < 10000; ++i)
                c->onPoseReady(livePose(i, 170, i), token);
        });
        worker.join();
        QCOMPARE(c->droppedFrames(), quint64(9999));
        QVERIFY(!c->pose().detected);
        QTRY_COMPARE(c->pose().timestampMs, qint64(9999));
        QVERIFY(guiOnly);
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
    }
    void realtimeQueuedStaleCompletionCannotCount() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        const auto token = w.beginRealtimeInput("过期帧测试");
        auto c = w.realtime();
        c->onPoseReady(livePose(0, 170), token);
        c->onPoseReady(livePose(200, 90), token);
        c->submitPose(livePose(800, 170), token);
        QThread::msleep(550); // Deliberately block delivery of the queued completion.
        QApplication::processEvents();
        QCOMPARE(c->result().code, motion::RealtimeHintCode::DataLost);
        QCOMPARE(c->result().completedReps, std::uint64_t(0));
        QVERIFY(!c->pose().detected);
    }
    void realtimeReplayRunsThroughPageAndRestarts() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        QString error;
        QVERIFY(w.startPoseReplay(":/fixtures/pose.json", error));
        auto token = w.realtime()->sessionId();
        QSignalSpy finished(w.replay(), &PoseReplay::finished);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 4000);
        QVERIFY(w.realtime()->pose().detected);
        QVERIFY(w.findChild<QLabel *>("realtimeSourceNote")->text().contains("回放"));
        w.detection()->stop();
        w.detection()->toggleDetection();
        QVERIFY(w.realtime()->sessionId() != token);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 4000);
        // Rebinding an external producer must not restart the old file source.
        w.beginRealtimeInput("外部输入");
        QVERIFY(!w.replay()->loaded());
        QVERIFY(!w.realtime()->pose().detected);
        QVERIFY(!w.startPoseReplay(dir.filePath("absent.json"), error));
        QVERIFY(!error.isEmpty());
    }
    void sixPagesAndNavigation() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.show();
        QCOMPARE(w.pages()->count(), 6);
        auto group = w.findChild<QButtonGroup *>();
        QVERIFY(group);
        for (int i = 0; i < 6; i++) {
            QTest::mouseClick(group->button(i), Qt::LeftButton);
            QCOMPARE(int(w.currentPage()), i);
            QVERIFY(group->button(i)->isChecked());
        }
    }
    void legacyAndCurrentSamples() {
        QVector<core::PoseResult> current, legacy;
        QString error;
        QVERIFY2(PoseSampleReader::readPoses(":/fixtures/pose.json", current, error),
                 qPrintable(error));
        QVERIFY2(PoseSampleReader::readPoses(":/fixtures/legacy.json", legacy, error),
                 qPrintable(error));
        QCOMPARE(current.size(), 3);
        QCOMPARE(legacy.size(), 3);
        for (int i = 0; i < 3; i++) {
            QCOMPARE(current[i].timestampMs, legacy[i].timestampMs);
            QCOMPARE(current[i].validAngles, legacy[i].validAngles);
            for (int j = 0; j < 12; j++)
                QVERIFY(qAbs(current[i].angles[j] - legacy[i].angles[j]) < .001f);
        }
        QVERIFY(current[0].hasAngle(core::JointAngle::Trunk));
        QCOMPARE(current[0].angle(core::JointAngle::Trunk), 0.f);
    }
    void angleValidityAndConflicts() {
        std::array<float, 12> angles{};
        QString error;
        QJsonObject zero{{"trunk", 0}};
        QVERIFY(PoseSampleReader::parseAngles(zero, core::angleBit(core::JointAngle::Trunk), angles,
                                              error));
        QJsonObject missing{{"trunk", QJsonValue::Null}};
        QVERIFY(!PoseSampleReader::parseAngles(missing, core::angleBit(core::JointAngle::Trunk),
                                               angles, error));
        QVERIFY(PoseSampleReader::parseAngles(missing, 0, angles, error));
        QJsonObject conflict{{"leftKnee", 90}, {"左膝", 100}};
        QVERIFY(!PoseSampleReader::parseAngles(conflict, 1, angles, error));
        QVERIFY(!PoseSampleReader::parseAngles({}, 1u << 20, angles, error));
    }
    void malformedSeriesPreservesOutput() {
        QTemporaryDir dir;
        QString path = dir.filePath("invalid.jsonl");
        QFile f(path);
        QVERIFY(f.open(QFile::WriteOnly));
        f.write("{\"t\":0,\"validMask\":0,\"deg\":{}}\n{\"t\":0,\"validMask\":0,\"deg\":{}}\n");
        f.close();
        QVector<core::AngleSample> out(1);
        out[0].t = 99;
        QString error;
        QVERIFY(!PoseSampleReader::readSeries(path, out, error));
        QCOMPARE(out[0].t, 99);
        QVERIFY(!error.isEmpty());
    }
    void m0AdaptationIsExplicitlySimulated() {
        QVector<core::AngleSample> samples;
        QString error;
        QVERIFY(PoseSampleReader::readSeries(":/fixtures/series.jsonl", samples, error));
        QCOMPARE(samples.size(), 382);
        QCOMPARE(samples.last().t, 12573);
        AnalysisM0Adapter a;
        auto result = a.analyze(samples);
        QVERIFY(result.valid);
        QVERIFY(result.simulated);
        QCOMPARE(result.scorePercent, 80.);
        QCOMPARE(result.symmetryPercent, 95.);
        QVERIFY(!a.analyze({}).valid);
    }
    void draftDoesNotApplyUntilSaveAndPersists() {
        QTemporaryDir dir;
        {
            MainWindow w(dir.path());
            w.show();
            w.navigate(PageId::DetectionConfig);
            auto slider = w.findChild<QSlider *>("confidenceSlider");
            QVERIFY(slider);
            slider->setValue(73);
            QVERIFY(qAbs(w.state()->config.confidence - .5f) < .001f);
            QTest::mouseClick(w.findChild<QPushButton *>("savePoseConfig"), Qt::LeftButton);
            QVERIFY(qAbs(w.state()->config.confidence - .73f) < .001f);
            QVERIFY(QFile::exists(w.settings()->configFile()));
            w.navigate(PageId::Settings);
            auto fps = w.findChild<QComboBox *>("captureFps");
            fps->setCurrentIndex(fps->findData(60));
            QCOMPARE(w.state()->config.fps, 60);
            QVERIFY(qAbs(w.state()->config.confidence - .73f) < .001f);
        }
        MainWindow restarted(dir.path());
        QCOMPARE(restarted.state()->config.fps, 60);
        QVERIFY(qAbs(restarted.state()->config.confidence - .73f) < .001f);
    }
    void failedSavePreservesEffectiveAndDiskConfig() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto cfg = w.state()->config;
        cfg.confidence = .61f;
        QVERIFY(w.settings()->apply(cfg));
        w.settings()->setFailSave(true);
        cfg.confidence = .82f;
        QVERIFY(!w.settings()->apply(cfg));
        w.navigate(PageId::DetectionConfig);
        snapshot(w, "config-error");
        QVERIFY(qAbs(w.state()->config.confidence - .61f) < .001f);
        MainWindow restarted(dir.path());
        QVERIFY(qAbs(restarted.state()->config.confidence - .61f) < .001f);
    }
    void corruptConfigDoesNotGetOverwrittenOnStartup() {
        QTemporaryDir dir;
        QFile file(dir.filePath("ui-config.json"));
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("{broken");
        file.close();
        MainWindow w(dir.path());
        QVERIFY(!w.settings()->error().isEmpty());
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{broken"));
    }
    void deviceAsyncFailureRetryAndSharedState() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.setScenario("connection-error");
        QVERIFY(!w.state()->connected);
        w.devices()->connectDevice("xiaomi");
        QVERIFY(w.devices()->busy());
        w.navigate(PageId::Devices);
        snapshot(w, "connection-loading");
        QTRY_VERIFY_WITH_TIMEOUT(!w.devices()->busy(), 1500);
        QVERIFY(!w.state()->connected);
        QVERIFY(w.lastMessage().contains("失败"));
        snapshot(w, "connection-error");
        w.devices()->setFailConnection(false);
        w.devices()->connectDevice("xiaomi");
        QTRY_VERIFY_WITH_TIMEOUT(w.state()->connected, 1500);
        QCOMPARE(w.state()->deviceName, QString("Xiaomi 14 Ultra"));
        w.detection()->toggleDetection();
        QVERIFY(w.state()->detecting);
    }
    void disconnectCancelsPendingConnection() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.devices()->disconnectDevice();
        w.devices()->connectDevice("xiaomi");
        w.devices()->disconnectDevice();
        QTest::qWait(550);
        QVERIFY(!w.state()->connected);
        QVERIFY(!w.devices()->busy());
    }
    void recordingFailureAndDisconnectFinalization() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        int initial = w.state()->sessions.size();
        w.setScenario("recording-error");
        w.detection()->toggleRecording();
        QVERIFY(!w.state()->recording);
        snapshot(w, "recording-error");
        QCOMPARE(w.state()->sessions.size(), initial);
        w.detection()->setFailRecording(false);
        w.detection()->toggleRecording();
        QVERIFY(w.state()->recording);
        QTest::qWait(50);
        w.devices()->disconnectDevice();
        QVERIFY(!w.state()->recording);
        QVERIFY(!w.state()->detecting);
        QCOMPARE(w.state()->sessions.size(), initial + 1);
        QVERIFY(QFile::exists(dir.filePath("demo-sessions.json")));
        MainWindow restarted(dir.path());
        QCOMPARE(restarted.state()->sessions.size(), initial + 1);
    }
    void playbackSeekPauseRateAndSessionReset() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.navigate(PageId::Playback);
        auto c = w.sessions();
        c->seek(5000);
        auto chart = w.findChild<ChartView *>("playbackChart");
        QVERIFY(chart);
        QCOMPARE(chart->position(), 5000);
        c->setRate(2);
        c->togglePlayback();
        QTest::qWait(120);
        QVERIFY(c->position() > 5100);
        c->togglePlayback();
        qint64 paused = c->position();
        QTest::qWait(80);
        QCOMPARE(c->position(), paused);
        c->seek(999999);
        QCOMPARE(c->position(), c->current()->durationMs);
        c->select("sample-041");
        QCOMPARE(c->position(), 0);
        QVERIFY(!c->playing());
        QCOMPARE(chart->position(), 0);
    }
    void actualSampleExportsAndFailure() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto c = w.sessions();
        QString csv = dir.filePath("sample.csv"), html = dir.filePath("sample.html");
        QVERIFY(c->exportSample(csv, true));
        QVERIFY(c->exportSample(html, false));
        QFile f(csv);
        QVERIFY(f.open(QFile::ReadOnly));
        auto bytes = f.readAll();
        QVERIFY(bytes.contains("time_ms,left_knee_deg"));
        QVERIFY(bytes.contains("synthetic"));
        QCOMPARE(bytes.count('\n'), 383);
        QFile h(html);
        QVERIFY(h.open(QFile::ReadOnly));
        QVERIFY(QString::fromUtf8(h.readAll()).contains("M0 固定 Mock"));
        c->setFailExport(true);
        QString absent = dir.filePath("absent.csv");
        QVERIFY(!c->exportSample(absent, true));
        w.navigate(PageId::Analysis);
        snapshot(w, "export-error");
        QVERIFY(!QFile::exists(absent));
        c->setFailExport(false);
        QVERIFY(!c->exportSample(dir.filePath("missing/path.csv"), true));
    }
    void emptyStateCanRecoverAndCreateSample() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.setScenario("empty");
        QVERIFY(w.state()->sessions.isEmpty());
        w.navigate(PageId::Playback);
        snapshot(w, "empty-playback");
        w.navigate(PageId::Analysis);
        snapshot(w, "empty-analysis");
        QVERIFY(!w.findChild<QPushButton *>("exportCsv")->isEnabled());
        for (int i = 0; i < 6; i++)
            w.navigate(static_cast<PageId>(i));
        w.sessions()->addRecorded(3000);
        QCOMPARE(w.state()->sessions.size(), 1);
        w.sessions()->select(w.state()->sessions.first().id);
        QVERIFY(w.sessions()->current());
    }
    void handoffSampleAndKeypointSelectionReachRealtime() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto source = w.findChild<QComboBox *>("poseSampleSource");
        QVERIFY(source);
        QCOMPARE(source->count(), 7);
        source->setCurrentIndex(1);
        bool zeroFound = false;
        for (auto l : w.pages()->widget(0)->findChildren<QLabel *>())
            if (l->text() == "0.0°")
                zeroFound = true;
        QVERIFY(zeroFound);
        auto config = w.state()->config;
        config.enabledPoints.removeAll("左膝");
        QVERIFY(w.settings()->apply(config));
        bool missingFound = false;
        for (auto l : w.pages()->widget(0)->findChildren<QLabel *>())
            if (l->text() == "—")
                missingFound = true;
        QVERIFY(missingFound);
    }
    void keyboardAndMinimumWindow() {
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.show();
        auto toggle = w.findChild<ToggleField *>("showSkeleton");
        QVERIFY(toggle);
        bool before = toggle->isChecked();
        toggle->setFocus();
        QTest::keyClick(toggle, Qt::Key_Space);
        QCOMPARE(toggle->isChecked(), !before);
        QCOMPARE(w.state()->showSkeleton, !before);
        w.navigate(PageId::DetectionConfig);
        auto slider = w.findChild<QSlider *>("confidenceSlider");
        int value = slider->value();
        slider->setFocus();
        QTest::keyClick(slider, Qt::Key_Right);
        QCOMPARE(slider->value(), value + 1);
        w.resize(1100, 740);
        for (int i = 0; i < 6; i++) {
            w.navigate(static_cast<PageId>(i));
            QApplication::processEvents();
            QVERIFY(w.pages()->currentWidget()->width() <= 875);
        }
    }
    void videoMirrorUsesSameImageTransform() {
        VideoView video;
        video.resize(915, 795);
        auto p = video.mapPoint({.2, .5});
        video.setMirror(true);
        auto mirrored = video.mapPoint({.2, .5});
        QVERIFY(qAbs(p.x() + mirrored.x() - 915) < .001);
        QCOMPARE(p.y(), mirrored.y());
        video.setCover(false);
        auto r = video.imageRect();
        QVERIFY(r.left() >= -.001 && r.top() >= -.001 && r.right() <= 915.001 &&
                r.bottom() <= 795.001);
    }
};
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    ui::applyTheme(app);
    UiTests test;
    return QTest::qExec(&test, argc, argv);
}
#include "ui_tests.moc"
