#include "mainwindow.h"
#include "modules/ui/adapters/SessionDataService.h"
#include "modules/ui/pages/PlaybackPage.h"
#include "modules/ui/pages/RealtimePage.h"
#include "modules/ui/pages/AnalysisPage.h"
#include "modules/ui/widgets/VideoView.h"
#include "modules/ui/theme/Theme.h"
#include "modules/pose/PoseResources.h"
#include "modules/pose/PoseWorker.h"
#include "CameraRuntime.h"
#include <QLineEdit>
#include "../../modules/analysis/FullPoseAdapter.h"
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSlider>
#include <QTemporaryDir>
#include <QtTest>
#include "../../modules/analysis/SessionStore.h"
#include "../../modules/analysis/ActionScoring.h"
#include "../../examples/data_fixture.h"
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
using namespace ui;
class SessionUiTests : public QObject {
    Q_OBJECT
    static QString fixture() {
        return QString::fromUtf8(MOTION_REPO_DIR) +
            "/modules/camera/examples/recording-handoff/352eac2979ed4bb4a7462b2ab006ec16/recording.json";
    }
    static QByteArray read(const QString &path) {
        QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static QJsonObject pushUpSession(const QString &id) {
        auto document = syntheticSession(id);
        document["name"] = "俯卧撑测试";
        document["actionType"] = "push-up";
        document["videoPath"] = QFileInfo(fixture()).dir().filePath("video.mp4");
        const double elbows[]{165, 130, 90, 130, 165};
        for (const char *key : {"frames", "poses"}) {
            auto rows = document[key].toArray();
            for (qsizetype i = 0; i < rows.size(); ++i) {
                auto row = rows[i].toObject();
                row["anglesDeg"] = QJsonObject{{"leftElbow", elbows[i]}, {"leftHip", 175}, {"trunk", 80}};
                rows[i] = row;
            }
            document[key] = rows;
        }
        return document;
    }
    static QJsonObject lungeSession(const QString &id, bool rightLead) {
        auto document = syntheticSession(id);
        document["name"] = "弓步蹲测试";
        document["actionType"] = rightLead ? "lunge-right" : "lunge-left";
        document["videoPath"] = QFileInfo(fixture()).dir().filePath("video.mp4");
        const double front[]{165, 130, 95, 130, 165};
        const double rear[]{160, 151, 135, 151, 160};
        for (const char *key : {"frames", "poses"}) {
            auto rows = document[key].toArray();
            for (qsizetype i = 0; i < rows.size(); ++i) {
                auto row = rows[i].toObject();
                row["anglesDeg"] = QJsonObject{{rightLead ? "rightKnee" : "leftKnee", front[i]},
                                               {rightLead ? "leftKnee" : "rightKnee", rear[i]},
                                               {"trunk", 5}};
                rows[i] = row;
            }
            document[key] = rows;
        }
        return document;
    }
    static QJsonObject pose(qint64 id, qint64 ms, bool detected = true) {
        auto p = VideoView::referencePose(); p.frameId = int(id); p.timestampMs = ms;
        p.modelName = "synthetic-test"; p.detected = detected;
        return motion::archiveFullPose<core::JointAngle>(p, "c0316a22b2d04bc395aebed227447b16");
    }
private slots:
    void initTestCase() { applyTheme(*qApp); }
    void actionScoringPersistsAndReopensWithCycleTable() {
        QTemporaryDir directory;
        {
            motion::SessionStore store(directory.path());auto document=syntheticSession("ui-score");
            // This test exercises scoring/persistence; the existing recording
            // fixture supplies a decodable video for the review navigation.
            document["videoPath"]=QFileInfo(fixture()).dir().filePath("video.mp4");
            QVERIFY(store.saveSession(document).ok());
        }
        {
            MainWindow w(directory.path());w.show();w.navigate(PageId::Analysis);
            QTRY_VERIFY(w.sessions()->current() && w.sessions()->current()->id=="ui-score");
            QSignalSpy scored(w.sessions(),&SessionController::scoringFinished);
            auto rule=motion::defaultActionScoringRule();rule["view"]="side";
            QVERIFY(w.sessions()->scoreCurrent(rule));
            QTRY_COMPARE_WITH_TIMEOUT(scored.size(),1,5000);QVERIFY(scored.first()[1].toBool());
            const auto score=w.sessions()->analysis();QVERIFY(score.scoreAvailable);QVERIFY(qAbs(score.scorePercent-94.4444444444)<1e-6);
            auto table=w.findChild<QTableWidget *>("cycleScores");QCOMPARE(table->rowCount(),1);
            QVERIFY(table->item(0,5)->text().startsWith("94.4"));
            QApplication::processEvents();
            const auto analysis=w.findChild<AnalysisPage *>();const auto scoreCsv=w.findChild<QPushButton *>("exportScoresCsv");
            QVERIFY(analysis->rect().contains(scoreCsv->mapTo(analysis,QPoint(0,scoreCsv->height()-1))));
            QSignalSpy exports(w.sessions(),&SessionController::exportFinished);
            QVERIFY(w.sessions()->exportScores(directory.filePath("scores.csv")));
            QVERIFY(w.sessions()->exportSample(directory.filePath("scores.html"),false));
            QTRY_COMPARE_WITH_TIMEOUT(exports.size(),2,5000);
            QVERIFY(read(directory.filePath("scores.html")).contains("squat-trial-v0.2"));
            const auto evidence=qEnvironmentVariable("POSELAB_EVIDENCE_DIR");
            if(!evidence.isEmpty()) {w.findChild<QLabel *>("feedbackToast")->hide();w.grab().save(evidence+"/action-scoring-side.png");}
            table->cellDoubleClicked(0,0);QCOMPARE(w.currentPage(),PageId::Playback);
            rule["targetRomDeg"]=160;QVERIFY(w.sessions()->scoreCurrent(rule));
            QTRY_COMPARE_WITH_TIMEOUT(scored.size(),2,5000);
            QCOMPARE(w.sessions()->current()->document["scoringHistory"].toArray().size(),1);
            w.close();
        }
        MainWindow restarted(directory.path());
        QTRY_VERIFY(restarted.sessions()->current() && restarted.sessions()->current()->id=="ui-score");
        QVERIFY(restarted.sessions()->analysis().scoreAvailable);
        QCOMPARE(restarted.sessions()->scoringRule()["targetRomDeg"].toDouble(),160.0);
    }
    void pushUpArchiveKeepsActionScoringAndExports() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        motion::SessionStore store(directory.path());
        QVERIFY(store.saveSession(pushUpSession("archived-push-up")).ok());
        {
            MainWindow window(directory.path());
            window.navigate(PageId::Analysis);
            auto sessions = window.sessions();
            QTRY_VERIFY(sessions->current() && sessions->current()->id == "archived-push-up");
            QVERIFY(sessions->current()->exercise == motion::Exercise::PushUp);
            QCOMPARE(sessions->analysis().repetitions, quint64(1));
            QCOMPARE(sessions->analysis().rom, 75.);
            QVERIFY(!sessions->analysis().symmetryAvailable);
            QCOMPARE(window.findChild<QLabel *>("analysisMetric0")->text(), QString("165°"));
            auto rule = sessions->scoringRule();
            QCOMPARE(rule["version"].toString(), QString("push-up-trial-v1"));
            rule["view"] = "side";
            QVERIFY(sessions->scoreCurrent(rule));
            QTRY_VERIFY(sessions->analysis().scoreAvailable);
            QCOMPARE(sessions->analysis().scorePercent, 100.);
            auto table = window.findChild<QTableWidget *>("cycleScores");
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->horizontalHeaderItem(4)->text(), QString("身体对齐"));
        }
        QJsonObject document;
        QVERIFY(store.loadSession("archived-push-up", document).ok());
        QCOMPARE(document["actionType"].toString(), QString("push-up"));
        QCOMPARE(document["actionScoringRule"].toObject()["version"].toString(), QString("push-up-trial-v1"));
        QVERIFY(!store.scoreSession("archived-push-up", motion::defaultActionScoringRule(), document).ok());
        const auto html = directory.filePath("push-up.html");
        const auto markdown = directory.filePath("push-up.md");
        QVERIFY(store.exportReport("archived-push-up", html, "html").ok());
        QVERIFY(store.exportReport("archived-push-up", markdown, "markdown").ok());
        QVERIFY(read(html).contains("左肘角度随视频时间变化"));
        QVERIFY(read(markdown).contains("左肘ROM"));
    }
    void lungeArchiveUsesFrontKneeAndKeepsLegSelection() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        motion::SessionStore store(directory.path());
        QVERIFY(store.saveSession(lungeSession("lunge-clip", true)).ok());
        auto wrongLead = lungeSession("wrong-lead", true);
        wrongLead["actionType"] = "lunge-left";
        QVERIFY(store.saveSession(wrongLead).ok());
        QJsonObject document;
        QVERIFY(store.loadSession("wrong-lead", document).ok());
        QCOMPARE(document["metrics"].toObject()["repCount"].toInt(), 0);
        {
            MainWindow window(directory.path());
            window.navigate(PageId::Analysis);
            auto sessions = window.sessions();
            QTRY_VERIFY(sessions->historyReady());
            sessions->select("lunge-clip");
            QTRY_VERIFY(sessions->current() && sessions->current()->id == "lunge-clip");
            QVERIFY(sessions->current()->exercise == motion::Exercise::LungeRight);
            QCOMPARE(sessions->analysis().repetitions, quint64(1));
            QCOMPARE(sessions->analysis().rom, 70.);
            QVERIFY(!sessions->analysis().symmetryAvailable);
            auto rule = sessions->scoringRule();
            QCOMPARE(rule["version"].toString(), QString("lunge-trial-v1"));
            rule["view"] = "side";
            QVERIFY(sessions->scoreCurrent(rule));
            QTRY_VERIFY(sessions->analysis().scoreAvailable);
            QCOMPARE(sessions->analysis().scorePercent, 100.);
            const auto cycle = sessions->analysis().scoring["cycles"].toArray().first().toObject();
            QCOMPARE(cycle["frontRom"].toDouble(), 70.);
            QCOMPARE(cycle["rearRom"].toDouble(), 25.);
        }
        QVERIFY(store.loadSession("lunge-clip", document).ok());
        QCOMPARE(document["actionType"].toString(), QString("lunge-right"));
        const auto csv = directory.filePath("lunge.csv");
        const auto html = directory.filePath("lunge.html");
        QVERIFY(store.exportScoresCsv("lunge-clip", csv).ok());
        QVERIFY(store.exportReport("lunge-clip", html, "html").ok());
        QVERIFY(read(csv).contains("front_rom_deg,rear_rom_deg"));
        QVERIFY(read(csv).contains(",right\n"));
        QVERIFY(read(html).contains("前膝（右）角度随视频时间变化"));
    }
    void aiAdviceSendsArchivedMetricsAndScores_data() {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QByteArray>("response");
        QTest::addColumn<QString>("expected");
        QTest::newRow("squat-advice") << QString("squat") << QByteArray(u8R"({"choices":[{"message":{"content":"下次录制时保持机位稳定。"}}]})")
                                << QString("下次录制时保持机位稳定。");
        QTest::newRow("push-up-advice") << QString("push-up") << QByteArray(u8R"({"choices":[{"message":{"content":"下放时留意肘部。"}}]})")
                                << QString("下放时留意肘部。");
        QTest::newRow("lunge-advice") << QString("lunge") << QByteArray(u8R"({"choices":[{"message":{"content":"保持两脚前后站距。"}}]})")
                                << QString("保持两脚前后站距。");
        QTest::newRow("reasoning-used-token-budget")
            << QString("squat") << QByteArray(R"({"choices":[{"finish_reason":"length","message":{"content":"","reasoning_content":"draft"}}]})")
            << QString("生成失败\n模型达到输出上限，未生成建议正文。请重试或切换模型。");
        QTest::newRow("incompatible-response")
            << QString("squat") << QByteArray(R"({"output":"unsupported"})")
            << QString("生成失败\nAI 接口响应缺少 Chat Completions 消息，请检查接口地址和模型配置。");
    }
    void aiAdviceSendsArchivedMetricsAndScores() {
        QFETCH(QString, action);
        const bool pushUp = action == "push-up";
        const bool lunge = action == "lunge";
        QFETCH(QByteArray, response);
        QFETCH(QString, expected);
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost))
            QSKIP(qPrintable("Loopback listener unavailable: " + server.errorString()));
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        {
            motion::SessionStore store(directory.path());
            auto document = lunge ? lungeSession("ai-advice", true) :
                            pushUp ? pushUpSession("ai-advice") : syntheticSession("ai-advice");
            document["videoPath"] = QFileInfo(fixture()).dir().filePath("video.mp4");
            QVERIFY(store.saveSession(document).ok());
        }
        MainWindow window(directory.path());
        window.navigate(PageId::Analysis);
        auto sessions = window.sessions();
        QTRY_VERIFY(sessions->current() && sessions->current()->id == "ai-advice");
        auto rule = sessions->scoringRule();
        rule["view"] = "side";
        QVERIFY(sessions->scoreCurrent(rule));
        QTRY_VERIFY(sessions->analysis().scoreAvailable);
        const auto metrics = sessions->analysis();

        auto config = window.state()->config;
        config.aiBaseUrl = QString("http://127.0.0.1:%1/v1").arg(server.serverPort());
        config.aiApiKey = "local-test-key";
        config.aiModel = "deepseek-chat";
        QVERIFY(window.settings()->apply(config));
        window.findChild<QPushButton *>("generateAiAdvice")->click();
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 3000);
        auto socket = server.nextPendingConnection();
        QByteArray request;
        QJsonDocument payload;
        const auto received = [&] {
            request += socket->readAll();
            const auto bodyStart = request.indexOf("\r\n\r\n");
            if (bodyStart < 0) return false;
            payload = QJsonDocument::fromJson(request.mid(bodyStart + 4));
            return payload.isObject();
        };
        QTRY_VERIFY_WITH_TIMEOUT(received(), 3000);
        QVERIFY(request.startsWith("POST /v1/chat/completions HTTP/1.1\r\n"));
        QCOMPARE(payload.object()["model"].toString(), config.aiModel);
        QVERIFY(!payload.object().contains("thinking"));
        const auto message = payload.object()["messages"].toArray().last().toObject();
        QCOMPARE(message["role"].toString(), QString("user"));
        const auto prompt = message["content"].toString();
        const auto context = QJsonDocument::fromJson(prompt.section('\n', -1).toUtf8());
        QVERIFY2(context.isObject(), "The user message must include the current session as JSON");
        QCOMPARE(context.object()["actionType"].toString(), action);
        QCOMPARE(context.object()[lunge ? "frontKneeRomDeg" : pushUp ? "leftElbowRomDeg" : "leftKneeRomDeg"].toDouble(), metrics.rom);
        if (lunge) QCOMPARE(context.object()["frontLeg"].toString(), QString("right"));
        QCOMPARE(context.object()["scoring"].toObject(), metrics.scoring);

        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                      QByteArray::number(response.size()) + "\r\nConnection: close\r\n\r\n" + response);
        socket->disconnectFromHost();
        const auto advice = window.findChild<QTextBrowser *>("aiActionAdvice");
        QTRY_COMPARE_WITH_TIMEOUT(advice->toPlainText(), expected, 3000);
    }
    void realOnnxBackendImageAndMissingPerson() {
        const auto path=qEnvironmentVariable("POSELAB_REAL_IMAGE");
        if (path.isEmpty()) QSKIP("Requires downloaded public image and real resources");
        pose::PoseWorker worker;
        auto config=core::PoseConfig::defaults(); config.useGpu=false;
        config.smoothingAlpha=1; config.interpolateMissing=false; config.confidenceThreshold=.5f;
        QString error;
        QVERIFY2(worker.configureBackend(config,pose::modelResourcePath(),false,error),qPrintable(error));
        QCOMPARE(worker.backendName(),QString("onnx-yolov8-pose"));
        QImage image(path); QVERIFY(!image.isNull());
        auto p=worker.estimateFrame(std::make_shared<const core::Mat>(core::Mat::fromImage(image)),0);
        QVERIFY(p.detected); QCOMPARE(p.keypoints.size(),33);
        QVERIFY(p.hasAngle(core::JointAngle::LeftKnee));
        QVERIFY(p.hasAngle(core::JointAngle::RightKnee));
        auto empty=worker.estimateFrame(std::make_shared<const core::Mat>(image.width(),image.height()),200);
        QVERIFY(!empty.detected); QCOMPARE(empty.validAngles,quint32(0));
    }
    void preloadsOnnxBeforeAnyCaptureFrames() {
        const auto path = qEnvironmentVariable("POSELAB_REAL_IMAGE");
        if (path.isEmpty()) QSKIP("Requires the public photo and real pose model");
        auto image = QImage(path).convertToFormat(QImage::Format_BGR888);
        QVERIFY(!image.isNull());
        const auto frame = cv::Mat(image.height(), image.width(), CV_8UC3,
                                   image.bits(), image.bytesPerLine()).clone();
        QTemporaryDir dir;
        MainWindow w(dir.path());
        auto page = w.findChild<RealtimePage *>();
        auto stop = w.findChild<QPushButton *>("stopPosePipeline");
        auto pipeline = w.posePipeline();
        QSignalSpy results(pipeline, &PosePipeline::resultReady);

        QCOMPARE(page->camera->deviceInfo().state, camera::ConnectionState::Disconnected);
        w.findChild<QPushButton *>("startOnnxPose")->click();
        QTRY_VERIFY_WITH_TIMEOUT(pipeline->ready(), 10000);
        QCOMPARE(page->camera->deviceInfo().state, camera::ConnectionState::Disconnected);
        QVERIFY(results.isEmpty());
        page->camera->sourceFrameReady(frame, "camera-test-first", 0, 100);
        QTRY_VERIFY_WITH_TIMEOUT(!results.isEmpty(), 5000);
        QVERIFY(qvariant_cast<core::PoseResult>(results.last().at(0)).detected);

        stop->click();
        page->camera->connectionStateChanged(camera::ConnectionState::Streaming);
        QVERIFY(!pipeline->ready());
        QCOMPARE(pipeline->status(), QString("姿态服务已停止"));
    }
    void syntheticReplayCanReturnToCameraInferenceRepeatedly() {
        if (qEnvironmentVariable("POSELAB_REAL_VIDEO").isEmpty())
            QSKIP("Requires the public-photo video and real pose model");
        // Drive the real QProcess/USB selection lifecycle with a fixed video,
        // so this regression never opens a user's physical camera.
        const auto runtime = camera::runtimeDirectory().absolutePath();
        const auto previous = qgetenv("POSELAB_CAMERA_DIR");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("POSELAB_CAMERA_DIR");
            else qputenv("POSELAB_CAMERA_DIR", previous);
        });
        QTemporaryDir workerDir, dataDir;
        QFile script(workerDir.filePath("camera_runner.py"));
        QVERIFY(script.open(QFile::WriteOnly));
        script.write("import os, sys\nsys.path.insert(0, " +
            QJsonDocument(QJsonArray{runtime}).toJson(QJsonDocument::Compact) + "[0])\n"
            "from camera_module import CameraEngine\n"
            "original_start = CameraEngine.start\n"
            "def file_camera(self, source, *args, **kwargs):\n"
            "    if isinstance(source, int): source = os.environ['POSELAB_REAL_VIDEO']\n"
            "    return original_start(self, source, *args, **kwargs)\n"
            "CameraEngine.start = file_camera\n"
            "from camera_runner import main\nmain()\n");
        script.close();
        qputenv("POSELAB_CAMERA_DIR", workerDir.path().toUtf8());
        MainWindow w(dataDir.path());
        auto page = w.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        QString previousSession;
        for (int round = 0; round < 2; ++round) {
            QString error;
            QVERIFY2(w.startPoseReplay(":/fixtures/pose.json", error), qPrintable(error));
            QVERIFY(w.replay()->loaded());
            const auto replaySession = w.realtime()->sessionId();
            QVERIFY(source->isEnabled());
            page->connectCamera(false);
            QCOMPARE(source->currentData().toInt(), -2);
            QVERIFY(!w.replay()->loaded());
            QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
            QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->ready(), 10000);
            QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected, 10000);
            QVERIFY(!w.posePipeline()->synthetic());
            QVERIFY(w.realtime()->pose().modelName.contains("onnx"));
            QVERIFY(w.realtime()->sessionId() != replaySession);
            QVERIFY(w.realtime()->sessionId() != previousSession);
            previousSession = w.realtime()->sessionId();
        }
        page->disconnectCamera();
        QVERIFY(w.realtime()->sessionId().isEmpty());
    }
    void replacesLocalVideoWithoutRestartingThePoseModel() {
        const auto first = qEnvironmentVariable("POSELAB_REAL_VIDEO");
        if (first.isEmpty()) QSKIP("Requires public-photo video and real pose model");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto second = directory.filePath("动作 #2 测试.mp4");
        QVERIFY(QFile::copy(first, second));
        const bool nativeDialogsDisabled = qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([nativeDialogsDisabled] {
            qApp->setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        });

        MainWindow window(directory.path());
        window.show();
        auto page = window.findChild<RealtimePage *>();
        auto source = page->findChild<QComboBox *>("poseSampleSource");
        auto replace = page->findChild<QPushButton *>("replaceLocalVideo");
        auto note = page->findChild<QLabel *>("realtimeSourceNote");
        auto start = page->findChild<QPushButton *>("toggleDetection");
        auto useOnnx = page->findChild<QCheckBox *>("captureOnnx");
        QVERIFY(source && replace && note && start && useOnnx);
        QVERIFY(!replace->isVisible());

        auto choose = [&](const QString &file, auto openDialog) {
            bool shown = false;
            QTimer chooseFile;
            chooseFile.setSingleShot(true);
            connect(&chooseFile, &QTimer::timeout, page, [&] {
                auto dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                shown = true;
                if (file.isEmpty()) {
                    dialog->reject();
                    return;
                }
                dialog->setDirectory(QFileInfo(file).absolutePath());
                dialog->selectFile(QFileInfo(file).fileName());
                dialog->QDialog::accept();
            });
            chooseFile.start(0);
            openDialog();
            return shown;
        };
        const int initialSource = source->currentIndex();
        const int localVideo = source->findText("本地视频");
        QVERIFY(localVideo >= 0);
        auto chooseFromSource = [&] {
            source->setCurrentIndex(localVideo);
            emit source->activated(localVideo);
        };
        QVERIFY(choose({}, chooseFromSource));
        QCOMPARE(source->currentIndex(), initialSource);
        QVERIFY(choose(first, chooseFromSource));
        QVERIFY(page->camera->deviceInfo().state != camera::ConnectionState::Streaming);
        start->click();
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
        QVERIFY(replace->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(window.realtime()->pose().detected, 10000);
        const auto firstSession = window.realtime()->sessionId();
        QVERIFY(!firstSession.isEmpty());
        QVERIFY(choose({}, [&] { replace->click(); }));
        QCOMPARE(window.realtime()->sessionId(), firstSession);
        QCOMPARE(note->toolTip(), QFileInfo(first).absoluteFilePath());

        QVERIFY(choose(second, [&] { replace->click(); }));
        QVERIFY(window.posePipeline()->ready());
        QVERIFY(page->camera->deviceInfo().state != camera::ConnectionState::Streaming);
        QVERIFY(window.realtime()->sessionId().isEmpty());
        start->click();
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(window.realtime()->pose().detected, 10000);
        QVERIFY(window.realtime()->sessionId() != firstSession);
        QCOMPARE(QUrl(page->camera->deviceInfo().id).toLocalFile(), second);
        QVERIFY(note->text().startsWith(QFileInfo(second).fileName()));

        page->disconnectCamera();
        QVERIFY(replace->isVisible());
        QVERIFY(choose(first, chooseFromSource));
        useOnnx->setChecked(false);
        start->click();
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
        QCOMPARE(QUrl(page->camera->deviceInfo().id).toLocalFile(), QFileInfo(first).absoluteFilePath());
        QVERIFY(!window.posePipeline()->ready());
        window.close();
    }
    void realOnnxFilePreviewRecordingAndFailureRecovery() {
        const auto path=qEnvironmentVariable("POSELAB_REAL_VIDEO");
        if (path.isEmpty()) QSKIP("Requires public-photo video and real resources");
        QTemporaryDir directory; MainWindow w(directory.path()); w.show();
        auto page=w.findChild<RealtimePage *>();
        QSignalSpy frames(page->camera, &CameraStream::frameReady);
        QVERIFY(page->openVideoFile(path, true));
        QVERIFY(w.posePipeline()->loading());
        page->disconnectCamera();
        QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->ready(),10000);
        QVERIFY(frames.isEmpty());
        QVERIFY(!w.state()->captureSettingsLocked);
        QVERIFY(page->openVideoFile(path, true));
        QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state,camera::ConnectionState::Streaming,10000);
        QCOMPARE(page->camera->deviceInfo().protocol,QString("File"));
        QVERIFY(w.posePipeline()->ready());
        QVERIFY(!w.posePipeline()->synthetic());
        QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected,10000);
        QVERIFY(w.realtime()->pose().modelName.contains("onnx"));
        QVERIFY(w.realtime()->pose().hasAngle(core::JointAngle::LeftKnee));
        const auto evidence=qEnvironmentVariable("POSELAB_EVIDENCE_DIR");
        if (!evidence.isEmpty()) {
            QDir().mkpath(evidence); w.findChild<QLabel *>("feedbackToast")->hide();
            w.grab().save(evidence+"/real-onnx-p1.png");
            w.navigate(PageId::DetectionConfig); w.grab().save(evidence+"/real-onnx-config.png");
            w.navigate(PageId::Realtime);
        }
        QSignalSpy imported(w.sessions(),&SessionController::archiveImported);
        QJsonObject recording;
        connect(page->camera,&CameraStream::recordingChanged,&w,[&](const QJsonObject &e) {recording=e;});
        QVERIFY(page->camera->startRecording(directory.filePath("videos")));
        QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(),QString("started"),5000);
        QTest::qWait(1200); page->camera->stopRecording();
        QTRY_COMPARE_WITH_TIMEOUT(imported.size(),1,10000);
        const auto stored=w.sessions()->current(); QVERIFY(stored && stored->archived);
        QCOMPARE(stored->sourceKind,QString("external-unverified"));
        QVERIFY(!stored->document["poses"].toArray().isEmpty());
        QVERIFY(stored->document["poses"].toArray().first().toObject()["modelName"].toString().contains("onnx"));
        auto config=w.state()->config; config.poseModelPath=directory.filePath("missing.onnx");
        QVERIFY(!w.settings()->apply(config));
        page->disconnectCamera();
        QVERIFY(w.settings()->apply(config));
        QVERIFY(page->openVideoFile(path, true));
        QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->status().startsWith("模型加载失败"),5000);
        QVERIFY(page->camera->deviceInfo().state != camera::ConnectionState::Streaming);
        QVERIFY(!w.posePipeline()->ready()); QVERIFY(!w.realtime()->pose().detected);
        config.poseModelPath.clear(); QVERIFY(w.settings()->apply(config));
        QVERIFY(page->openVideoFile(path, true));
        QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected,10000);
        w.close();
        MainWindow restarted(directory.path());
        QVERIFY(restarted.state()->config.poseModelPath.isEmpty());
        QVERIFY(restarted.state()->config.poseRuntimePath.isEmpty());
    }
    void realRecordingFormatArchiveRestartAndExports() {
        QTemporaryDir directory;
        {
            AppState state; SessionController controller(&state, directory.path());
            QSignalSpy imported(&controller, &SessionController::archiveImported);
            QSignalSpy exported(&controller, &SessionController::exportFinished);
            controller.importRecording(fixture(), "synthetic");
            QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 10000);
            const auto s = controller.current(); QVERIFY(s && s->archived);
            QCOMPARE(s->sourceKind, QString("synthetic")); QCOMPARE(s->samples.size(), 96);
            QCOMPARE(s->samples.first().t, qint64(0)); QCOMPARE(s->samples[24].t, qint64(937));
            QVERIFY(!s->samples[47].hasAngle(core::JointAngle::LeftKnee));
            QCOMPARE(s->document["frames"].toArray()[0].toObject()["timestampMs"].toInt(), 63);
            QVERIFY(s->document["metrics"].toObject()["ambiguousTimeFrames"].toInt() > 0);
            QVERIFY(controller.analysis().valid); QVERIFY(!controller.analysis().scoreAvailable);
            QVERIFY(controller.exportSample(directory.filePath("angles.csv"), true));
            QTRY_COMPARE_WITH_TIMEOUT(exported.size(), 1, 5000); QVERIFY(exported.last()[1].toBool());
            QCOMPARE(read(directory.filePath("angles.csv")).count('\n'), 97);
            QVERIFY(read(directory.filePath("angles.csv")).contains("synthetic"));
            QVERIFY(controller.exportSample(directory.filePath("report.html"), false));
            QVERIFY(controller.exportReport(directory.filePath("report.md"), "markdown"));
            QTRY_COMPARE_WITH_TIMEOUT(exported.size(), 3, 5000);
            QVERIFY(exported[1][1].toBool()); QVERIFY(exported[2][1].toBool());
            QVERIFY(read(directory.filePath("report.html")).contains("<svg"));
            QVERIFY(QString::fromUtf8(read(directory.filePath("report.md"))).contains("未评分"));
            QVERIFY(controller.exportSample(directory.filePath("sessions.sqlite"), true));
            QTRY_COMPARE_WITH_TIMEOUT(exported.size(), 4, 5000); QVERIFY(!exported.last()[1].toBool());
        }
        AppState restarted; SessionController controller(&restarted, directory.path());
        QTRY_VERIFY_WITH_TIMEOUT(controller.historyReady(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(controller.current() && controller.current()->archived, 5000);
        QCOMPARE(controller.current()->samples.size(), 96);
        QCOMPARE(controller.current()->sourceKind, QString("synthetic"));
        // A failing import leaves the restored session selected.
        const auto id = restarted.sessionId;
        QSignalSpy feedback(&controller, &SessionController::feedback);
        controller.importRecording(directory.filePath("missing/recording.json"));
        QTRY_VERIFY_WITH_TIMEOUT(!feedback.isEmpty() && !feedback.last()[1].toBool(), 5000);
        QCOMPARE(restarted.sessionId, id);
    }
    void fullPoseMatchingNoHumanAndReimportPreservation() {
        QTemporaryDir directory;
        QString id;
        {
            AppState state; SessionController c(&state, directory.path());
            QSignalSpy imported(&c, &SessionController::archiveImported);
            auto wrong = pose(25, 1000); wrong["sourceSessionId"] = "other-source";
            auto wrongTime = pose(26, 1048);
            c.importRecording(fixture(), "synthetic", {pose(25, 1000), pose(26, 1047, false), wrong, wrongTime});
            QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 5000);
            id = state.sessionId;
            QCOMPARE(c.current()->document["poses"].toArray().size(), 2);
            QVERIFY(c.poseForFrame(25, 1000).detected);
            QCOMPARE(c.poseForFrame(25, 1000).keypoints.size(), 33);
            QVERIFY(!c.poseForFrame(25, 1001).detected);
            QVERIFY(!c.poseForFrame(27, 1094).detected);
            QVERIFY(!c.poseForFrame(26, 1047).detected);
            QVERIFY(!c.anglesForFrame(26, 1047)["leftKnee"].isDouble());
            QVERIFY(!c.current()->samples[25].hasAngle(core::JointAngle::LeftKnee));
            c.importRecording(fixture());
            QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 2, 5000);
            QCOMPARE(c.current()->document["poses"].toArray().size(), 2);
            QCOMPARE(c.current()->sourceKind, QString("synthetic"));
        }
        AppState state; SessionController c(&state, directory.path());
        QTRY_VERIFY_WITH_TIMEOUT(c.current() && c.current()->archived, 5000);
        QCOMPARE(state.sessionId, id);
        QVERIFY(c.poseForFrame(25, 1000).detected);
        QVERIFY(!c.poseForFrame(26, 1047).detected);
    }
    void playbackInterpolatesOnlyBetweenConsecutiveValidObservations() {
        QTemporaryDir directory;
        AppState state;
        SessionController controller(&state, directory.path());
        QSignalSpy imported(&controller, &SessionController::archiveImported);
        const auto before = pose(27, 1078);
        auto after = pose(29, 1172);
        auto points = after["keypoints"].toArray();
        auto shoulder = points[core::kpLeftShoulder].toObject();
        const auto startX = shoulder["x"].toDouble();
        shoulder["x"] = startX + .18;
        shoulder["confidence"] = .65;
        points[core::kpLeftShoulder] = shoulder;
        auto elbow = points[core::kpLeftElbow].toObject();
        elbow["valid"] = false;
        points[core::kpLeftElbow] = elbow;
        after["keypoints"] = points;
        controller.importRecording(fixture(), "synthetic",
            {before, after, pose(32, 1297, false), pose(34, 1375), pose(69, 2844)});
        QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 5000);

        const auto exact = controller.playbackPoseForFrame(27, 1078);
        QVERIFY(exact.pose.detected && !exact.interpolated);
        QCOMPARE(exact.pose.kp(core::kpLeftShoulder).x, float(startX));
        const auto between = controller.playbackPoseForFrame(28, 1125);
        QVERIFY(between.pose.detected && between.interpolated);
        QCOMPARE(between.pose.frameId, 28);
        QCOMPARE(between.pose.timestampMs, qint64(1125));
        QCOMPARE(between.pose.kp(core::kpLeftShoulder).x, float(startX + .09));
        QCOMPARE(between.pose.kp(core::kpLeftShoulder).confidence, .65f);
        QVERIFY(!between.pose.hasKeypoint(core::kpLeftElbow));
        QCOMPARE(between.pose.validAngles, quint32(0));
        QVERIFY(!controller.poseForFrame(28, 1125).detected);
        QCOMPARE(controller.current()->document["poses"].toArray().size(), 5);

        QVERIFY(!controller.playbackPoseForFrame(28, 1126).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(26, 1047).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(31, 1250).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(32, 1297).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(33, 1344).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(38, 1547).pose.detected);
        QVERIFY(!controller.playbackPoseForFrame(90, 3703).pose.detected);

        controller.select("sample-042");
        QVERIFY(!controller.playbackPoseForFrame(28, 1125).pose.detected);
        controller.select(imported.first()[0].toString());
        QVERIFY(controller.playbackPoseForFrame(28, 1125).interpolated);
    }
    void recordingFinalResultGraceAndSelectionIsolation() {
        QTemporaryDir directory;
        AppState state; SessionController c(&state, directory.path());
        QTRY_VERIFY(c.historyReady());
        QSignalSpy imported(&c, &SessionController::archiveImported);
        c.beginRecording("recording", "synthetic", {{"name", "late-result-test"}});
        c.finishRecording("recording", fixture());
        auto p = VideoView::referencePose(); p.frameId = 25; p.timestampMs = 1000;
        c.archivePose(p, "c0316a22b2d04bc395aebed227447b16");
        QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 5000);
        QCOMPARE(c.current()->document["poses"].toArray().size(), 1);
        c.select("sample-042");
        c.select(imported.first()[0].toString());
        QCOMPARE(c.current()->document["poses"].toArray().size(), 1);
        // A queued import must not override a later explicit user selection.
        c.importRecording(fixture()); c.select("sample-041");
        QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 2, 5000);
        QCOMPARE(state.sessionId, QString("sample-041"));
    }
    void configMigrationAndPreservingNewEnvelope() {
        QTemporaryDir directory;
        UiConfig original; original.storagePath = directory.filePath("视频");
        original.confidence = .73f; original.smoothing = .42f;
        original.networkProtocol = "RTSP"; original.adaptiveQuality = false;
        QFile legacy(directory.filePath("ui-config.json")); QVERIFY(legacy.open(QFile::WriteOnly));
        const auto bytes = QJsonDocument(original.toJson()).toJson(); legacy.write(bytes); legacy.close();
        {
            AppState state; SettingsController settings(&state, directory.path());
            QVERIFY2(settings.error().isEmpty(), qPrintable(settings.error()));
            QCOMPARE(state.config.toJson(), original.toJson());
            auto document = QJsonDocument::fromJson(read(settings.configFile())).object();
            QCOMPARE(document["pose"].toObject()["model"].toString(), QString("YOLOv8Pose"));
            QVERIFY(!document["pose"].toObject()["useGpu"].toBool());
            document["futureField"] = QJsonObject{{"value", 7}};
            QFile file(settings.configFile()); QVERIFY(file.open(QFile::WriteOnly));
            file.write(QJsonDocument(document).toJson()); file.close();
            auto changed = state.config; changed.fps = 60; QVERIFY(settings.apply(changed));
            QVERIFY(QJsonDocument::fromJson(read(settings.configFile())).object().contains("futureField"));
        }
        AppState state; SettingsController settings(&state, directory.path());
        QVERIFY2(settings.error().isEmpty(), qPrintable(settings.error()));
        QCOMPARE(state.config.fps, 60); QCOMPARE(state.config.smoothing, original.smoothing);
        QCOMPARE(read(legacy.fileName()), bytes);
        QFile damaged(settings.configFile()); QVERIFY(damaged.open(QFile::WriteOnly)); damaged.write("{broken"); damaged.close();
        auto change = state.config; change.fps = 30; QVERIFY(!settings.apply(change));
        QCOMPARE(state.config.fps, 60); QCOMPARE(read(settings.configFile()), QByteArray("{broken"));
    }
    void corruptedDatabaseReportsError() {
        QTemporaryDir directory;
        QFile broken(directory.filePath("sessions.sqlite")); QVERIFY(broken.open(QFile::WriteOnly));
        broken.write("not sqlite"); broken.close();
        AppState state; SessionController c(&state, directory.path());
        QTRY_VERIFY_WITH_TIMEOUT(c.historyReady(), 5000);
        QVERIFY(!c.loadError().isEmpty());
        QCOMPARE(read(broken.fileName()), QByteArray("not sqlite"));
    }
    void playbackCurveSeekMatchesVideoAndClearsMissingSkeleton() {
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR")) QSKIP("Requires indexed video runtime");
        QTemporaryDir directory; MainWindow w(directory.path()); w.show();
        auto c = w.sessions(); QSignalSpy imported(c, &SessionController::archiveImported);
        c->importRecording(fixture(), "synthetic",
                           {pose(25, 1000), pose(26, 1047, false), pose(27, 1078), pose(29, 1172)});
        QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 5000);
        auto page = w.findChild<PlaybackPage *>(); w.navigate(PageId::Playback);
        auto player = page->findChild<RecordingPlayer *>();
        QSignalSpy decoded(player, &RecordingPlayer::frameReady);
        QTRY_VERIFY_WITH_TIMEOUT(!decoded.isEmpty(), 10000);
        page->chart->seekRequested(937);
        QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[2].toLongLong(), qint64(25), 5000);
        QCOMPARE(page->chart->position(), qint64(937));
        QVERIFY(c->poseForFrame(25, 1000).detected);
        QVERIFY(page->video->pose().detected);
        QCOMPARE(page->video->pose().frameId, 25);
        page->chart->seekRequested(950);
        QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[1].toInt(), 950, 5000);
        QCOMPARE(decoded.last()[2].toLongLong(), qint64(25));
        QCOMPARE(page->chart->highlightedSampleIndex(), 24);
        page->chart->seekRequested(1062);
        QVERIFY(!page->video->pose().detected);
        QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[2].toLongLong(), qint64(28), 5000);
        QVERIFY(page->video->pose().detected);
        QCOMPARE(page->video->pose().frameId, 28);
        QVERIFY(!c->poseForFrame(28, 1125).detected);
        page->chart->seekRequested(625);
        QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[1].toInt(), 625, 5000);
        QCOMPARE(decoded.last()[2].toLongLong(), qint64(2));
        QCOMPARE(page->chart->highlightedSampleIndex(), 1);
        page->chart->seekRequested(984);
        QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[2].toLongLong(), qint64(26), 5000);
        QVERIFY(!c->poseForFrame(26, 1047).detected);
        QVERIFY(!page->video->pose().detected);
        QCOMPARE(page->chart->position(), qint64(984));
        auto play = page->findChild<QPushButton *>("playPause"); play->click();
        QTRY_VERIFY_WITH_TIMEOUT(player->playing(), 1000);
        QTest::qWait(150); play->click(); QVERIFY(!player->playing());
        page->findChild<QComboBox *>("playbackRate")->setCurrentIndex(3);
        const auto at = page->chart->position(); QTest::qWait(120); QCOMPARE(page->chart->position(), at);
        w.navigate(PageId::Analysis);
        QVERIFY(w.findChild<QLabel *>("analysisScoreNote")->text().contains("尚未计算"));
        QVERIFY(!c->analysis().scoreAvailable);
        const auto evidence = qEnvironmentVariable("POSELAB_EVIDENCE_DIR");
        if (!evidence.isEmpty()) {
            QDir().mkpath(evidence);
            w.findChild<QLabel *>("feedbackToast")->hide();
            w.grab().save(evidence + "/archived-analysis.png");
            w.navigate(PageId::Playback);
            page->chart->seekRequested(937);
            QTRY_COMPARE_WITH_TIMEOUT(decoded.last()[2].toLongLong(), qint64(25), 5000);
            w.grab().save(evidence + "/archived-playback.png");
        }
        w.close();
    }
    void p4OpensPlainVideoWithoutSessionMetadata() {
        const auto path = qEnvironmentVariable("POSELAB_SHORT_VIDEO");
        if (path.isEmpty()) QSKIP("Requires a standalone MP4 fixture");
        QTemporaryDir dir;
        MainWindow w(dir.path()); w.show(); w.navigate(PageId::Playback);
        auto page = w.findChild<PlaybackPage *>();
        auto player = page->findChild<RecordingPlayer *>();
        QSignalSpy frames(player, &RecordingPlayer::frameReady);
        QSignalSpy failures(player, &RecordingPlayer::failed);
        QSignalSpy archives(w.sessions(), &SessionController::archiveImported);
        page->openRecording(path);
        QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty() || !failures.isEmpty(), 10000);
        if (!failures.isEmpty()) QFAIL(qPrintable(failures.first().at(0).toString()));
        QCOMPARE(frames.last().at(2).toLongLong(), qint64(-1));
        QVERIFY(!qvariant_cast<QImage>(frames.last().at(0)).isNull());
        QVERIFY(!page->chart->isVisible());
        QCOMPARE(archives.size(), 0);
        player->seek(player->duration());
        QTRY_COMPARE_WITH_TIMEOUT(frames.last().at(1).toInt(), player->duration(), 5000);
        player->seek(0);
        QTRY_COMPARE_WITH_TIMEOUT(frames.last().at(1).toInt(), 0, 5000);
        player->toggle();
        QTRY_VERIFY_WITH_TIMEOUT(frames.last().at(1).toInt() > 0, 5000);
        player->toggle();
        QVERIFY(!player->playing());
        page->findChild<QPushButton *>("session")->click();
        QVERIFY(page->chart->isVisible());
    }
    void liveRecordingAutomaticallyArchivesAndRestoresPose_data() {
        QTest::addColumn<QString>("actionId");
        QTest::newRow("push-up") << QString("push-up");
        QTest::newRow("lunge-right") << QString("lunge-right");
    }
    void liveRecordingAutomaticallyArchivesAndRestoresPose() {
        QFETCH(QString, actionId);
        if (!qEnvironmentVariableIsSet("POSELAB_CAMERA_DIR")) QSKIP("Requires camera runtime");
        QTemporaryDir directory;
        QString id;
        {
            MainWindow w(directory.path()); w.show();
            auto page = w.findChild<RealtimePage *>();
            auto exercise = page->findChild<QComboBox *>("liveExercise");
            exercise->setCurrentIndex(exercise->findData(actionId));
            auto source = page->findChild<QComboBox *>("poseSampleSource");
            source->setCurrentIndex(source->findData(-4));
            QTRY_COMPARE_WITH_TIMEOUT(page->camera->deviceInfo().state, camera::ConnectionState::Streaming, 10000);
            w.findChild<QPushButton *>("startSyntheticPose")->click();
            QTRY_VERIFY_WITH_TIMEOUT(w.posePipeline()->ready(), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(w.realtime()->pose().detected, 5000);
            QSignalSpy imported(w.sessions(), &SessionController::archiveImported);
            auto player = w.findChild<PlaybackPage *>()->findChild<RecordingPlayer *>();
            QSignalSpy decoded(player, &RecordingPlayer::frameReady);
            QJsonObject recording;
            connect(page->camera, &CameraStream::recordingChanged, &w, [&](const QJsonObject &event) { recording = event; });
            QVERIFY(page->camera->startRecording(directory.filePath("videos")));
            QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(), QString("started"), 5000);
            QVERIFY(w.state()->captureRecording);
            QVERIFY(!exercise->isEnabled());
            auto changed = w.state()->config; changed.confidence = .71f;
            QVERIFY(!w.settings()->apply(changed));
            QTest::qWait(1200);
            page->camera->stopRecording();
            QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(), QString("finished"), 10000);
            QTRY_COMPARE_WITH_TIMEOUT(imported.size(), 1, 10000);
            const auto session = w.sessions()->current(); QVERIFY(session && session->archived);
            id = session->id;
            w.navigate(PageId::Playback);
            QTRY_VERIFY_WITH_TIMEOUT(!decoded.isEmpty(), 10000);
            QVERIFY(!qvariant_cast<QImage>(decoded.constLast().at(0)).isNull());
            QCOMPARE(session->sourceKind, QString("synthetic"));
            QCOMPARE(session->document["actionType"].toString(), actionId);
            QVERIFY(!session->document["poses"].toArray().isEmpty());
            QVERIFY(session->document["poses"].toArray().size() <= session->document["frames"].toArray().size());
            const auto p = session->document["poses"].toArray().first().toObject();
            QCOMPARE(p["keypoints"].toArray().size(), 33);
            // Closing during a second recording waits for encoder finalization and
            // drains queued storage, so a fresh process can recover that new clip.
            QVERIFY(page->camera->startRecording(directory.filePath("videos")));
            QTRY_COMPARE_WITH_TIMEOUT(recording["state"].toString(), QString("started"), 5000);
            id = recording["recordingId"].toString();
            QSignalSpy secondClipPoses(w.posePipeline(), &PosePipeline::resultReady);
            QTRY_VERIFY_WITH_TIMEOUT(secondClipPoses.size() >= 3, 5000);
            w.close();
        }
        MainWindow restarted(directory.path());
        restarted.navigate(PageId::Playback);
        auto player = restarted.findChild<PlaybackPage *>()->findChild<RecordingPlayer *>();
        QSignalSpy decoded(player, &RecordingPlayer::frameReady);
        QTRY_VERIFY_WITH_TIMEOUT(restarted.sessions()->current() && restarted.sessions()->current()->archived, 5000);
        QCOMPARE(restarted.state()->sessionId, id);
        QCOMPARE(restarted.sessions()->current()->document["actionType"].toString(), actionId);
        QTRY_VERIFY_WITH_TIMEOUT(!decoded.isEmpty(), 10000);
        QVERIFY(!qvariant_cast<QImage>(decoded.constLast().at(0)).isNull());
        QVERIFY(!restarted.sessions()->current()->document["poses"].toArray().isEmpty());
    }
};
QTEST_MAIN(SessionUiTests)
#include "session_ui_tests.moc"
