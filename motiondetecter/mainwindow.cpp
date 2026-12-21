#include "mainwindow.h"
#include "modules/ui/pages/AnalysisPage.h"
#include "modules/ui/pages/DetectionConfigPage.h"
#include "modules/ui/pages/DevicePage.h"
#include "modules/ui/pages/PlaybackPage.h"
#include "modules/ui/pages/RealtimePage.h"
#include "modules/ui/pages/SettingsPage.h"
#include "modules/ui/shell/Sidebar.h"
#include "modules/ui/widgets/Controls.h"
#include <QCloseEvent>
#include <QStandardPaths>
#include <QTimer>
#include <QSignalBlocker>
#include <QEventLoop>
#include "modules/pose/PoseResources.h"
using namespace ui;
MainWindow::MainWindow(const QString &directory, QWidget *parent) : QMainWindow(parent) {
    setWindowTitle("motionDetecter · 动作捕捉检测系统");
    resize(1440, 900);
    setMinimumSize(1100, 740);
    QString path = directory.isEmpty()
                       ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                       : directory;
    m_state = new AppState(this);
    m_settings = new SettingsController(m_state, path, this);
    m_devices = new DeviceController(m_state, this);
    m_detection = new DetectionController(m_state, this);
    m_realtime = new RealtimeController(m_state, this);
    m_replay = new PoseReplay(m_realtime, this);
    m_posePipeline = new PosePipeline(this);
    connect(m_posePipeline,&PosePipeline::stateChanged,this,[this] {
        m_state->poseStatus=m_posePipeline->status();
        emit m_state->poseChanged();
    });
    m_sessions = new SessionController(m_state, path, this);
    auto central = new QWidget;
    central->setFocusPolicy(Qt::StrongFocus);
    setCentralWidget(central);
    auto root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    m_sidebar = new Sidebar(m_state);
    root->addWidget(m_sidebar);
    auto right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    auto top = new QWidget;
    top->setObjectName("topbar");
    top->setAttribute(Qt::WA_StyledBackground);
    top->setFixedHeight(58);
    auto header = new QHBoxLayout(top);
    header->setContentsMargins(20, 8, 20, 8);
    header->setSpacing(10);
    m_title = title("");
    m_title->setProperty("role", "pageTitle");
    header->addWidget(m_title);
    header->addStretch();
    m_recordStatus = label("");
    m_recordStatus->setProperty("role", "recording");
    header->addWidget(m_recordStatus);
    m_recordStatus->hide();
    m_backendStatus = label("未连接姿态服务");
    m_backendStatus->setProperty("role", "status");
    header->addWidget(m_backendStatus);
    right->addWidget(top);
    m_pages = new QStackedWidget;
    m_pages->setObjectName("pages");
    auto realtime = new RealtimePage(m_state, m_detection, m_realtime);
    connect(realtime, &RealtimePage::sourceChangeRequested, this, [this](bool cameraInput) {
        const bool keepModel = cameraInput && m_poseRequested && !m_poseSynthetic;
        if (!keepModel) {
            m_poseRequested = false;
            m_posePipeline->stop();
        }
        if (!m_realtime->enabled() && !cameraInput) return;
        m_replay->clear();
        m_detection->stop();
        { QSignalBlocker block(m_devices); m_devices->disconnectDevice(); }
        m_realtime->releaseInput();
        m_detection->setRealtimeMode(false);
        if (!keepModel) m_backendStatus->setText("未连接姿态服务");
    });
    connect(realtime, &RealtimePage::capturePreparationRequested, this, [this, realtime] {
        if (m_poseRequested && !m_poseSynthetic && m_posePipeline->ready()) {
            realtime->finishCapturePreparation(true);
        } else if (!m_poseRequested || m_poseSynthetic || !m_posePipeline->loading()) {
            loadPoseModel(pose::modelResourcePath(m_state->config.poseModelPath), false);
        }
    });
    connect(m_posePipeline, &PosePipeline::modelLoadFinished, realtime, &RealtimePage::finishCapturePreparation);
    connect(realtime, &RealtimePage::previewOnlyRequested, this, [this] {
        m_poseRequested = false;
        m_modelPath.clear();
        m_posePipeline->stop();
    });
    connect(m_posePipeline, &PosePipeline::stateChanged, this, [this] {
        m_backendStatus->setText(m_posePipeline->status());
        if (m_poseRequested && m_posePipeline->status().startsWith("模型加载失败"))
            showFeedback(m_posePipeline->status(), false);
    });
    connect(realtime->camera, &CameraStream::sessionClosed, this, [this, realtime] {
        if (m_posePipeline->ready()) m_posePipeline->interruptSource();
        if (realtime->cameraSelected()) endRealtimeInput(m_realtime->sessionId());
    });
    connect(realtime->camera, &camera::ICameraSource::sourceFrameReady, m_posePipeline, &PosePipeline::submit);
    connect(m_posePipeline, &PosePipeline::sourceStarted, this, [this, realtime](const QString &) {
        m_poseToken = beginRealtimeInput(m_poseSynthetic ? "合成姿态（不识别人像）" : "YOLOv8-pose · CPU");
        realtime->setInferencePreview(true);
    });
    connect(m_posePipeline, &PosePipeline::sourceEnded, this, [this, realtime] {
        realtime->setInferencePreview(false);
        endRealtimeInput(m_poseToken);
        m_poseToken.clear();
    });
    connect(m_posePipeline, &PosePipeline::resultReady, this,
            [this,realtime](const core::PoseResult &result, const QImage &image, const QString &session) {
        m_sessions->archivePose(result, session);
        if (m_poseToken.isEmpty()) return;
        realtime->presentPoseFrame(image,session,result.frameId,result.timestampMs);
        m_realtime->onPoseReady(result,m_poseToken);
    });
    connect(realtime->camera, &CameraStream::recordingChanged, this, [this, realtime](const QJsonObject &event) {
        const auto state = event["state"].toString();
        if (state == "started") {
            m_state->captureRecording = true;
            emit m_state->detectionChanged();
            m_archiveRecording = event["recordingId"].toString();
            const bool synthetic = realtime->camera->deviceInfo().protocol == "demo" ||
                                   (m_posePipeline->ready() && m_posePipeline->synthetic());
            const auto sourceKind = synthetic ? "synthetic" : realtime->camera->deviceInfo().protocol == "File" ? "external-unverified" : "real-capture";
            auto captureConfig = m_state->config.toJson();
            captureConfig.remove("aiApiKey");
            m_sessions->beginRecording(m_archiveRecording, sourceKind,
                {{"name", QString(motion::exerciseName(m_state->exercise)) + " · " + QDateTime::currentDateTime().toString("MM-dd HH:mm:ss")},
                 {"actionType", motion::exerciseId(m_state->exercise)},
                 {"uiConfig", captureConfig}, {"poseBackend", m_posePipeline->backendName()},
                 {"modelPath", m_modelPath}});
        } else if (state == "finished") {
            m_state->captureRecording = false;
            emit m_state->detectionChanged();
            const auto id = event["recordingId"].toString(m_archiveRecording);
            m_sessions->finishRecording(id, event["path"].toString());
            if (id == m_archiveRecording) m_archiveRecording.clear();
        } else if (state == "failed" || state == "exited") {
            m_state->captureRecording = false;
            emit m_state->detectionChanged();
            m_sessions->finishRecording(m_archiveRecording, {});
            m_archiveRecording.clear();
        }
    });
    m_pages->addWidget(realtime);
    connect(realtime, &RealtimePage::cameraModeChanged, this, [this](bool live) {
        m_state->cameraInput = live;
        m_state->cameraStreaming = false;
        m_state->cameraName = "相机输入";
        m_state->cameraDetail = "等待开始采集";
        emit m_state->cameraChanged();
        m_backendStatus->setText(m_posePipeline->status());
        setWindowTitle(live ? "motionDetecter · 实时检测" : "motionDetecter · 动作捕捉检测系统");
    });
    connect(realtime, &RealtimePage::captureSourceChanged, this, [this](const QString &name) {
        m_state->cameraName = name.isEmpty() ? "未连接相机" : name;
        m_state->cameraDetail = name.isEmpty() ? "等待开始采集" : "正在连接";
        m_state->cameraStreaming = false;
        emit m_state->cameraChanged();
    });
    connect(realtime->camera, &ui::CameraStream::captureMeasured, this,
            [this](QSize size, double fps, const QString &) {
        m_state->cameraStreaming = true;
        m_state->cameraDetail = QString("%1×%2 · %3 fps").arg(size.width()).arg(size.height())
                                   .arg(fps,0,'f',1);
        emit m_state->cameraChanged();
    });
    connect(realtime->camera, &ui::CameraStream::statusChanged, this, [this](const QString &message) {
        m_state->cameraStreaming = false;
        m_state->cameraDetail = message;
        emit m_state->cameraChanged();
    });
    m_pages->addWidget(new DevicePage(m_state, m_devices, realtime));
    auto poseConfig = new DetectionConfigPage(m_state, m_settings, m_posePipeline);
    m_pages->addWidget(poseConfig);
    connect(poseConfig,&DetectionConfigPage::poseStartRequested,this,&MainWindow::startCameraPose);
    connect(poseConfig,&DetectionConfigPage::poseStopRequested,this,[this] {
        m_poseRequested = false;
        m_posePipeline->stop();
    });
    connect(m_state,&AppState::configChanged,this,[this] {
        if (m_poseRequested && !m_poseConfig.samePoseSettings(m_state->config))
            loadPoseModel(pose::modelResourcePath(m_state->config.poseModelPath), m_poseSynthetic);
    });
    auto playback = new PlaybackPage(m_state, m_sessions);
    m_pages->addWidget(playback);
    connect(realtime, &RealtimePage::openRecordingRequested, this, [this, playback](const QString &path) {
        navigate(PageId::Playback);
        playback->openRecording(path);
    });
    auto analysis=new AnalysisPage(m_state,m_sessions);
    m_pages->addWidget(analysis);
    connect(analysis,&AnalysisPage::reviewCycleRequested,this,[this,playback](qint64 ms) {
        navigate(PageId::Playback);playback->chart->seekRequested(ms);
    });
    m_pages->addWidget(new SettingsPage(m_state, m_settings));
    right->addWidget(m_pages, 1);
    root->addLayout(right, 1);
    m_toast = new QLabel(central);
    m_toast->setWordWrap(true);
    m_toast->setMargin(12);
    m_toast->setObjectName("feedbackToast");
    m_toast->hide();
    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);
    connect(m_sidebar, &Sidebar::pageRequested, this, &MainWindow::navigate);
    connect(m_settings, &SettingsController::feedback, this, &MainWindow::showFeedback);
    connect(m_devices, &DeviceController::feedback, this, &MainWindow::showFeedback);
    connect(m_detection, &DetectionController::feedback, this, &MainWindow::showFeedback);
    connect(m_sessions, &SessionController::feedback, this, &MainWindow::showFeedback);
    connect(m_detection, &DetectionController::sampleRecorded, m_sessions,
            &SessionController::addRecorded);
    connect(m_devices, &DeviceController::busyChanged, this, [this](bool busy) {
        m_backendStatus->setText(busy ? "正在处理…" : "未连接姿态服务");
    });
    connect(m_state, &AppState::deviceChanged, this, [this] {
        if (!m_state->connected)
            m_detection->stop();
    });
    connect(m_state, &AppState::detectionChanged, this, [this] {
        m_recordStatus->setVisible(m_state->recording || m_state->captureRecording);
        if (m_state->recording)
            m_recordStatus->setText("● REC 00:00");
        else if (m_state->captureRecording)
            m_recordStatus->setText("● 正在录像");
    });
    connect(m_detection, &DetectionController::elapsedChanged, this, [this](qint64 ms) {
        m_recordStatus->setText("● REC " + core::formatDuration(ms));
    });
    connect(m_realtime, &RealtimeController::changed, this, [this] {
        if (m_realtime->enabled())
            m_backendStatus->setText(m_realtime->sourceName() + " · 实时提示已接入");
    });
    navigate(PageId::Realtime);
    central->setFocus();
    if (!m_settings->error().isEmpty())
        QTimer::singleShot(0, this,
                           [this] { showFeedback("配置读取失败：" + m_settings->error(), false); });
    if (!m_sessions->loadError().isEmpty())
        QTimer::singleShot(
            0, this, [this] { showFeedback("历史会话读取失败：" + m_sessions->loadError(), false); });
}
MainWindow::~MainWindow() {
    // SessionController can report pending archive work while its parent is being destroyed.
    disconnect(m_sessions, &SessionController::feedback, this, &MainWindow::showFeedback);
}
QString MainWindow::beginRealtimeInput(const QString &sourceName) {
    m_replay->clear();
    return activateRealtimeInput(sourceName);
}
void MainWindow::startCameraPose(const QString &modelPath, bool synthetic) {
    if (m_state->captureSettingsLocked || m_state->captureRecording) {
        showFeedback("请先停止采集，再切换姿态模型。", false);
        return;
    }
    auto page = findChild<RealtimePage *>();
    if (synthetic && page->camera->deviceInfo().protocol != "demo") {
        showFeedback("合成姿态仅用于“演示视频”，请先在实时检测页切换画面来源。",false);
        return;
    }
    loadPoseModel(modelPath, synthetic);
}
void MainWindow::loadPoseModel(const QString &modelPath, bool synthetic) {
    if (m_poseRequested && m_poseSynthetic == synthetic && m_modelPath == modelPath &&
        m_poseConfig.samePoseSettings(m_state->config) &&
        (m_posePipeline->ready() || m_posePipeline->loading())) return;
    m_poseRequested = true;
    m_poseConfig = m_state->config;
    m_modelPath = modelPath;
    m_poseSynthetic = synthetic;
    m_posePipeline->start(m_poseConfig,modelPath,synthetic);
}
QString MainWindow::activateRealtimeInput(const QString &sourceName) {
    m_detection->stop();
    { QSignalBlocker block(m_devices); m_devices->disconnectDevice(); }
    m_detection->setRealtimeMode();
    setWindowTitle("motionDetecter · 实时检测");
    m_realtime->beginInput(sourceName);
    return m_realtime->sessionId();
}
void MainWindow::endRealtimeInput(const QString &sessionToken) {
    if (sessionToken.isEmpty() || sessionToken != m_realtime->sessionId())
        return;
    { QSignalBlocker block(m_devices); m_devices->disconnectDevice(); }
}
bool MainWindow::startPoseReplay(const QString &path, QString &error) {
    if (!m_replay->load(path, error))
        return false;
    m_poseRequested = false;
    m_posePipeline->stop();
    findChild<RealtimePage *>()->selectPoseOnly();
    m_state->cameraInput = false;
    emit m_state->cameraChanged();
    activateRealtimeInput(path.startsWith(":/fixtures/") ? "合成姿态回放" : "姿态文件回放");
    return true;
}
void MainWindow::navigate(PageId page) {
    int index = int(page);
    if (index < 0 || index >= 6)
        return;
    m_pages->setCurrentIndex(index);
    m_sidebar->setCurrent(page);
    const QStringList names = {"实时检测", "设备连接", "检测配置", "录像回放", "数据分析", "系统设置"};
    m_title->setText(names[index]);
    m_backendStatus->setVisible(page == PageId::Realtime);
    m_toast->raise();
}
PageId MainWindow::currentPage() const {
    return static_cast<PageId>(m_pages->currentIndex());
}
void MainWindow::setScenario(const QString &scenario) {
    if (m_realtime->enabled() || m_state->cameraInput)
        return;
    m_settings->setFailSave(scenario == "config-error");
    m_devices->setFailConnection(scenario == "connection-error");
    m_detection->setFailRecording(scenario == "recording-error");
    m_sessions->setFailExport(scenario == "export-error");
    if (scenario == "empty")
        m_sessions->setEmpty();
    else if (scenario == "disconnected" || scenario == "connection-error") {
        m_detection->stop();
        m_devices->disconnectDevice();
    } else if (scenario == "loading")
        m_devices->refresh();
    else if (scenario == "normal") {
        m_sessions->restoreSamples();
        m_state->connected = true;
        m_state->detecting = true;
        emit m_state->deviceChanged();
        emit m_state->detectionChanged();
    }
}
void MainWindow::showFeedback(const QString &message, bool success) {
    m_lastMessage = message;
    m_toast->setText(message);
    m_toast->setStyleSheet(
        QString("background:%1;color:%2;border:1px solid %3;border-radius:9px;font-size:12px;")
            .arg(success ? "#18241B" : "#32191E", success ? "#D4EED8" : "#FFB4C0",
                 success ? "#315A3B" : "#803047"));
    m_toast->setFixedWidth(qMin(660, width() - 260));
    m_toast->adjustSize();
    m_toast->move(width() - m_toast->width() - 20, height() - m_toast->height() - 20);
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start(6000);
}
void MainWindow::resizeEvent(QResizeEvent *e) {
    QMainWindow::resizeEvent(e);
    if (m_toast && m_toast->isVisible())
        m_toast->move(width() - m_toast->width() - 20, height() - m_toast->height() - 20);
}
void MainWindow::closeEvent(QCloseEvent *event) {
    auto page = findChild<RealtimePage *>();
    if (!m_archiveRecording.isEmpty() || page->recordingPending()) {
        auto camera = page->camera;
        QEventLoop finished;
        auto connection = connect(camera, &CameraStream::recordingChanged, &finished, [&](const QJsonObject &e) {
            if (e["state"] != "started") finished.quit();
        });
        camera->stopRecording();
        QTimer::singleShot(15000, &finished, &QEventLoop::quit);
        finished.exec();
        disconnect(connection);
        if (!m_archiveRecording.isEmpty() || page->recordingPending()) {
            showFeedback("录像尚未结束，请稍后再次关闭。", false);
            event->ignore(); return;
        }
    }
    if (m_sessions->settlingRecordings()) {
        QEventLoop grace;
        QTimer::singleShot(600, &grace, &QEventLoop::quit);
        grace.exec();
    }
    m_posePipeline->stop();
    findChild<RealtimePage *>()->camera->stop();
    m_sessions->flushRecordings();
    m_detection->stop();
    QMainWindow::closeEvent(event);
}
