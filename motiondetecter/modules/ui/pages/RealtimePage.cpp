#include "RealtimePage.h"
#include "modules/ui/ExerciseDisplay.h"
#include "modules/ui/adapters/PoseSampleReader.h"
#include "modules/ui/theme/Theme.h"
#include "modules/ui/widgets/Controls.h"
#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QProgressBar>
#include <QInputDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>
#include <QNetworkInterface>
#include <QSignalBlocker>
#include <QScrollArea>
#include <utility>
namespace ui {
namespace {
constexpr int localVideoSource = -5;
constexpr int networkCameraSource = -3;
constexpr int demoSource = -4;
}

RealtimePage::RealtimePage(AppState *s, DetectionController *controller,
                           RealtimeController *realtime, QWidget *parent)
    : QWidget(parent), m_state(s), m_realtime(realtime) {
    const bool testMode = qEnvironmentVariableIsSet("MOTIONDETECTER_TEST_MODE");
    m_sampleIndex = testMode ? -1 : -2;
    if (testMode) {
        QString sampleError;
        PoseSampleReader::readPoses(":/fixtures/pose.json", m_samples, sampleError);
    }
    setObjectName("page");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    auto body = new QHBoxLayout;
    body->setSpacing(14);
    auto preview = new CardWidget({}, this, 10);
    preview->setProperty("surface", "video");
    preview->body->setSpacing(9);
    video = new VideoView;
    video->setObjectName("realtimeVideo");
    video->setCameraMode(!testMode);
    preview->body->addWidget(video, 1);
    body->addWidget(preview, 1);
    auto panel = new QScrollArea;
    panel->setWidgetResizable(true);
    panel->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    panel->setFixedWidth(264);
    auto right = new QWidget;
    auto col = new QVBoxLayout(right);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(10);
    auto angles = new CardWidget("关节角度实时值", right, 14);
    angles->body->setSpacing(4);
    auto p = VideoView::referencePose();
    for (auto j : {core::JointAngle::LeftHip, core::JointAngle::RightHip, core::JointAngle::Trunk,
                   core::JointAngle::LeftShoulder, core::JointAngle::LeftKnee}) {
        auto v =
            label(QString::number(p.angle(j), 'f', j == core::JointAngle::Trunk ? 1 : 0) + "°");
        v->setStyleSheet(QString("font-family:'Menlo';font-size:12px;color:%1;")
                             .arg(j == core::JointAngle::LeftKnee ? Cyan.name() : "#F4F6F9"));
        m_angleValues.append({j, v});
        auto r = row(core::angleName(j) + (j == core::JointAngle::LeftKnee ? "（关注）" : ""), v);
        m_angleLabels.append(r->findChild<QLabel *>());
        angles->body->addWidget(r);
    }
    auto bar = m_kneeProgress = new QProgressBar;
    bar->setObjectName("realtimeKneeProgress");
    bar->setRange(0, 180);
    bar->setValue(87);
    bar->setTextVisible(false);
    bar->setFixedHeight(4);
    bar->setProperty("role", "data");
    angles->body->addWidget(bar);
    auto params = new CardWidget("检测参数", right, 14);
    m_useOnnx = new QCheckBox("启用 ONNX 姿态识别");
    m_useOnnx->setObjectName("captureOnnx");
    m_useOnnx->setChecked(true);
    m_useOnnx->setToolTip("开始采集前准备模型；关闭时仅查看画面");
    params->body->addWidget(m_useOnnx);
    params->body->setSpacing(5);
    m_confidence = label("");
    params->body->addWidget(row("置信度阈值", m_confidence));
    auto confidenceBar = m_confidenceProgress = new QProgressBar;
    confidenceBar->setRange(0, 100);
    confidenceBar->setTextVisible(false);
    confidenceBar->setFixedHeight(4);
    params->body->addWidget(confidenceBar);
    auto skeleton = new ToggleField("骨架叠加显示", true);
    skeleton->setObjectName("showSkeleton");
    auto angleSwitch = new ToggleField("关节角度标注", true);
    angleSwitch->setObjectName("showAngles");
    params->body->addWidget(row("骨架叠加显示", skeleton));
    params->body->addWidget(row("关节角度标注", angleSwitch));
    connect(skeleton, &QAbstractButton::toggled, this, [this](bool v) {
        m_state->showSkeleton = v;
        refresh();
    });
    connect(angleSwitch, &QAbstractButton::toggled, this, [this](bool v) {
        m_state->showAngles = v;
        refresh();
    });
    auto hint = new CardWidget("训练动作", right, 14);
    hint->setProperty("surface", "workout");
    hint->body->setSpacing(7);
    m_exercise = new QComboBox;
    m_exercise->setObjectName("liveExercise");
    m_exercise->setAccessibleName("训练动作");
    m_exercise->setToolTip("开始采集前选择训练动作");
    for (const auto exercise : {motion::Exercise::Squat, motion::Exercise::PushUp,
                                motion::Exercise::LungeLeft, motion::Exercise::LungeRight})
        m_exercise->addItem(motion::exerciseName(exercise), motion::exerciseId(exercise));
    hint->body->addWidget(m_exercise);
    m_repCount = label("累计次数：—");
    m_repCount->setObjectName("realtimeRepCount");
    m_repCount->setProperty("role", "count");
    hint->body->addWidget(m_repCount);
    auto h = m_hintTitle = label("动作提示");
    h->setObjectName("realtimeHintTitle");
    h->setStyleSheet("color:#FFC487;font-weight:600;");
    hint->body->addWidget(h);
    auto text = m_hintText = label("启动摄像头并加载姿态服务后，这里会显示实时动作提示。", true);
    text->setObjectName("realtimeHintText");
    text->setWordWrap(true);
    hint->body->addWidget(text);
    auto countRule = m_countRule = label("完整深蹲：左膝≥160° → ≤120° → ≥160°，周期至少0.5秒", true);
    countRule->setWordWrap(true);
    countRule->setObjectName("realtimeCountRule");
    hint->body->addWidget(countRule);
    col->addWidget(hint);
    col->addWidget(angles);
    col->addWidget(params);
    col->addStretch();
    panel->setWidget(right);
    body->addWidget(panel);
    root->addLayout(body, 1);
    auto controls = new QHBoxLayout;
    controls->setSpacing(8);
    m_detect = button("开始采集", "toggleDetection", "primary");
    m_record = button("录制本次", "toggleRecording");
    controls->addWidget(m_detect);
    controls->addWidget(m_record);
    auto source = m_source = new QComboBox;
    source->setObjectName("poseSampleSource");
    source->setAccessibleName("视频来源");
    if (testMode) {
        source->addItem("参考图标注", -1);
        QStringList states = {"站立", "蹲底", "起身"};
        for (int i = 0; i < m_samples.size(); i++) source->addItem("交接样例 · " + states.value(i), i);
        source->addItem("演示视频", demoSource);
    }
    source->addItem("电脑摄像头", -2);
    source->addItem("手机 / RTSP 摄像头", networkCameraSource);
    source->addItem("本地视频", localVideoSource);
    source->setCurrentIndex(source->findData(testMode ? -1 : -2));
    source->setAccessibleName("画面来源");
    controls->addWidget(source);
    m_replaceVideo = button("更换视频", "replaceLocalVideo");
    m_replaceVideo->hide();
    controls->addWidget(m_replaceVideo);
    connect(m_replaceVideo, &QPushButton::clicked, this, &RealtimePage::chooseVideoFile);
    connect(m_exercise, &QComboBox::currentIndexChanged, this, [this] {
        m_state->exercise = motion::exerciseFromId(m_exercise->currentData().toString().toStdString());
        emit m_state->exerciseChanged();
        refresh();
    });
    controls->addStretch();
    auto note = m_sourceNote = label(testMode ? "静态参考图" : "请选择视频来源并开始采集", true);
    note->setObjectName("realtimeSourceNote");
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    m_recordResult = new QLabel;
    m_recordResult->setObjectName("cameraRecordingResult");
    m_recordResult->setWordWrap(true);
    connect(m_recordResult, &QLabel::linkActivated, this, [this](const QString &url) {
        emit openRecordingRequested(QUrl(url).toLocalFile());
    });
    m_recordResult->hide();
    camera = new CameraStream(this);
    connect(realtime, &RealtimeController::poseAccepted, this, [this](const core::PoseResult &pose) {
        if (!m_recordingCamera || m_captureSession.isEmpty()) return;
        static const char *const keys[] = {"leftKnee","rightKnee","leftHip","rightHip","trunk",
            "leftElbow","rightElbow","leftShoulder","rightShoulder","neck","leftAnkle","rightAnkle"};
        static_assert(sizeof(keys)/sizeof(*keys) == core::kAngleCount);
        QJsonObject angles;
        for (int i = 0; i < core::kAngleCount; ++i) {
            const auto joint = static_cast<core::JointAngle>(i);
            if (pose.hasAngle(joint)) angles[keys[i]] = pose.angle(joint);
        }
        camera->submitAngles(m_captureSession,pose.frameId,pose.timestampMs,angles);
    });
    connect(camera, &CameraStream::frameReady, this, [this](const QImage &img, const QString &sid, qint64 id, qint64 ms) {
        m_captureSession = sid;
        if (!m_inferencePreview) {
            m_frameId = id;
            m_frameTime = ms;
            video->showCameraImage(img);
        }
        m_cameraFrame = true;
        if (!m_pendingRecordDirectory.isEmpty()) {
            const auto folder = std::exchange(m_pendingRecordDirectory, QString());
            m_recordPending = camera->startRecording(folder);
            if (!m_recordPending) {
                m_recordResult->setText("自动录像未启动，采集仍在进行。");
                m_recordResult->show();
            }
        }
        refreshRecordButton();
        setSourceNote(QString(m_inferencePreview ? "同帧姿态预览 · %1×%2" : "实时画面 · %1×%2")
                          .arg(img.width()).arg(img.height()));
    });
    connect(camera, &CameraStream::pairingReady, this, [this, note](const QImage &qr) {
        m_pairing = qr;
        video->showCameraImage(qr, true);
        note->setText("请用手机扫码");
    });
    connect(camera, &CameraStream::captureFailed, this, [this] {
        m_captureSession.clear();
        m_pendingRecordDirectory.clear();
        m_started = false;
        m_pairing = {};
        emit captureSourceChanged({});
        refresh();
    });
    connect(camera, &CameraStream::statusChanged, this, [this](const QString &message) {
        m_frameId = m_frameTime = -1;
        video->showCameraStatus(message);
        m_cameraFrame = false;
        refreshRecordButton();
        if (!m_pairing.isNull()) video->showCameraImage(m_pairing, true);
        setSourceNote(message);
    });
    connect(source, &QComboBox::currentIndexChanged, this, [this, source] {
        const int selected = source->currentData().toInt();
        if (selected != localVideoSource) switchSource(selected);
    });
    connect(source, &QComboBox::activated, this, [this, source](int index) {
        // activated is also emitted when the user reselects the current item.
        if (source->itemData(index).toInt() == localVideoSource) chooseVideoFile();
    });
    auto fit = button("", "videoFit");
    fit->setIcon(icon("expand"));
    fit->setToolTip("切换完整画面 / 填满裁剪");
    fit->setCheckable(true);
    fit->setFixedWidth(34);
    fit->setAccessibleName("切换完整画面或裁剪");
    connect(fit, &QPushButton::toggled, video, [this](bool v) { video->setCover(!v); });
    controls->addWidget(fit);
    preview->body->addLayout(controls);
    preview->body->addWidget(note);
    preview->body->addWidget(m_recordResult);
    connect(m_detect, &QPushButton::clicked, this, [this, controller] {
        if (m_sampleIndex < -1) toggleCamera();
        else controller->toggleDetection();
    });
    connect(m_record, &QPushButton::clicked, this, [this, controller] {
        if (m_sampleIndex >= -1) { controller->toggleRecording(); return; }
        if (m_started || m_preparingCapture || m_recordingCamera || m_recordPending) return;
        if (!m_recordDirectory.isEmpty()) {
            m_recordDirectory.clear();
        } else {
            const auto dir = QFileDialog::getExistingDirectory(this, "选择本次录像保存目录",
                m_state->config.storagePath.isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)
                    : m_state->config.storagePath);
            if (!dir.isEmpty()) {
                QTemporaryFile probe(QDir(dir).filePath(".motionDetecter-write-XXXXXX"));
                if (probe.open()) {
                    m_recordDirectory = dir;
                    m_recordResult->clear();
                    m_recordResult->hide();
                } else {
                    m_recordResult->setText("无法写入所选目录，请重新选择录像保存目录。");
                    m_recordResult->show();
                }
            }
        }
        refreshRecordButton();
    });
    connect(camera, &CameraStream::recordingChanged, this, [this](const QJsonObject &r) {
        const auto state = r["state"].toString();
        if (state == "exited" && !m_recordingCamera && !m_recordPending) return;
        m_recordPending = false;
        m_recordingCamera = state == "started";
        if (state == "finished") {
            QString file = r["path"].toString();
            QString href = QString::fromLatin1(QUrl::fromLocalFile(file).toEncoded()).toHtmlEscaped();
            QString caption = r["endReason"] == "encoder_overload" ? "编码繁忙，打开已保存片段" : "打开录像";
            m_recordResult->setText(QString("<a href=\"%1\">%2</a>").arg(href, caption));
            m_recordResult->setToolTip(file);
        } else if (state != "started") {
            m_recordResult->setText("录像失败：" + r["message"].toString("录像进程已退出").toHtmlEscaped());
        }
        m_recordResult->setVisible(m_sampleIndex < -1 && !m_recordResult->text().isEmpty());
        refresh();
    });
    connect(s, &AppState::deviceChanged, this, &RealtimePage::refresh);
    connect(s, &AppState::detectionChanged, this, &RealtimePage::refresh);
    connect(s, &AppState::configChanged, this, [this, confidenceBar] {
        applyCaptureSettings();
        refresh();
        confidenceBar->setValue(qRound(m_state->config.confidence * 100));
    });
    confidenceBar->setValue(qRound(s->config.confidence * 100));
    connect(realtime, &RealtimeController::changed, this, &RealtimePage::refresh);
    refresh();
}
void RealtimePage::refreshRecordButton() {
    if (m_sampleIndex >= -1) return;
    m_record->setCheckable(true);
    m_record->setChecked(!m_recordDirectory.isEmpty() || !m_pendingRecordDirectory.isEmpty() ||
                         m_recordPending || m_recordingCamera);
    m_record->setText(m_recordPending ? "正在启动录像…" : m_recordingCamera ? "正在录像" :
                      m_record->isChecked() ? "已选录制" : "录制本次");
    m_record->setEnabled(!m_started && !m_preparingCapture && !m_recordPending && !m_recordingCamera);
    const auto directory = m_recordDirectory.isEmpty() ? m_pendingRecordDirectory : m_recordDirectory;
    m_record->setToolTip(directory.isEmpty() ? "开始采集前选择是否录制本次，并确认目录" : directory);
}
void RealtimePage::setInferencePreview(bool enabled) {
    m_inferencePreview = enabled;
    if (!enabled) video->setPose({});
}
void RealtimePage::presentPoseFrame(const QImage &image, const QString &session, qint64 id, qint64 ms) {
    if (!m_inferencePreview || session != m_captureSession || !cameraSelected()) return;
    m_frameId = id;
    m_frameTime = ms;
    video->showCameraImage(image);
}
void RealtimePage::connectCamera(bool phone, int deviceIndex) {
    if (!m_source->isEnabled()) return;
    if (!phone && deviceIndex != m_pcIndex) {
        if (m_sampleIndex == -2) disconnectCamera();
        m_pcIndex = deviceIndex;
    }
    int index = m_source->findData(phone ? networkCameraSource : -2);
    if (index < 0) return;
    if (m_source->currentIndex() != index) m_source->setCurrentIndex(index);
    startCapture(m_useOnnx->isChecked());
}
bool RealtimePage::openVideoFile(const QString &path, bool useOnnx) {
    if (!selectVideoFile(path)) return false;
    startCapture(useOnnx);
    return m_preparingCapture || m_started;
}
bool RealtimePage::selectVideoFile(const QString &path) {
    const QFileInfo file(path);
    if (!file.isFile() || m_recordPending || m_recordingCamera) return false;
    m_videoPath = file.absoluteFilePath();
    {
        QSignalBlocker block(m_source);
        m_source->setCurrentIndex(m_source->findData(localVideoSource));
    }
    switchSource(localVideoSource);
    return true;
}
void RealtimePage::chooseVideoFile() {
    const auto directory = m_videoPath.isEmpty() ? QString() : QFileInfo(m_videoPath).absolutePath();
    const auto path = QFileDialog::getOpenFileName(this, "选择待识别的视频", directory,
                                                   "视频 (*.mp4 *.mov *.avi *.mkv)");
    if (!path.isEmpty() && selectVideoFile(path)) return;
    QSignalBlocker block(m_source);
    m_source->setCurrentIndex(m_source->findData(m_sampleIndex));
}
void RealtimePage::switchSource(int source) {
    const bool live = source < -1;
    const bool localVideo = source == localVideoSource;
    const bool replacingLocalVideo = localVideo && m_sampleIndex == localVideoSource;
    emit sourceChangeRequested(live);
    camera->stop();
    emit captureSourceChanged({});
    m_started = false;
    m_preparingCapture = false;
    m_pendingRecordDirectory.clear();
    m_pairing = {};
    m_captureSession.clear();
    m_frameId = m_frameTime = -1;
    m_sampleIndex = source;
    m_replaceVideo->setVisible(localVideo);
    if (localVideo || source == networkCameraSource)
        findChild<QPushButton *>("videoFit")->setChecked(true);
    video->setCameraMode(live);
    m_cameraFrame = false;
    m_recordResult->setVisible(live && !m_recordResult->text().isEmpty());
    m_sourceNote->setToolTip(localVideo ? m_videoPath : QString());
    if (localVideo) video->showCameraStatus("视频已选好，点击“开始采集”播放");
    setSourceNote(live ? "等待开始采集" : "姿态样例");
    if (!replacingLocalVideo) emit cameraModeChanged(live);
    refresh();
    if (source == demoSource) startCapture(false);
}
void RealtimePage::setSourceNote(const QString &status) {
    m_sourceNote->setText(m_sampleIndex == localVideoSource
                             ? QString("%1 · %2").arg(QFileInfo(m_videoPath).fileName(), status)
                             : status);
}
void RealtimePage::disconnectCamera() {
    if (cameraSelected() && (m_started || m_preparingCapture)) toggleCamera();
}
void RealtimePage::selectPoseOnly() {
    // The caller already loaded the next replay; don't clear it as a user source switch.
    QSignalBlocker block(this);
    if (cameraSelected()) m_source->setCurrentIndex(0);
}
void RealtimePage::toggleCamera() {
    if (m_started || m_preparingCapture) {
        m_preparingCapture = false;
        m_pendingRecordDirectory.clear();
        camera->stop();
        m_pairing = {};
        m_started = false;
        emit camera->statusChanged("已停止采集");
        emit captureSourceChanged({});
        refresh();
    } else {
        startCapture(m_sampleIndex != demoSource && m_useOnnx->isChecked());
    }
}
void RealtimePage::startCapture(bool useOnnx) {
    if (m_started || m_preparingCapture || m_recordPending || m_recordingCamera) return;
    if (m_sampleIndex == localVideoSource && !QFileInfo(m_videoPath).isFile()) {
        setSourceNote("请先选择可读取的本地视频。");
        return;
    }
    if (!useOnnx) {
        if (m_sampleIndex != demoSource) emit previewOnlyRequested();
        startCamera();
        return;
    }
    m_preparingCapture = true;
    setSourceNote("正在准备 ONNX 姿态模型…");
    refresh();
    emit capturePreparationRequested();
}
void RealtimePage::finishCapturePreparation(bool ready) {
    if (!m_preparingCapture) return;
    m_preparingCapture = false;
    if (ready) startCamera();
    else {
        setSourceNote("ONNX 未就绪，请检查检测配置。关闭姿态识别后可仅预览。");
        refresh();
    }
}
void RealtimePage::startCamera() {
    QString deviceId = m_sampleIndex == localVideoSource
                           ? QUrl::fromLocalFile(m_videoPath).toString(QUrl::FullyEncoded)
                           : m_sampleIndex == demoSource ? "demo" : QString("usb:%1").arg(m_pcIndex);
    const bool rtsp = m_sampleIndex == networkCameraSource && m_state->config.networkProtocol == "RTSP";
    if (rtsp) {
        bool ok = false;
        const QString address = QInputDialog::getText(window(),"连接网络摄像头","摄像头的 RTSP 地址",
                                                     QLineEdit::Normal,{},&ok).trimmed();
        if (!ok || address.isEmpty()) { refresh(); return; }
        const QUrl url(address,QUrl::StrictMode);
        if (url.scheme()!="rtsp" || !url.isValid() || url.host().isEmpty()) {
            emit camera->statusChanged("请输入完整的 rtsp:// 摄像头地址");
            refresh();
            return;
        }
        deviceId = address;
    } else if (m_sampleIndex == networkCameraSource) {
        QStringList addresses;
        for (const auto &a : QNetworkInterface::allAddresses())
            if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback())
                addresses.append(a.toString());
        bool ok = false;
        m_phoneHost = QInputDialog::getItem(window(), "手机扫码", "手机可访问的电脑 Wi-Fi 地址",
                                            addresses, qMax(0, addresses.indexOf(m_phoneHost)), true, &ok);
        if (!ok || m_phoneHost.isEmpty()) { refresh(); return; }
        deviceId = "phone:"+m_phoneHost;
    }
    m_started = true;
    m_pendingRecordDirectory = std::exchange(m_recordDirectory, QString());
    applyCaptureSettings();
    emit captureSourceChanged(m_sampleIndex == localVideoSource ? "本地视频" : rtsp ? "RTSP 网络摄像头" : m_sampleIndex == networkCameraSource ? "手机摄像头" : "电脑摄像头");
    if (!camera->connectDevice(deviceId)) {
        m_started = false;
        emit captureSourceChanged({});
        emit camera->statusChanged("无法打开所选的采集来源");
    } else if (!camera->startStream()) {
        m_started = false;
    }
    if (!m_started) m_pendingRecordDirectory.clear();
    refresh();
}
void RealtimePage::applyCaptureSettings() {
    const auto &config = m_state->config;
    const auto parts = config.resolution.split(QChar(0x00d7));
    const int networkIndex = m_source->findData(networkCameraSource);
    if (networkIndex >= 0) m_source->setItemText(networkIndex, config.networkProtocol=="RTSP" ? "RTSP 摄像头" : "手机扫码");
    camera->setCaptureSettings(QSize(parts.value(0).trimmed().toInt(),parts.value(1).trimmed().toInt()),
                               config.fps,config.adaptiveQuality);
}
void RealtimePage::refresh() {
    const bool live = m_realtime->enabled();
    const bool capture = cameraSelected();
    const auto exercise = m_state->exercise;
    const bool pushUp = exercise == motion::Exercise::PushUp;
    const bool lunge = motion::isLunge(exercise);
    const bool captureLocked = m_preparingCapture || (m_started && m_sampleIndex != demoSource);
    if (m_state->captureSettingsLocked != captureLocked) {
        m_state->captureSettingsLocked = captureLocked;
        emit m_state->captureSettingsLockChanged();
    }
    m_useOnnx->setEnabled(!m_started && !m_preparingCapture && !m_recordPending && !m_recordingCamera);
    m_exercise->setEnabled(!m_started && !m_preparingCapture && !m_realtime->active() &&
                           !m_recordPending && !m_recordingCamera);
    const auto primary = primaryExerciseAngle(exercise);
    const auto companion = pushUp || lunge ? secondaryExerciseAngle(exercise) : core::JointAngle::RightHip;
    const core::JointAngle channels[] = {core::JointAngle::LeftHip,
        companion,
        core::JointAngle::Trunk, core::JointAngle::LeftShoulder, primary};
    for (int i = 0; i < m_angleValues.size(); ++i) {
        m_angleValues[i].first = channels[i];
        m_angleLabels[i]->setText(core::angleName(channels[i]) + (i == 4 ? "（关注）" : ""));
    }
    if (lunge) {
        m_angleLabels[1]->setText(secondaryExerciseLabel(exercise));
        m_angleLabels[4]->setText(primaryExerciseLabel(exercise));
    }
    video->setFocusAngles(primary, companion);
    m_countRule->setText(lunge
        ? QString("保持两脚前后固定。前膝≥%1° → ≤%2° → ≥%1°，最低点后膝≤%3°，周期至少0.5秒")
              .arg(motion::lungeTopDeg).arg(motion::lungeBottomDeg).arg(motion::lungeRearBottomDeg)
        : pushUp
        ? QString("左侧朝向镜头。左肘≥%1° → ≤%2° → ≥%1°，周期至少0.5秒")
              .arg(motion::pushUpTopDeg).arg(motion::pushUpBottomDeg)
        : "完整深蹲：左膝≥160° → ≤120° → ≥160°，周期至少0.5秒");
    m_kneeProgress->setVisible(!capture || live);
    if (capture) {
        m_source->setEnabled(!m_recordPending && !m_recordingCamera);
        m_replaceVideo->setEnabled(!m_recordPending && !m_recordingCamera);
        refreshRecordButton();
        for (const auto &pair : m_angleValues) pair.second->setText("—");
        m_detect->setText(m_preparingCapture ? "取消启动" : m_started ? "停止采集" : "开始采集");
        m_detect->setEnabled(m_preparingCapture || m_started || (!m_recordPending && !m_recordingCamera));
        m_confidence->setText(QString::number(m_state->config.confidence, 'f', 2));
        video->setMirror(m_state->config.mirror);
        if (!live) {
            m_hintTitle->setStyleSheet("color:#FFC487;font-weight:600;");
            m_hintText->setText("开始采集后显示动作阶段。");
            m_repCount->setText("累计次数：—");
            return;
        }
    }
    core::PoseResult pose = m_sampleIndex >= 0 && m_sampleIndex < m_samples.size()
                                ? m_samples[m_sampleIndex]
                                : VideoView::referencePose();
    if (live)
        pose = m_realtime->pose();
    if (!live) {
        for (int i = 0; i < pose.keypoints.size(); i++) {
            QString name = core::keypointName(i);
            if (QStringList{"左肩", "右肩", "左肘", "右肘", "左腕", "右腕", "左髋", "右髋", "左膝",
                            "右膝", "左踝", "右踝"}
                    .contains(name) &&
                !m_state->config.enabledPoints.contains(name))
                pose.keypoints[i].valid = false;
        }
        const QVector<QVector<int>> deps = {{23, 25, 27},        {24, 26, 28},     {11, 23, 25},
                                            {12, 24, 26},        {11, 12, 23, 24}, {11, 13, 15},
                                            {12, 14, 16},        {13, 11, 23},     {14, 12, 24},
                                            {0, 11, 12, 23, 24}, {25, 27, 31},     {26, 28, 32}};
        for (int i = 0; i < deps.size(); i++)
            for (int kp : deps[i])
                if (!pose.hasKeypoint(kp))
                    pose.validAngles &= ~(1u << i);
    } // Live angles retain the producer's validity; preview masks apply only to samples.
    const bool primaryValid = pose.hasAngle(primary);
    m_kneeProgress->setValue(primaryValid ? qRound(pose.angle(primary)) : 0);
    m_kneeProgress->setEnabled(primaryValid);
    const bool sameFrame = m_cameraFrame && m_frameId == pose.frameId && m_frameTime == pose.timestampMs;
    video->setPose(!capture || sameFrame ? pose : core::PoseResult{});
    video->setReferenceImageEnabled(!live && m_sampleIndex < 0);
    video->setSourceNote(live ? m_realtime->sourceName() + " · 无对应视频帧" : QString());
    for (auto pair : m_angleValues)
        pair.second->setText(pose.hasAngle(pair.first)
                                 ? QString::number(pose.angle(pair.first), 'f',
                                                   pair.first == core::JointAngle::Trunk ? 1 : 0) +
                                       "°"
                                 : "—");
    video->setAvailable(m_state->connected && m_state->detecting);
    video->setOverlay(m_state->showSkeleton, m_state->showAngles);
    video->setMirror(m_state->config.mirror);
    if (live) {
        const auto &r = m_realtime->result();
        m_hintTitle->setText("动作提示");
        m_hintText->setText(QString::fromStdString(r.message));
        m_hintText->setTextFormat(Qt::PlainText);
        m_repCount->setText(QString("累计次数：%1").arg(qulonglong(r.completedReps)));
        const bool warning = r.code == motion::RealtimeHintCode::DataLost ||
                             r.code == motion::RealtimeHintCode::InvalidInput;
        m_hintTitle->setStyleSheet(warning ? "color:#FFC487;font-weight:600;"
                                          : "color:#8FE0AD;font-weight:600;");
        if (!capture) m_sourceNote->setText(m_realtime->sourceName());
    }
    if (capture) return;
    m_record->setCheckable(false);
    m_detect->setText(live ? (m_state->detecting ? "停止检测" : "开始检测")
                           : (m_state->detecting ? "停止样例" : "开始样例检测"));
    m_detect->setEnabled(m_state->connected);
    m_record->setText(m_state->recording ? "停止样例录制" : "开始样例录制");
    m_record->setEnabled(!live && m_state->connected && m_state->detecting);
    if (live) {
        m_record->setText("视频录制未接入");
        m_record->setToolTip("当前只接入姿态与实时提示，不生成视频或录制会话");
    }
    m_source->setEnabled(true);
    m_confidenceProgress->setVisible(!live);
    m_record->setProperty("variant", m_state->recording ? "danger" : "");
    polish(m_record);
    m_confidence->setText(live ? "由姿态源配置" : QString::number(m_state->config.confidence, 'f', 2));
}
} // namespace ui
