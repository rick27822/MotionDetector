#include "mainwindow.h"
#include "modules/ui/adapters/OfflineAnalysisAdapter.h"
#include "modules/ui/adapters/PoseSampleReader.h"
#include "CameraRuntime.h"
#include "modules/ui/controllers/PosePipeline.h"
#include "modules/pose/PoseWorker.h"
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
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QtTest>
#include <thread>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QTableWidget>
#include <QTextEdit>
#include <QTextBrowser>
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
    static void snapshot(MainWindow &w, const QString &name, QSize size = {1440, 900}) {
        QString dir = qEnvironmentVariable("POSELAB_EVIDENCE_DIR");
        if (dir.isEmpty())
            return;
        QDir().mkpath(dir);
        w.resize(size);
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
    static bool isPrimarySeriesPixel(QRgb pixel) {
        return qAbs(qRed(pixel) - Cyan.red()) < 28 &&
               qAbs(qGreen(pixel) - Cyan.green()) < 28 &&
               qAbs(qBlue(pixel) - Cyan.blue()) < 28;
    }
  private slots:
    void lungeCountsWithSelectedFrontLeg_data() {
        QTest::addColumn<bool>("rightLead");
        QTest::newRow("left-front") << false;
        QTest::newRow("right-front") << true;
    }
    void lungeCountsWithSelectedFrontLeg() {
        QFETCH(bool, rightLead);
        QTemporaryDir directory;
        MainWindow window(directory.path());
        const auto exercise = window.findChild<QComboBox *>("liveExercise");
        QVERIFY(exercise);
        exercise->setCurrentIndex(exercise->findData(rightLead ? "lunge-right" : "lunge-left"));
        const auto token = window.beginRealtimeInput("弓步蹲合成数据");
        QVERIFY(!exercise->isEnabled());
        const auto front = rightLead ? core::JointAngle::RightKnee : core::JointAngle::LeftKnee;
        const auto rear = rightLead ? core::JointAngle::LeftKnee : core::JointAngle::RightKnee;
        const auto sample = [&](qint64 time, float frontDeg, float rearDeg) {
            core::PoseResult pose;
            pose.detected = true;
            pose.timestampMs = time;
            pose.frameId = int(time / 200);
            pose.setAngle(front, frontDeg);
            if (rearDeg >= 0) pose.setAngle(rear, rearDeg);
            window.realtime()->onPoseReady(pose, token);
        };
        sample(0, 165, 155);
        sample(200, 90, 155);
        sample(400, 125, 145);
        sample(600, 165, 155);
        QCOMPARE(window.realtime()->result().completedReps, quint64(0));
        sample(800, 95, 120);
        sample(1000, 125, -1);
        sample(1200, 165, 155);
        QCOMPARE(window.realtime()->result().completedReps, quint64(0));
        sample(1400, 92, 132);
        sample(1600, 130, 140);
        sample(1800, 165, 150);
        QCOMPARE(window.realtime()->result().completedReps, quint64(1));
    }
    void pushUpCountsElbowCyclesAndInterruptsInvalidFrames() {
        QTemporaryDir directory;
        MainWindow window(directory.path());
        const auto exercise = window.findChild<QComboBox *>("liveExercise");
        QVERIFY(exercise);
        exercise->setCurrentIndex(exercise->findData("push-up"));
        QVERIFY(window.state()->exercise == motion::Exercise::PushUp);
        const auto token = window.beginRealtimeInput("俯卧撑测试");
        QVERIFY(!exercise->isEnabled());
        const auto pushUpFrame = [&](qint64 t, float elbow, float trunk) {
            auto pose = livePose(t, 175);
            pose.setAngle(core::JointAngle::Trunk, trunk);
            if (elbow >= 0) pose.setAngle(core::JointAngle::LeftElbow, elbow);
            window.realtime()->onPoseReady(pose, token);
        };
        pushUpFrame(0, 165, 80);
        pushUpFrame(200, 90, 80);
        pushUpFrame(400, -1, 80);
        pushUpFrame(600, 165, 80);
        QCOMPARE(window.realtime()->result().completedReps, quint64(0));
        pushUpFrame(800, 90, 80);
        pushUpFrame(1000, 130, 80);
        pushUpFrame(1200, 165, 80);
        QCOMPARE(window.realtime()->result().completedReps, quint64(1));
        pushUpFrame(1400, 90, 0);
        pushUpFrame(1600, 130, 0);
        pushUpFrame(1800, 165, 0);
        QCOMPARE(window.realtime()->result().completedReps, quint64(1));
        window.endRealtimeInput(token);
        QVERIFY(exercise->isEnabled());
        exercise->setCurrentIndex(exercise->findData("squat"));
        completeRep(window.realtime(), window.beginRealtimeInput("深蹲测试"));
        QCOMPARE(window.realtime()->result().completedReps, quint64(1));
    }
    void posePipelineExplicitBackendAndNoFallback() {
        PosePipeline pipeline;
        QTemporaryDir dir;
        UiConfig config;
        pipeline.start(config,dir.filePath("missing.onnx"),false);
        QTRY_VERIFY_WITH_TIMEOUT(pipeline.status().startsWith("模型加载失败"),5000);
        QVERIFY(!pipeline.ready());
        QVERIFY(pipeline.backendName().isEmpty());
        QSignalSpy poses(&pipeline,&PosePipeline::resultReady);
        cv::Mat pixels(720,1280,CV_8UC3);
        pipeline.submit(pixels,"capture",1,0);
        QTest::qWait(30);
        QCOMPARE(poses.size(),0);
        const auto previous = qgetenv("MOCAP_ORT_LIBRARY");
        qputenv("MOCAP_ORT_LIBRARY",dir.filePath("missing.dylib").toUtf8());
        QFile model(dir.filePath("model.onnx"));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.write("missing runtime test");
        model.close();
        pipeline.start(config,model.fileName(),false);
        QTRY_VERIFY_WITH_TIMEOUT(pipeline.status().contains("指定的 ONNX Runtime"),5000);
        if (previous.isNull()) qunsetenv("MOCAP_ORT_LIBRARY"); else qputenv("MOCAP_ORT_LIBRARY",previous);
        QVERIFY(!pipeline.ready());
        pipeline.start(config,{},true);
        QTRY_VERIFY_WITH_TIMEOUT(pipeline.ready(),5000);
        QCOMPARE(pipeline.backendName(),QString("synthetic"));
        QVERIFY(pipeline.status().contains("不识别人像"));
    }
    void posePipelineLatestFrameSourceIdentityAndStop() {
        PosePipeline pipeline;
        UiConfig config;
        pipeline.start(config,{},true);
        QTRY_VERIFY_WITH_TIMEOUT(pipeline.ready(),5000);
        QVector<core::PoseResult> received;
        QStringList sources;
        connect(&pipeline,&PosePipeline::resultReady,this,
                [&](const core::PoseResult &p,const QImage &image,const QString &session) {
            received.append(p); sources.append(session);
            QCOMPARE(image.size(),QSize(1280,720));
            QCOMPARE(QThread::currentThread(),qApp->thread());
        });
        cv::Mat pixels(720,1280,CV_8UC3);
        for (int i=0;i<1000;++i) pipeline.submit(pixels,"first",i,200+i);
        QCOMPARE(pipeline.droppedFrames(),quint64(998));
        QTRY_VERIFY_WITH_TIMEOUT(received.size()>=2,5000);
        QCOMPARE(received.last().frameId,999);
        QCOMPARE(received.last().timestampMs,qint64(1199));
        QVERIFY(received.last().hasAngle(core::JointAngle::LeftKnee));
        pipeline.submit(pixels,"first",1000,1400);
        pipeline.submit(pixels,"second",3,20);
        const auto before = received.size();
        QTRY_VERIFY_WITH_TIMEOUT(received.size()>before,5000);
        QCOMPARE(sources.last(),QString("second"));
        QCOMPARE(received.last().frameId,3);
        QCOMPARE(received.last().timestampMs,qint64(20));
        pipeline.submit(pixels,"second",4,40);
        pipeline.stop();
        const auto stopped = received.size();
        QTest::qWait(80);
        QCOMPARE(received.size(),stopped);
        QVERIFY(!pipeline.ready());
    }
    void poseWorkerDropoutsInterruptRealtimeRepetitions() {
        pose::PoseWorker worker;
        auto config=core::PoseConfig::defaults();
        config.confidenceThreshold=.5f;
        config.smoothingAlpha=1.f;
        config.interpolateMissing=false;
        config.useGpu=false;
        QString error;
        QVERIFY(worker.configureBackend(config,{},true,error));
        AppState state;
        RealtimeController realtime(&state);
        realtime.beginInput("合成姿态12次联调");
        const auto token=realtime.sessionId();
        auto image=std::make_shared<const core::Mat>(1280,720);
        int missing=0;
        for (qint64 t=0;t<=12*4200;t+=200) {
            auto result=worker.estimateFrame(image,t);
            realtime.onPoseReady(result,token);
            if (!result.hasAngle(core::JointAngle::LeftKnee)) ++missing;
        }
        // This source intentionally drops joints every 8s; interrupted movements
        // must not be counted as all twelve geometric squat cycles.
        QVERIFY(missing>0);
        QVERIFY(realtime.result().completedReps>0);
        QVERIFY(realtime.result().completedReps<12);
        qInfo()<<"Synthetic 12 geometric cycles with intentional dropout:"<<realtime.result().completedReps
               <<"completed reps; missing left-knee samples:"<<missing;
    }
    void posePipelineDropsExpiredInferenceAndKeepsOtherJoints() {
        PosePipeline pipeline;
        pipeline.start(UiConfig{}, {},true);
        QTRY_VERIFY_WITH_TIMEOUT(pipeline.ready(),5000);
        QSignalSpy poses(&pipeline,&PosePipeline::resultReady);
        cv::Mat pixels(720,1280,CV_8UC3);
        pipeline.submit(pixels,"capture",12,1000);
        QThread::msleep(550);
        QTRY_COMPARE_WITH_TIMEOUT(poses.size(),1,5000);
        const auto expired=qvariant_cast<core::PoseResult>(poses.first()[0]);
        QVERIFY(!expired.detected);
        QCOMPARE(expired.validAngles,quint32(0));
        AppState state;
        RealtimeController live(&state);
        live.beginInput("部分关节有效");
        auto partial=livePose(0,170);
        partial.validAngles=core::angleBit(core::JointAngle::Trunk);
        live.onPoseReady(partial,live.sessionId());
        QCOMPARE(live.result().code,motion::RealtimeHintCode::DataLost);
        QVERIFY(live.pose().hasAngle(core::JointAngle::Trunk));
        QVERIFY(live.pose().detected);
        QTest::qWait(70);
        QVERIFY(live.pose().hasAngle(core::JointAngle::Trunk));
    }
    void liveSyntheticPoseReachesHudRecordingAndReplay() {
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR")) QSKIP("Requires camera runtime");
        QTemporaryDir dir;
        MainWindow w(dir.path());
        w.show();
        auto page = w.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        source->setCurrentIndex(source->findData(-4));
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state,camera::ConnectionState::Streaming,10000);
        auto config = w.state()->config;
        config.resolution="1280 × 720";
        QVERIFY(w.settings()->apply(config));
        w.navigate(PageId::DetectionConfig);
        w.findChild<QPushButton *>("startSyntheticPose")->click();
        QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->ready(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected,5000);
        QVERIFY(w.realtime()->pose().hasAngle(core::JointAngle::LeftKnee));
        QCOMPARE(w.realtime()->pose().modelName,QString("synthetic"));
        QVERIFY(w.findChild<QLabel *>("realtimeRepCount")->text().contains("累计次数"));
        const auto token=w.realtime()->sessionId();
        w.navigate(PageId::Realtime);
        QJsonObject recording;
        connect(page->camera,&CameraStream::recordingChanged,this,[&](const QJsonObject &e) {recording=e;});
        QVERIFY(page->camera->startRecording(dir.path()));
        QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(),QString("started"),5000);
        QTest::qWait(800);
        snapshot(w,"live-synthetic-pose");
        page->camera->stopRecording();
        QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(),QString("finished"),10000);
        QVERIFY(recording["framesWithAngles"].toInt()>0);
        auto playback = w.findChild<PlaybackPage *>();
        auto player=playback->findChild<RecordingPlayer *>();
        QSignalSpy decoded(player,&RecordingPlayer::frameReady);
        playback->openRecording(recording["path"].toString());
        QTRY_VERIFY_WITH_TIMEOUT(!decoded.isEmpty(),10000);
        page->disconnectCamera();
        QVERIFY(w.realtime()->sessionId().isEmpty());
        QVERIFY(!w.realtime()->pose().detected);
        page->findChild<QPushButton *>("toggleDetection")->click();
        QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected,10000);
        QVERIFY(w.realtime()->sessionId()!=token);
        w.navigate(PageId::DetectionConfig);
        auto changed=w.state()->config;
        changed.enabledPoints.removeAll("左膝");
        QVERIFY(w.settings()->apply(changed));
        QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->ready(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected,5000);
        QVERIFY(!w.realtime()->pose().hasAngle(core::JointAngle::LeftKnee));
        snapshot(w,"pose-config-applied");
        w.findChild<QPushButton *>("stopPosePipeline")->click();
        QVERIFY(!w.posePipeline()->ready());
        QVERIFY(w.realtime()->sessionId().isEmpty());
        QString error;
        QVERIFY(w.startPoseReplay(":/fixtures/pose.json",error));
        QVERIFY(w.replay()->loaded());
    }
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
        QVERIFY(!page->findChild<QPushButton *>("toggleRecording")->isEnabled());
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
        auto start = page->findChild<QPushButton *>("toggleDetection");
        QJsonObject result;
        connect(page->camera, &CameraStream::recordingChanged, this,
                [&](const QJsonObject &event){ result = event; });
        source->setCurrentIndex(source->findData(-4));
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
        QVERIFY(!record->isEnabled());
        QVERIFY(result.isEmpty());
        start->click();
        QVERIFY(record->isEnabled());
        const bool nativeDialogsDisabled = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([nativeDialogsDisabled] {
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        });
        QTimer::singleShot(0, page, [&] {
            auto picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(picker);
            picker->reject();
        });
        QTest::mouseClick(record, Qt::LeftButton);
        QVERIFY(!record->isChecked());
        QTimer::singleShot(0, page, [&] {
            auto picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(picker);
            QFileInfo chosen(dir.path());
            picker->setDirectory(chosen.absolutePath());
            picker->selectFile(chosen.fileName());
            picker->QDialog::accept();
        });
        QTest::mouseClick(record, Qt::LeftButton);
        QVERIFY(record->isChecked());
        QVERIFY(result.isEmpty());
        start->click();
        QTRY_COMPARE_WITH_TIMEOUT(result["state"].toString(), QString("started"), 10000);
        QVERIFY(!page->camera->startRecording(dir.path()));
        const QString token = window.beginRealtimeInput("录像角度联测");
        connect(page->camera,&CameraStream::frameReady,&window,
                [&](const QImage &, const QString &, qint64 id,qint64 ms) {
            window.realtime()->onPoseReady(livePose(ms,92.5f,int(id)),token);
        });
        QTest::qWait(1200);
        snapshot(window,"camera-recording");
        QTest::mouseClick(start, Qt::LeftButton);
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
        page->findChild<QCheckBox *>("captureOnnx")->setChecked(false);
        page->findChild<QPushButton *>("toggleDetection")->click();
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
        page->findChild<QCheckBox *>("captureOnnx")->setChecked(false);
        toggle->click();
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
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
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
        QCOMPARE(c->result().completedReps, std::uint64_t(1));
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
    void finishedInputKeepsCompletedCountUntilNextInput() {
        QTemporaryDir dir; MainWindow w(dir.path());
        const auto token=w.beginRealtimeInput("本地视频测试");
        completeRep(w.realtime(),token);
        QCOMPARE(w.realtime()->result().completedReps,std::uint64_t(1));
        w.endRealtimeInput(token);
        QVERIFY(!w.realtime()->active());
        QVERIFY(!w.realtime()->pose().detected);
        QCOMPARE(w.realtime()->result().completedReps,std::uint64_t(1));
        QCOMPARE(w.findChild<QLabel *>("realtimeRepCount")->text(),QString("累计次数：1"));
        w.beginRealtimeInput("下一个视频");
        QCOMPARE(w.realtime()->result().completedReps,std::uint64_t(0));
    }
    void chartDrawsIsolatedAngleObservation() {
        ChartView chart; chart.resize(500,240); chart.show();
        core::AngleSample missing,observed;
        observed.t=200; observed.valid=core::angleBit(core::JointAngle::LeftKnee);
        observed.deg[0]=90;
        chart.setSamples({missing,observed});
        const auto picture=chart.grab().toImage().convertToFormat(QImage::Format_RGB32);
        int cyanPixels=0;
        for(int y=0;y<picture.height();++y) for(int x=0;x<picture.width();++x) {
            if (isPrimarySeriesPixel(picture.pixel(x, y))) ++cyanPixels;
        }
        QVERIFY2(cyanPixels>3,"A single measured angle must render as a visible point");
    }
    void chartSkipsUnprocessedFramesButBreaksAtMissingDetection() {
        ChartView chart; chart.resize(500,240); chart.show();
        QVector<core::AngleSample> samples(5);
        for(int i=0;i<samples.size();++i) samples[i].t=i*100;
        for(int i:{1,3}) {
            samples[i].valid=core::angleBit(core::JointAngle::LeftKnee);
            samples[i].deg[0]=90;
        }
        auto connected=[&] {
            const auto picture=chart.grab().toImage();
            const int midpoint = picture.width() / 2;
            for (int y = 0; y < picture.height(); ++y)
                if (isPrimarySeriesPixel(picture.pixel(midpoint, y))) return true;
            return false;
        };
        chart.setSamples(samples,{false,true,false,true,false});
        QVERIFY(connected());
        chart.setSamples(samples,{false,true,true,true,false});
        QVERIFY(!connected());
        samples[3].t=900; samples[4].t=1000;
        chart.setSamples(samples,{false,true,false,true,false});
        QVERIFY(!connected());
    }
    void scoringDialogValidatesParametersAndScoresSelectedSample() {
        QTemporaryDir dir;MainWindow w(dir.path());w.show();w.navigate(PageId::Analysis);
        bool visited=false,rejectedInvalid=false;
        QTimer::singleShot(100,[&] {
            auto dialog=w.findChild<QDialog *>("scoringSettingsDialog");
            if(!dialog)return;
            visited=true;
            auto view=dialog->findChild<QComboBox *>("scoringView");
            auto bad=dialog->findChild<QDoubleSpinBox *>("score_symmetryBad");
            auto buttons=dialog->findChild<QDialogButtonBox *>();
            view->setCurrentIndex(view->findData("side"));bad->setValue(5);
            buttons->button(QDialogButtonBox::Ok)->click();
            rejectedInvalid=dialog->isVisible() && !dialog->findChild<QLabel *>("scoringRuleError")->text().isEmpty();
            bad->setValue(30);buttons->button(QDialogButtonBox::Ok)->click();
        });
        w.findChild<QPushButton *>("configureActionScoring")->click();
        QVERIFY(visited);QVERIFY(rejectedInvalid);
        QCOMPARE(w.sessions()->scoringRule()["view"].toString(),QString("side"));
        QVERIFY(!w.sessions()->analysis().scoring.isEmpty());
        QVERIFY(w.findChild<QTableWidget *>("cycleScores")->rowCount()>0);
    }
    void chartDoesNotFillBetweenAngleSamples() {
        ChartView chart;chart.resize(500,240);chart.setSecondChannel(core::JointAngle::Trunk);chart.show();
        QVector<core::AngleSample> samples(3);
        for(int i=0;i<3;++i) {samples[i].t=i*200;samples[i].deg[0]=170;samples[i].deg[4]=i==1?90:0;
            samples[i].valid=core::angleBit(core::JointAngle::LeftKnee)|core::angleBit(core::JointAngle::Trunk);}
        chart.setSamples(samples);
        const auto image=chart.grab().toImage();
        const auto inside=image.pixelColor(262,170);
        QVERIFY2(!(inside.red()<80 && inside.green()>140 && inside.blue()>150),"A curve must not inherit the point brush and fill its polygon");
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
    void offlineAnalysisComputesMetricsWithoutFabricatingScores() {
        QVector<core::AngleSample> samples;
        QString error;
        QVERIFY(PoseSampleReader::readSeries(":/fixtures/series.jsonl", samples, error));
        QCOMPARE(samples.size(), 382);
        QCOMPARE(samples.last().t, 12573);
        OfflineAnalysisAdapter a;
        auto result = a.analyze(samples);
        QVERIFY(result.valid);
        QVERIFY(!result.simulated);
        QVERIFY(!result.scoreAvailable);
        QCOMPARE(result.grade,QString("未评分"));
        QVERIFY(!result.ruleVersion.isEmpty());
        QVERIFY(!a.analyze({}).valid);
        samples.clear();
        const float knees[]={170,140,90,140,170};
        for (int i=0;i<5;++i) {
            core::AngleSample sample;
            sample.t=i*200;
            sample.deg[0]=sample.deg[1]=knees[i];
            sample.valid=core::angleBit(core::JointAngle::LeftKnee)|
                         core::angleBit(core::JointAngle::RightKnee)|core::angleBit(core::JointAngle::Trunk);
            samples.append(sample);
        }
        result=a.analyze(samples);
        QCOMPARE(result.maximum,170.);
        QCOMPARE(result.rom,80.);
        QCOMPARE(result.peakSpeed,250.);
        QVERIFY(result.speedAvailable);
        QVERIFY(result.symmetryAvailable);
        QCOMPARE(result.symmetryPercent,100.);
        QCOMPARE(result.repetitions,quint64(1));
        QVERIFY(!result.scoreAvailable);
        result=a.analyze({samples.first()});
        QVERIFY(result.valid);
        QVERIFY(!result.speedAvailable);
        QVERIFY(!result.symmetryAvailable);
        samples[1].t=0;
        QVERIFY(!a.analyze(samples).valid);
    }
    void externalAngleImportPreservesProvenanceAndFailureState() {
        QTemporaryDir dir;
        QFile file(dir.filePath("angles.jsonl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        const float knees[]={170,140,90,140,170};
        for (int i=0;i<5;++i)
            file.write(QJsonDocument(QJsonObject{{"t",i*200},{"validMask",3},
                {"deg",QJsonObject{{"leftKnee",knees[i]},{"rightKnee",knees[i]}}}})
                    .toJson(QJsonDocument::Compact)+'\n');
        file.close();
        MainWindow w(dir.path());
        w.show();
        auto sessions=w.sessions();
        const int initial=w.state()->sessions.size();
        QVERIFY(sessions->importAngles(file.fileName()));
        QCOMPARE(w.state()->sessions.size(),initial+1);
        QVERIFY(!sessions->current()->synthetic);
        QCOMPARE(sessions->analysis().repetitions,quint64(1));
        QCOMPARE(sessions->analysis().rom,80.);
        w.navigate(PageId::Analysis);
        QCOMPARE(w.findChild<QLabel *>("analysisMetric0")->text(),QString("170°"));
        QVERIFY(w.findChild<QLabel *>("analysisScoreNote")->text().contains("尚未计算"));
        QVERIFY(!sessions->analysis().scoreAvailable);
        snapshot(w,"offline-external-analysis");
        const auto imported=w.state()->sessionId;
        QVERIFY(!sessions->importAngles(dir.filePath("missing.jsonl")));
        QCOMPARE(w.state()->sessionId,imported);
        QCOMPARE(w.state()->sessions.size(),initial+1);
        const auto csv=dir.filePath("external.csv"),html=dir.filePath("external.html");
        QVERIFY(sessions->exportSample(csv,true));
        QVERIFY(sessions->exportSample(html,false));
        QFile data(csv);
        QVERIFY(data.open(QIODevice::ReadOnly));
        const auto contents=data.readAll();
        QVERIFY(contents.contains("external-unverified"));
        QVERIFY(!contents.contains("synthetic"));
        QFile report(html);
        QVERIFY(report.open(QIODevice::ReadOnly));
        const auto text=QString::fromUtf8(report.readAll());
        QVERIFY(text.contains("来源未核验"));
        QVERIFY(text.contains("未评分"));
        MainWindow restarted(dir.path());
        QCOMPARE(restarted.state()->sessions.size(),initial);
        w.navigate(PageId::Playback);
        snapshot(w,"offline-external-timeline");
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
    void storagePathFitsSettingsCardAtMinimumWindowSize() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("录像与训练记录/" + QString(72, 'a') + "/导出报告");
        {
            AppState state;
            SettingsController settings(&state, dir.path());
            auto config = state.config;
            config.storagePath = path;
            QVERIFY(settings.apply(config));
        }

        MainWindow window(dir.path());
        window.resize(window.minimumSize());
        window.show();
        window.navigate(PageId::Settings);
        QApplication::processEvents();

        const auto displayed = window.findChild<QTextEdit *>("currentStorageDirectory");
        const auto change = window.findChild<QPushButton *>("storageDirectory");
        QVERIFY(displayed && displayed->isVisible());
        QVERIFY(change && change->isVisible());
        QCOMPARE(displayed->toPlainText(), QDir::toNativeSeparators(path));
        const auto textSize = displayed->document()->size();
        QVERIFY(textSize.height() > displayed->fontMetrics().height());
        QVERIFY(textSize.width() <= displayed->viewport()->width());
        QVERIFY(textSize.height() <= displayed->viewport()->height());
        QVERIFY(displayed->parentWidget()->contentsRect().contains(displayed->geometry()));
        const auto changeBottom = change->mapTo(displayed->parentWidget(), change->rect().bottomLeft());
        QVERIFY(changeBottom.y() < displayed->geometry().top());
        snapshot(window, "settings-storage-directory");
    }
    void workbenchRemainsUsableAtSupportedWindowSizes() {
        const auto testMode = qgetenv("MOTIONDETECTER_TEST_MODE");
        qunsetenv("MOTIONDETECTER_TEST_MODE");
        const auto restoreMode = qScopeGuard([testMode] {
            if (!testMode.isNull()) qputenv("MOTIONDETECTER_TEST_MODE", testMode);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow window(dir.path());
        window.show();
        const auto boundsIn = [](QWidget *widget, QWidget *parent) {
            return QRect(widget->mapTo(parent, QPoint()), widget->size());
        };
        for (const QSize size : {window.minimumSize(), QSize(1440, 900)}) {
            window.resize(size);
            for (int pageIndex = 0; pageIndex < 6; ++pageIndex) {
                window.navigate(static_cast<PageId>(pageIndex));
                QApplication::processEvents();
                auto page = window.pages()->currentWidget();
                QCOMPARE(window.size(), size);

                if (pageIndex == int(PageId::Realtime)) {
                    auto preview = page->findChild<VideoView *>("realtimeVideo");
                    auto capture = page->findChild<QPushButton *>("toggleDetection");
                    auto exercise = page->findChild<QComboBox *>("liveExercise");
                    auto repetitions = page->findChild<QLabel *>("realtimeRepCount");
                    auto hint = page->findChild<QLabel *>("realtimeHintText");
                    QVERIFY(page->rect().contains(boundsIn(capture, page)));
                    QVERIFY(boundsIn(preview, page).bottom() < boundsIn(capture, page).top());
                    QVERIFY(boundsIn(exercise, page).left() > boundsIn(preview, page).right());
                    QVERIFY(boundsIn(repetitions, page).top() < boundsIn(hint, page).top());
                } else if (pageIndex == int(PageId::Playback)) {
                    auto preview = page->findChild<VideoView *>("playbackVideo");
                    auto timeline = page->findChild<QSlider *>("playbackPosition");
                    auto chart = page->findChild<ChartView *>("playbackChart");
                    QVERIFY(page->rect().contains(boundsIn(chart, page)));
                    QVERIFY(boundsIn(preview, page).bottom() < boundsIn(timeline, page).top());
                    QVERIFY(boundsIn(timeline, page).bottom() < boundsIn(chart, page).top());
                } else if (pageIndex == int(PageId::Analysis)) {
                    auto scroll = page->findChild<QScrollArea *>("analysisScroll");
                    auto advice = page->findChild<QTextBrowser *>("aiActionAdvice");
                    auto generate = page->findChild<QPushButton *>("generateAiAdvice");
                    auto table = page->findChild<QTableWidget *>("cycleScores");
                    auto exportScores = page->findChild<QPushButton *>("exportScoresCsv");
                    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
                    QCOMPARE(generate->parentWidget(), advice->parentWidget());
                    QCOMPARE(table->horizontalScrollBar()->maximum(), 0);
                    const QString adviceText = "### 动作幅度\n\n" + QString("控制下放速度，保持身体稳定。\n\n").repeated(22)
                                               + QString(340, QChar('a')) + "\n\n训练建议结束";
                    advice->setMarkdown(adviceText);
                    QApplication::processEvents();
                    QVERIFY(advice->verticalScrollBar()->maximum() > 0);
                    QCOMPARE(advice->horizontalScrollBar()->maximum(), 0);
                    advice->moveCursor(QTextCursor::End);
                    QVERIFY(advice->viewport()->rect().contains(advice->cursorRect()));
                    advice->moveCursor(QTextCursor::Start);
                    QVERIFY(page->rect().contains(boundsIn(exportScores, page)));
                    const auto exportPosition = boundsIn(exportScores, page);
                    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
                    QCOMPARE(boundsIn(exportScores, page), exportPosition);
                    scroll->verticalScrollBar()->setValue(0);
                }
                snapshot(window, QString("workbench-%1-page-%2").arg(size.width()).arg(pageIndex + 1), size);
            }
        }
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
        auto summary=QString::fromUtf8(h.readAll());
        QVERIFY(summary.contains("离线算法"));
        QVERIFY(summary.contains("未评分"));
        QVERIFY(!summary.contains("M0 固定 Mock"));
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
        QCOMPARE(source->count(), 8);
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
            QCOMPARE(w.size(), QSize(1100, 740));
            QVERIFY(w.pages()->contentsRect().contains(w.pages()->currentWidget()->geometry()));
        }
    }
    void phonePreviewFitsFullFrame_data() {
        QTest::addColumn<QSize>("frameSize");
        QTest::newRow("portrait") << QSize(360, 640);
        QTest::newRow("landscape") << QSize(1280, 720);
    }
    void phonePreviewFitsFullFrame() {
        QFETCH(QSize, frameSize);
        QTemporaryDir dir;
        MainWindow window(dir.path());
        window.resize(window.minimumSize());
        window.show();
        auto page = window.findChild<RealtimePage *>();
        auto fit = page->findChild<QPushButton *>("videoFit");
        QVERIFY(fit && !fit->isChecked());
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        QVERIFY(source);
        source->setCurrentIndex(source->findData(-3));
        QVERIFY(fit->isChecked());

        QImage frame(frameSize, QImage::Format_RGB32);
        frame.fill(Qt::darkGray);
        {
            QPainter painter(&frame);
            painter.fillRect(QRect(0, 0, frame.width(), frame.height() / 8), Qt::red);
            painter.fillRect(QRect(0, frame.height() * 7 / 8, frame.width(), frame.height() / 8), Qt::blue);
            painter.fillRect(QRect(0, 0, frame.width() / 8, frame.height()), Qt::green);
            painter.fillRect(QRect(frame.width() * 7 / 8, 0, frame.width() / 8, frame.height()), Qt::yellow);
        }
        auto video = page->video;
        video->setOverlay(true, false);
        video->showCameraImage(frame);
        core::PoseResult pose;
        pose.detected = true;
        pose.keypoints.resize(core::kKeypointCount);
        pose.keypoints[core::kpLeftShoulder] = {.27f, .63f, 1.f, true};
        video->setPose(pose);
        const auto fitted = video->imageRect();
        QVERIFY(!fitted.isEmpty());
        QVERIFY(QRectF(video->rect()).adjusted(-.001, -.001, .001, .001).contains(fitted));
        QVERIFY(qAbs(fitted.width() / fitted.height() - frame.width() / qreal(frame.height())) < .001);

        for (const bool mirrored : {false, true}) {
            video->setMirror(mirrored);
            const auto picture = video->grab().toImage();
            const auto sample = [&](const QPointF &position) {
                const auto pixel = (video->mapPoint(position) * picture.devicePixelRatio()).toPoint();
                return picture.pixelColor(pixel);
            };
            QCOMPARE(sample({.50, .03}), QColor(Qt::red));
            QCOMPARE(sample({.50, .97}), QColor(Qt::blue));
            QCOMPARE(sample({.03, .50}), QColor(Qt::green));
            QCOMPARE(sample({.97, .50}), QColor(Qt::yellow));
            QCOMPARE(sample({.27, .63}), Cyan);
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
