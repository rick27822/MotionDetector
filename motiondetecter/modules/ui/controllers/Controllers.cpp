#include "Controllers.h"
#include "modules/ui/ExerciseDisplay.h"
#include "modules/ui/adapters/OfflineAnalysisAdapter.h"
#include "modules/ui/adapters/PoseSampleReader.h"
#include "modules/ui/adapters/SessionDataService.h"
#include "../../../../modules/analysis/FullPoseAdapter.h"
#include "../../../../modules/analysis/ConfigStore.h"
#include "../../../../modules/analysis/SessionObservations.h"
#include "../../../../modules/analysis/ActionScoring.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <limits>
namespace ui {
QJsonObject UiConfig::toJson() const {
    return {{"schemaVersion", 1},
            {"confidence", confidence},
            {"smoothing", smoothing},
            {"interpolate", interpolate},
            {"nose", nose},
            {"mirror", mirror},
            {"adaptiveQuality", adaptiveQuality},
            {"networkProtocol", networkProtocol},
            {"resolution", resolution},
            {"fps", fps},
            {"threads", threads},
            {"storagePath", storagePath},
            {"poseModelPath", poseModelPath}, {"poseRuntimePath", poseRuntimePath},
            {"aiApiKey", aiApiKey}, {"aiBaseUrl", aiBaseUrl}, {"aiModel", aiModel},
            {"enabledPoints", QJsonArray::fromStringList(enabledPoints)}};
}
bool UiConfig::fromJson(const QJsonObject &o, UiConfig &out, QString &error) {
    if (o.value("schemaVersion").toInt() != 1) {
        error = "不支持的配置版本";
        return false;
    }
    UiConfig c;
    for (const char *key : {"poseModelPath", "poseRuntimePath"}) {
        if (o.contains(QLatin1String(key)) && !o.value(QLatin1String(key)).isString()) {
            error = "模型或运行库路径格式无效"; return false;
        }
    }
    c.confidence = float(o.value("confidence").toDouble(-1));
    c.smoothing = float(o.value("smoothing").toDouble(-1));
    c.interpolate = o.value("interpolate").toBool(true);
    c.nose = o.value("nose").toBool(false);
    c.mirror = o.value("mirror").toBool(false);
    c.adaptiveQuality = o.value("adaptiveQuality").toBool(true);
    c.networkProtocol = o.value("networkProtocol").toString("WebRTC");
    if (c.networkProtocol != "WebRTC" && c.networkProtocol != "RTSP") {
        error = "网络摄像头协议无效";
        return false;
    }
    c.resolution = o.value("resolution").toString();
    c.fps = o.value("fps").toInt();
    c.threads = o.value("threads").toInt();
    c.storagePath = o.value("storagePath").toString();
    c.poseModelPath = o.value("poseModelPath").toString();
    c.poseRuntimePath = o.value("poseRuntimePath").toString();
    if ((o.contains("aiApiKey") && !o.value("aiApiKey").isString()) ||
        (o.contains("aiBaseUrl") && !o.value("aiBaseUrl").isString()) ||
        (o.contains("aiModel") && !o.value("aiModel").isString())) {
        error = "AI 配置字段格式无效";
        return false;
    }
    c.aiApiKey = o.value("aiApiKey").toString();
    c.aiBaseUrl = o.value("aiBaseUrl").toString("https://api.openai.com/v1").trimmed();
    c.aiModel = o.value("aiModel").toString("gpt-4o-mini").trimmed();
    if (c.aiBaseUrl.isEmpty()) c.aiBaseUrl = "https://api.openai.com/v1";
    if (c.aiModel.isEmpty()) c.aiModel = "gpt-4o-mini";
    c.enabledPoints.clear();
    for (auto v : o.value("enabledPoints").toArray())
        c.enabledPoints.append(v.toString());
    if (!std::isfinite(c.confidence) || !std::isfinite(c.smoothing) || c.confidence < 0 ||
        c.confidence > 1 || c.smoothing < .05f || c.smoothing > 1 ||
        !QStringList{"1920 × 1080", "1280 × 720", "640 × 480"}.contains(c.resolution) ||
        !QList<int>{15, 25, 30, 60}.contains(c.fps) || c.threads < 1 || c.threads > 16 ||
        c.storagePath.isEmpty()) {
        error = "配置值无效，原配置已保留";
        return false;
    }
    const QStringList allowed = {"左肩", "右肩", "左肘", "右肘", "左腕", "右腕",
                                 "左髋", "右髋", "左膝", "右膝", "左踝", "右踝"};
    for (const auto &p : c.enabledPoints)
        if (!allowed.contains(p)) {
            error = "未知关键点";
            return false;
        }
    c.enabledPoints.removeDuplicates();
    out = c;
    error.clear();
    return true;
}
namespace {
QJsonObject storedUiConfig(const UiConfig &c) {
    const auto dimensions = c.resolution.split(" × ");
    quint64 mask = 0;
    for (int i=0; i<core::kKeypointCount; ++i)
        if (i <= 10 ? (i != core::kpNose || c.nose) : c.enabledPoints.contains(core::keypointName(i))) mask |= 1ull << i;
    return {{"ui", c.toJson()},
        {"pose", QJsonObject{{"model", "YOLOv8Pose"}, {"confidenceThreshold", c.confidence},
            {"modelPath", c.poseModelPath}, {"runtimePath", c.poseRuntimePath},
            {"smoothingAlpha", c.smoothing}, {"interpolateMissing", c.interpolate}, {"enableNose", c.nose},
            {"threads", c.threads}, {"useGpu", false}, {"inputWidth", 640}, {"inputHeight", 640},
            {"keypointPreset", 17}, {"keypointMask", QString::number(mask)}}},
        {"capture", QJsonObject{{"width", dimensions.value(0).toInt()}, {"height", dimensions.value(1).toInt()},
            {"fps", c.fps}, {"mirror", c.mirror}, {"networkProtocol", c.networkProtocol}, {"adaptiveQuality", c.adaptiveQuality}}},
        {"settings", QJsonObject{{"savePath", c.storagePath}}}};
}
bool restoredUiConfig(const QJsonObject &document, UiConfig &c, QString &error) {
    if (document.contains("ui") && !UiConfig::fromJson(document["ui"].toObject(), c, error)) return false;
    const auto p = document["pose"].toObject(), capture = document["capture"].toObject();
    c.confidence = float(p["confidenceThreshold"].toDouble());
    c.smoothing = float(p["smoothingAlpha"].toDouble()); c.threads = p["threads"].toInt();
    c.interpolate = p["interpolateMissing"].toBool(); c.nose = p["enableNose"].toBool();
    c.resolution = QString("%1 × %2").arg(capture["width"].toInt()).arg(capture["height"].toInt());
    c.fps = capture["fps"].toInt(); c.mirror = capture["mirror"].toBool();
    c.networkProtocol = capture["networkProtocol"].toString(c.networkProtocol);
    c.adaptiveQuality = capture["adaptiveQuality"].toBool(c.adaptiveQuality);
    c.storagePath = document["settings"].toObject()["savePath"].toString();
    c.poseModelPath = p["modelPath"].toString(c.poseModelPath);
    c.poseRuntimePath = p["runtimePath"].toString(c.poseRuntimePath);
    const auto mask = p["keypointMask"].toString().toULongLong(nullptr, 0);
    c.enabledPoints.clear();
    for (int i=11; i<core::kKeypointCount; ++i)
        if ((mask & (1ull << i)) && !core::keypointName(i).isEmpty()) c.enabledPoints.append(core::keypointName(i));
    // UI deliberately supports a smaller set than the storage schema. Unsupported
    // values surface an error and preserve the file rather than silently clamping it.
    UiConfig checked;
    return UiConfig::fromJson(c.toJson(), checked, error);
}
}
SettingsController::SettingsController(AppState *s, QString d, QObject *p)
    : QObject(p), m_state(s), m_directory(std::move(d)) {
    m_state->config.storagePath = m_directory + "/demo-sessions";
    motion::ConfigStore store(m_directory);
    QJsonObject document;
    const auto loaded = store.load(document);
    if (loaded.ok()) {
        auto config = m_state->config;
        if (restoredUiConfig(document, config, m_error)) m_state->config = config;
        return;
    }
    if (loaded.status != motion::ConfigStatus::NotFound) { m_error = loaded.message; return; }
    QFile legacy(m_directory + "/ui-config.json");
    if (!legacy.exists()) return;
    if (!legacy.open(QFile::ReadOnly)) { m_error = legacy.errorString(); return; }
    QJsonParseError error;
    const auto old = QJsonDocument::fromJson(legacy.readAll(), &error);
    UiConfig config;
    if (error.error != QJsonParseError::NoError || !UiConfig::fromJson(old.object(), config, m_error)) {
        if (m_error.isEmpty()) m_error = "原UI配置损坏，文件已保留";
        return;
    }
    m_state->config = config;
    const auto migrated = store.update(storedUiConfig(config));
    if (!migrated.ok()) m_error = "原设置已读取，但迁移失败：" + migrated.message;
}
QString SettingsController::configFile() const {
    return motion::ConfigStore(m_directory).configPath();
}
bool SettingsController::apply(const UiConfig &config) {
    UiConfig validated;
    QString err;
    if (!UiConfig::fromJson(config.toJson(), validated, err)) {
        m_error = err;
        emit feedback(err, false);
        return false;
    }
    if (m_state->recording || m_state->captureRecording) {
        m_error = "请先结束录像，再修改配置";
        emit feedback(m_error, false);
        return false;
    }
    if (m_state->captureSettingsLocked && !validated.samePoseSettings(m_state->config)) {
        m_error = "请先停止采集，再修改姿态模型或检测参数";
        emit feedback(m_error, false);
        return false;
    }
    if (m_fail) {
        m_error = "模拟保存失败：配置未改变";
        emit feedback(m_error, false);
        return false;
    }
    const auto saved = motion::ConfigStore(m_directory).update(storedUiConfig(validated));
    if (!saved.ok()) {
        m_error = saved.message;
        emit feedback("配置保存失败：" + m_error, false);
        return false;
    }
    m_state->config = validated;
    m_error.clear();
    emit m_state->configChanged();
    emit feedback("配置已保存。采集实测值可在设备连接页查看。", true);
    return true;
}
DeviceController::DeviceController(AppState *s, QObject *p) : QObject(p), m_state(s) {}
void DeviceController::connectDevice(const QString &id) {
    if (m_state->realtimeInput) {
        emit feedback("当前姿态输入由主程序管理，请重新绑定输入源", false);
        return;
    }
    if (m_busy)
        return;
    if (id != "iphone" && id != "xiaomi") {
        emit feedback("该样例设备离线", false);
        return;
    }
    m_busy = true;
    emit busyChanged(true);
    int generation = ++m_generation;
    QTimer::singleShot(450, this, [this, id, generation] {
        if (generation != m_generation)
            return;
        m_busy = false;
        emit busyChanged(false);
        if (m_fail) {
            emit feedback("模拟连接失败，请重试", false);
            return;
        }
        m_state->deviceId = id;
        m_state->deviceName = id == "iphone" ? "iPhone 15 Pro" : "Xiaomi 14 Ultra";
        m_state->connected = true;
        emit m_state->deviceChanged();
        emit feedback("样例设备已连接；未连接真实手机", true);
    });
}
void DeviceController::disconnectDevice() {
    ++m_generation;
    m_busy = false;
    emit busyChanged(false);
    m_state->connected = false;
    m_state->detecting = false;
    emit m_state->deviceChanged();
    emit m_state->detectionChanged();
    emit feedback("样例设备已断开", true);
}
void DeviceController::refresh() {
    if (m_busy)
        return;
    m_busy = true;
    emit busyChanged(true);
    int g = ++m_generation;
    QTimer::singleShot(350, this, [this, g] {
        if (g != m_generation)
            return;
        m_busy = false;
        emit busyChanged(false);
        emit feedback("样例设备列表已刷新：2 台在线，1 台离线", true);
    });
}
DetectionController::DetectionController(AppState *s, QObject *p) : QObject(p), m_state(s) {
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, [this] { emit elapsedChanged(recordingMs()); });
}
void DetectionController::toggleDetection() {
    if (!m_state->connected) {
        emit feedback(m_realtimeMode ? "请先重新绑定姿态输入" : "请先在设备连接页连接样例设备", false);
        return;
    }
    if (m_state->detecting) {
        stop();
        return;
    }
    m_state->detecting = true;
    emit m_state->detectionChanged();
    emit feedback(m_realtimeMode ? "实时提示已开始，等待姿态输入"
                                : "样例展示已开始：静态参考图与人工标注，不运行真实推理", true);
}
void DetectionController::stop() {
    if (m_state->recording)
        toggleRecording();
    m_state->detecting = false;
    emit m_state->detectionChanged();
}
void DetectionController::toggleRecording() {
    if (m_realtimeMode) {
        emit feedback("当前仅联调实时提示，真实视频录制服务尚未接入", false);
        return;
    }
    if (m_state->recording) {
        auto duration = qMax<qint64>(1, recordingMs());
        m_state->recording = false;
        m_tick.stop();
        emit m_state->detectionChanged();
        emit sampleRecorded(duration);
        emit feedback("样例会话已保存（角度数据，无 MP4 视频）", true);
        return;
    }
    if (!m_state->connected || !m_state->detecting) {
        emit feedback("请先连接样例设备并开始样例检测", false);
        return;
    }
    if (m_fail) {
        emit feedback("模拟录制启动失败，未创建会话", false);
        return;
    }
    m_state->recording = true;
    m_clock.start();
    m_tick.start();
    emit m_state->detectionChanged();
    emit elapsedChanged(0);
}
qint64 DetectionController::recordingMs() const {
    return m_state->recording && m_clock.isValid() ? m_clock.elapsed() : 0;
}
SessionController::SessionController(AppState *s, QString d, QObject *p)
    : QObject(p), m_state(s), m_directory(std::move(d)) {
    m_data = new SessionDataService(m_directory, this);
    connect(m_data, &SessionDataService::listed, this, [this](const QJsonArray &items, const QString &error) {
        m_historyReady = true;
        if (!error.isEmpty()) {
            m_loadError = error;
            emit feedback("历史会话读取失败：" + error, false);
            return;
        }
        for (const auto &value : items) {
            const auto o = value.toObject();
            const auto id = o["id"].toString();
            bool found = false;
            for (const auto &s : m_state->sessions) if (s.id == id) found = true;
            if (found) continue;
            DemoSession s;
            s.id = id; s.name = o["name"].toString(); s.date = o["startedAtUtc"].toString();
            s.status = "已归档 · 点击读取"; s.archived = true; s.loaded = false;
            s.synthetic = false; s.durationMs = 0;
            m_state->sessions.append(s);
        }
        emit m_state->sessionsChanged();
        if (m_selectionRequest == 0 && !items.isEmpty()) select(items.first().toObject()["id"].toString());
    });
    connect(m_data, &SessionDataService::loaded, this,
            [this](const QString &, quint64 request, const QJsonObject &document, const QString &error) {
        if (request != m_selectionRequest) return;
        if (!error.isEmpty()) { emit feedback("会话读取失败：" + error, false); return; }
        acceptDocument(document, true);
    });
    connect(m_data, &SessionDataService::imported, this, [this](quint64 request, const QJsonObject &document, const QString &error) {
        if (!error.isEmpty()) { emit feedback("录像归档失败，原视频仍保留：" + error, false); return; }
        acceptDocument(document, request == m_selectionRequest);
        emit archiveImported(document["id"].toString());
        emit feedback("录像已归档，可在回放和分析页查看，重启后仍可读取。", true);
    });
    connect(m_data, &SessionDataService::exported, this,
            [this](const QString &, const QString &path, const QString &error) {
        emit exportFinished(path, error.isEmpty());
        emit feedback(error.isEmpty() ? "文件已导出：" + path : "导出失败：" + error, error.isEmpty());
    });
    connect(m_data,&SessionDataService::scored,this,[this](const QString &id,quint64 request,const QJsonObject &document,const QString &error) {
        if(error.isEmpty())acceptDocument(document,request==m_selectionRequest);
        emit feedback(error.isEmpty()?"工程评分已计算并保存；可查看逐次明细和导出报告。":"评分失败："+error,error.isEmpty());
        emit scoringFinished(id,error.isEmpty());
    });
    QTimer::singleShot(0, m_data, &SessionDataService::list);
    // Test fixtures are available only to the automated test process. A normal
    // installation starts with an empty session list and uses archived recordings.
    if (qEnvironmentVariableIsSet("MOTIONDETECTER_TEST_MODE")) {
        QVector<core::AngleSample> samples;
        if (!PoseSampleReader::readSeries(":/fixtures/series.jsonl", samples, m_loadError))
            return;
        for (int i = 0; i < 3; i++) {
            DemoSession a;
            a.id = QString("sample-%1").arg(42 - i, 3, 10, QChar('0'));
            a.name = i == 2 ? "引体向上 #018" : "深蹲训练 #0" + QString::number(42 - i);
            a.date = i == 0 ? "10-16 14:20" : "10-15 09:12";
            a.samples = samples;
            if (i == 2) a.status = "角度样例";
            m_state->sessions.append(a);
        }
        QFile saved(m_directory + "/demo-sessions.json");
        if (saved.open(QFile::ReadOnly)) {
            auto doc = QJsonDocument::fromJson(saved.readAll());
            for (auto value : doc.array()) {
                auto o = value.toObject();
                if (!o.value("id").toString().startsWith("demo-")) continue;
                DemoSession a;
                a.id = o.value("id").toString();
                a.name = o.value("name").toString();
                a.date = o.value("date").toString();
                a.durationMs = qBound<qint64>(qint64(1), o.value("durationMs").toVariant().toLongLong(),
                                              qint64(12573));
                a.status = "样例录制 · 无视频";
                for (const auto &v : samples)
                    if (v.t <= a.durationMs) a.samples.append(v);
                m_state->sessions.prepend(a);
            }
        }
        m_seed = m_state->sessions;
        m_state->sessionId = "sample-042";
        m_state->deviceId = "iphone";
        m_state->deviceName = "iPhone 15 Pro";
        m_state->connected = true;
        m_state->detecting = true;
    }
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        auto s = current();
        if (!s) {
            m_timer.stop();
            return;
        }
        qint64 delta = m_tick.restart();
        m_position = qMin(s->durationMs, m_position + qRound64(delta * m_rate));
        emit positionChanged(m_position, s->durationMs);
        if (m_position >= s->durationMs) {
            m_playing = false;
            m_timer.stop();
            emit playbackChanged(false);
        }
    });
}
SessionController::~SessionController() { flushRecordings(); }
const DemoSession *SessionController::current() const {
    for (const auto &s : m_state->sessions)
        if (s.id == m_state->sessionId)
            return &s;
    return nullptr;
}
void SessionController::select(const QString &id) {
    ++m_selectionRequest;
    if (id == m_state->sessionId) {
        if (current() && current()->archived) emit m_state->sessionChanged();
        return;
    }
    bool found = false;
    for (const auto &s : m_state->sessions) {
        found |= s.id == id;
        if (s.id == id && s.archived && !s.loaded) {
            emit feedback("正在读取会话…", true);
            m_data->load(id, m_selectionRequest);
            return;
        }
    }
    if (!found) {
        emit feedback("会话不存在", false);
        return;
    }
    activate(id);
}
void SessionController::activate(const QString &id) {
    m_timer.stop();
    m_playing = false;
    m_position = 0;
    m_state->sessionId = id;
    m_currentFrames.clear(); m_currentPoses.clear(); m_currentFrameRows.clear();
    m_currentPoseFrames.clear();
    if (const auto s = current()) {
        int index = 0;
        for (const auto &v : s->document["frames"].toArray()) {
            const auto row = v.toObject(); m_currentFrames.insert(row["sourceFrameId"].toInteger(), row);
            m_currentFrameRows.insert(row["sourceFrameId"].toInteger(), index++);
        }
        const auto poses = s->document["poses"].toArray();
        m_currentPoseFrames.reserve(poses.size());
        for (const auto &v : poses) {
            const auto pose = v.toObject();
            const auto frame = pose["sourceFrameId"].toInteger();
            m_currentPoses.insert(frame, pose);
            m_currentPoseFrames.append(frame);
        }
        std::sort(m_currentPoseFrames.begin(), m_currentPoseFrames.end());
    }
    emit m_state->sessionChanged();
    emit playbackChanged(false);
    emit positionChanged(0, current()->durationMs);
}
void SessionController::togglePlayback() {
    auto s = current();
    if (!s) {
        emit feedback("没有可播放的会话", false);
        return;
    }
    m_playing = !m_playing;
    if (m_playing) {
        if (m_position >= s->durationMs)
            m_position = 0;
        m_tick.start();
        m_timer.start();
    } else
        m_timer.stop();
    emit playbackChanged(m_playing);
    emit positionChanged(m_position, s->durationMs);
}
void SessionController::seek(qint64 t) {
    auto s = current();
    if (!s)
        return;
    m_position = qBound<qint64>(qint64(0), t, s->durationMs);
    if (m_playing)
        m_tick.restart();
    emit positionChanged(m_position, s->durationMs);
}
void SessionController::setRate(double r) {
    if (r == .5 || r == 1 || r == 1.5 || r == 2)
        m_rate = r;
}
void SessionController::addRecorded(qint64 duration) {
    if (m_seed.isEmpty())
        return;
    DemoSession a;
    a.id = "demo-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    a.name = "样例录制 " + QDateTime::currentDateTime().toString("HH:mm:ss");
    a.date = QDateTime::currentDateTime().toString("MM-dd HH:mm");
    a.durationMs = qBound<qint64>(qint64(1), duration, qint64(12573));
    a.status = "样例录制 · 无视频";
    const auto source = m_seed.last().samples;
    for (const auto &s : source)
        if (s.t <= a.durationMs)
            a.samples.append(s);
    bool wasEmpty = m_state->sessions.isEmpty();
    m_state->sessions.prepend(a);
    if (wasEmpty)
        m_state->sessionId = a.id;
    saveDemoSessions();
    emit m_state->sessionsChanged();
    if (wasEmpty)
        emit m_state->sessionChanged();
}
void SessionController::saveDemoSessions() {
    QJsonArray a;
    for (const auto &s : m_state->sessions)
        if (s.id.startsWith("demo-"))
            a.append(QJsonObject{
                {"id", s.id}, {"name", s.name}, {"date", s.date}, {"durationMs", s.durationMs}});
    QDir().mkpath(m_directory);
    QSaveFile f(m_directory + "/demo-sessions.json");
    if (!f.open(QFile::WriteOnly)) {
        emit feedback("样例会话仅在本次运行可用：" + f.errorString(), false);
        return;
    }
    auto data = QJsonDocument(a).toJson();
    if (f.write(data) != data.size() || !f.commit())
        emit feedback("样例会话持久化失败", false);
}
AnalysisViewData SessionController::analysis() const {
    auto s = current();
    if (s && s->archived) {
        const auto m = s->document["metrics"].toObject();
        AnalysisViewData a;
        a.simulated = false; a.valid = m["valid"].toBool();
        a.maximum = m["maximum"].toDouble(); a.rom = m["rom"].toDouble();
        a.speedAvailable = m["peakSpeed"].isDouble(); a.peakSpeed = m["peakSpeed"].toDouble();
        a.symmetryAvailable = m["symmetry"].isDouble(); a.symmetryPercent = 100*m["symmetry"].toDouble();
        a.scoreAvailable = m["qualityScore"].isDouble(); a.scorePercent = 10*m["qualityScore"].toDouble();
        a.repetitions = m["repCount"].toInteger(); a.grade = m["grade"].toString("未评分");
        a.ruleVersion = m["ruleVersion"].toString();
        if (!a.valid) a.error = "当前会话没有足够的有效" + primaryExerciseLabel(s->exercise) + "角度";
        a.scoring=m["scoring"].toObject();
        if(!a.scoring.isEmpty()) {
            a.scoreAvailable=a.scoring["total"].isDouble();a.scorePercent=a.scoring["total"].toDouble();
            a.grade=a.scoring["grade"].toString();
            a.repetitions=a.scoring["completeCycles"].toInteger();
        }
        return a;
    }
    auto a=s ? OfflineAnalysisAdapter(s->exercise).analyze(s->samples) : AnalysisViewData{};
    if(s) {
        a.scoring=s->document["metrics"].toObject()["scoring"].toObject();
        if(!a.scoring.isEmpty()) { a.scoreAvailable=a.scoring["total"].isDouble();a.scorePercent=a.scoring["total"].toDouble();a.grade=a.scoring["grade"].toString(); }
    }
    return a;
}
QJsonObject SessionController::scoringRule() const {
    const auto session=current();
    return session && session->document.contains("actionScoringRule")
               ? session->document["actionScoringRule"].toObject()
               : motion::defaultActionScoringRule(session ? session->exercise : motion::Exercise::Squat);
}
bool SessionController::scoreCurrent(const QJsonObject &rule) {
    const auto session=current();
    if(!session || !session->loaded || m_state->captureRecording) { emit feedback("请先选择已加载的会话并结束录像。",false);return false; }
    auto requested=rule;
    if (!requested.contains("version")) requested["version"]=scoringRule()["version"];
    QJsonObject normalized;const auto checked=motion::normalizeActionScoringRule(requested,normalized);
    if(!checked.ok()) { emit feedback(checked.message,false);return false; }
    if(session->archived) { m_data->score(session->id,normalized,++m_selectionRequest);emit feedback("正在计算逐次工程评分…",true);return true; }
    QJsonObject document=session->document;QJsonArray frames;
    for(int i=0;i<session->samples.size();++i) {
        const auto &sample=session->samples[i];QJsonObject angles;
        static const char *keys[]={"leftKnee","rightKnee","leftHip","rightHip","trunk","leftElbow","rightElbow","leftShoulder","rightShoulder","neck","leftAnkle","rightAnkle"};
        for(int j=0;j<core::kAngleCount;++j)if(sample.hasAngle(static_cast<core::JointAngle>(j)))angles[QLatin1String(keys[j])]=sample.deg[j];
        frames.append(QJsonObject{{"sourceFrameId",i},{"timestampMs",sample.t},{"pts",sample.t*90},{"anglesDeg",angles}});
    }
    document["frames"]=frames;document["poses"]=QJsonArray();document["sourceSessionId"]=session->id;
    document["timeBase"]=QJsonArray{1,90000};document["sourceKind"]=session->synthetic?"synthetic":"external-unverified";
    document["actionType"]=motion::exerciseId(session->exercise);
    QJsonObject score;const auto result=motion::calculateActionScores(document,normalized,score);
    if(!result.ok()) { emit feedback(result.message,false);return false; }
    const auto id=session->id;
    for(auto &s:m_state->sessions)if(s.id==id) {
        s.document["actionScoringRule"]=normalized;auto metrics=s.document["metrics"].toObject();metrics["scoring"]=score;s.document["metrics"]=metrics;break;
    }
    emit m_state->sessionChanged();emit scoringFinished(id,true);emit feedback("工程评分已计算；此临时会话的评分仅在本次运行保留。",true);return true;
}
bool SessionController::exportScores(const QString &path) {
    const auto session=current();if(!session || path.isEmpty())return false;
    if(!session->archived) { emit feedback("临时会话请导出HTML报告查看逐次评分；评分CSV适用于归档录像。",false);return false; }
    m_data->exportFile(session->id,path,"scores-csv");return true;
}
bool SessionController::importAngles(const QString &path) {
    const auto exercise = m_state->exercise;
    QString error;
    QVector<core::AngleSample> samples;
    if (QFileInfo(path).size()>16*1024*1024) error="离线输入超过16MB，请先截取短片段";
    else if (path.endsWith(".jsonl",Qt::CaseInsensitive))
        PoseSampleReader::readSeries(path,samples,error);
    else {
        QVector<core::PoseResult> poses;
        if (PoseSampleReader::readPoses(path,poses,error))
            for (const auto &pose : poses)
                samples.append(core::AngleSample{pose.timestampMs,pose.angles,
                                                pose.detected ? pose.validAngles : 0u});
    }
    if (error.isEmpty() && samples.size()>15000) error="离线输入超过15000帧，请先截取短片段";
    if (error.isEmpty() && !samples.isEmpty() && samples.last().t>std::numeric_limits<int>::max())
        error="角度时间超过当前播放器范围，请先将片段时间归零";
    if (error.isEmpty()) {
        const auto result=OfflineAnalysisAdapter(exercise).analyze(samples);
        if (!result.valid) error="无法分析角度序列："+result.error;
    }
    if (!error.isEmpty()) { emit feedback("导入失败："+error,false); return false; }
    DemoSession session;
    session.exercise=exercise;
    session.id="import-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    session.name=QFileInfo(path).fileName();
    session.date=QDateTime::currentDateTime().toString("MM-dd HH:mm");
    session.synthetic=false;
    session.status="外部角度 · 来源未核验 · 本次运行";
    session.durationMs=qMax<qint64>(1,samples.last().t);
    session.samples=std::move(samples);
    m_timer.stop();
    m_playing=false;
    m_position=0;
    m_state->sessions.prepend(session);
    m_state->sessionId=session.id;
    emit m_state->sessionsChanged();
    emit m_state->sessionChanged();
    emit playbackChanged(false);
    emit positionChanged(0,session.durationMs);
    emit feedback("角度文件已导入；当前会话仅在本次运行保留，数据来源未核验。",true);
    return true;
}
bool SessionController::exportSample(const QString &path, bool csv) {
    auto s = current();
    if (!s) {
        emit feedback("没有可导出的会话", false);
        return false;
    }
    if (m_failExport) {
        emit feedback("模拟导出失败：未生成文件", false);
        return false;
    }
    if (path.isEmpty())
        return false;
    if (s->archived) {
        m_data->exportFile(s->id, path, csv ? "csv" : "html");
        emit feedback("正在导出当前会话…", true);
        return true;
    }
    QByteArray data;
    const bool pushUp = s->exercise == motion::Exercise::PushUp;
    const bool lunge = motion::isLunge(s->exercise);
    if (csv) {
        data = "\xEF\xBB\xBF";
        data += lunge ? "time_ms,front_knee_deg,rear_knee_deg,trunk_deg,front_leg,source\n"
                      : pushUp ? "time_ms,left_elbow_deg,right_elbow_deg,left_hip_deg,source\n"
                               : "time_ms,left_knee_deg,right_knee_deg,trunk_deg,source\n";
        for (const auto &p : s->samples) {
            QString line = QString::number(p.t);
            for (auto j : {primaryExerciseAngle(s->exercise), secondaryExerciseAngle(s->exercise),
                           pushUp ? core::JointAngle::LeftHip : core::JointAngle::Trunk})
                line += "," + (p.hasAngle(j) ? QString::number(p.angle(j), 'f', 3) : QString());
            if (lunge) line += s->exercise == motion::Exercise::LungeRight ? ",right" : ",left";
            data += line.toUtf8() + (s->synthetic ? ",synthetic-ui-sample\n" : ",external-unverified\n");
        }
    } else {
        auto a = analysis();
        const auto numeric=[](bool available,double value,const QString &unit) {
            return available ? QString::number(value,'f',2)+unit : QString("不可用");
        };
        QString html=QString("<!doctype html><html lang='zh-CN'><meta charset='utf-8'>"
            "<title>motionDetecter 离线指标摘要</title><style>body{font:16px sans-serif;max-width:800px;"
            "margin:50px auto;line-height:1.8}td{padding:6px 24px}.note{background:#fff0d9;padding:16px}"
            "</style><h1>motionDetecter · 离线指标摘要</h1><p class='note'>数据：%1。指标由陈艺夫离线算法计算；"
            "评分为可配置的工程试验参考。本摘要由UI导出。</p><h2>%2</h2><p>会话：%3 · 采样点：%4</p>")
            .arg(s->synthetic ? "合成样例，不用于真人评估" : "外部文件，来源未核验",
                 s->name.toHtmlEscaped(),s->id.toHtmlEscaped()).arg(s->samples.size());
        html+="<p>动作："+QString(motion::exerciseName(s->exercise))+"</p><table>";
        QList<QPair<QString,QString>> rows={
            {"最大"+primaryExerciseLabel(s->exercise)+"角",numeric(a.valid,a.maximum,"°")},
            {primaryExerciseLabel(s->exercise)+" ROM",numeric(a.valid,a.rom,"°")},
            {"峰值角速度",numeric(a.valid&&a.speedAvailable,a.peakSpeed,"°/s")},
            {"完整动作次数",a.valid ? QString::number(a.repetitions) : "不可用"},
            {"综合评分",a.scoreAvailable ? numeric(true,a.scorePercent,"/100") : "未评分"}};
        if (!lunge) rows.insert(3,{pushUp?"双肘ROM对称性":"双膝ROM对称性",numeric(a.valid&&a.symmetryAvailable,a.symmetryPercent,"%")});
        for (const auto &row:rows) html+="<tr><td>"+row.first+"</td><td>"+row.second+"</td></tr>";
        html+="</table><p>算法规则版本："+a.ruleVersion.toHtmlEscaped()+"</p>"+motion::actionScoringHtml(a.scoring)+"</html>";
        data = html.toUtf8();
    }
    QSaveFile file(path);
    if (!file.open(QFile::WriteOnly)) {
        emit feedback("导出失败：" + file.errorString(), false);
        return false;
    }
    if (file.write(data) != data.size() || !file.commit()) {
        emit feedback("导出失败：" + file.errorString(), false);
        return false;
    }
    emit feedback("文件已导出：" + path, true);
    return true;
}
void SessionController::restoreSamples() {
    if (!m_state->sessions.isEmpty())
        return;
    m_state->sessions = m_seed;
    m_state->sessionId = "sample-042";
    m_position = 3300;
    emit m_state->sessionsChanged();
    emit m_state->sessionChanged();
    emit positionChanged(m_position, current() ? current()->durationMs : 0);
}
void SessionController::setEmpty() {
    ++m_selectionRequest;
    m_timer.stop();
    m_playing = false;
    m_position = 0;
    m_state->sessions.clear();
    m_state->sessionId.clear();
    emit m_state->sessionsChanged();
    emit m_state->sessionChanged();
    emit playbackChanged(false);
    emit positionChanged(0, 0);
}

namespace {
const char *archiveChannels[] = {"leftKnee", "rightKnee", "leftHip", "rightHip", "trunk", "leftElbow",
    "rightElbow", "leftShoulder", "rightShoulder", "neck", "leftAnkle", "rightAnkle"};
}
void SessionController::acceptDocument(const QJsonObject &document, bool selected) {
    const auto base = document["timeBase"].toArray();
    const auto frames = document["frames"].toArray();
    const double end = frames.last().toObject()["pts"].toDouble()*base[0].toDouble()/base[1].toDouble()*1000;
    if (!std::isfinite(end) || end > std::numeric_limits<int>::max()) {
        emit feedback("会话时长超过当前播放器支持范围", false); return;
    }
    DemoSession session;
    session.exercise=motion::exerciseFromId(document["actionType"].toString().toStdString());
    session.id = document["id"].toString(); session.name = document["name"].toString();
    session.date = QDateTime::fromString(document["startedAtUtc"].toString(), Qt::ISODateWithMs)
                       .toLocalTime().toString("MM-dd HH:mm");
    session.sourceKind = document["sourceKind"].toString(); session.synthetic = session.sourceKind == "synthetic";
    session.archived = session.loaded = true; session.videoPath = document["videoPath"].toString();
    session.durationMs = qMax<qint64>(1, qRound64(end)); session.document = document;
    session.status = session.sourceLabel() + " · 已归档";
    const motion::SessionObservations observations(document);
    for (const auto &v : frames) {
        const auto row = v.toObject();
        const auto observation = observations.at(row);
        const auto angles = observation.angles;
        core::AngleSample sample;
        sample.t = qRound64(row["pts"].toDouble()*base[0].toDouble()/base[1].toDouble()*1000);
        for (int i=0; i<core::kAngleCount; ++i) {
            const auto a = angles[QLatin1String(archiveChannels[i])];
            if (a.isDouble()) { sample.deg[i] = float(a.toDouble()); sample.valid |= 1u << i; }
        }
        session.samples.append(sample);
        session.observedSamples.append(observation.observed);
    }
    bool replaced = false;
    for (auto &s : m_state->sessions) if (s.id == session.id) { s = session; replaced = true; break; }
    if (!replaced) m_state->sessions.prepend(session);
    emit m_state->sessionsChanged();
    if (selected) activate(session.id);
}
void SessionController::importRecording(const QString &path, const QString &sourceKind,
                                       const QJsonArray &poses, const QJsonObject &extra) {
    QJsonObject context = extra;
    if (!context.contains("name")) context["name"] = "导入录像 " + QDateTime::currentDateTime().toString("MM-dd HH:mm:ss");
    if (!context.contains("startedAtUtc")) context["startedAtUtc"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    context["sourceKind"] = sourceKind;
    m_data->importRecording(path, poses, context, ++m_selectionRequest);
    emit feedback("正在归档录像…", true);
}
void SessionController::beginRecording(const QString &id, const QString &sourceKind, const QJsonObject &context) {
    auto buffer = std::make_shared<RecordingBuffer>();
    buffer->sourceKind = sourceKind; buffer->context = context;
    buffer->context["archiveOrigin"] = "application-recording";
    buffer->context["startedAtUtc"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    m_recordings.insert(id, buffer);
}
void SessionController::archivePose(const core::PoseResult &pose, const QString &captureSession) {
    if (m_recordings.isEmpty()) return;
    const auto archived = motion::archiveFullPose<core::JointAngle>(pose, captureSession);
    for (auto buffer : m_recordings) {
        if (buffer->poses.size() >= 15000) {
            if (!buffer->overflow) emit feedback("姿态归档达到15000帧上限，后续骨架将留空；视频继续保存。", false);
            buffer->overflow = true; buffer->context["poseArchiveTruncated"] = true;
        } else buffer->poses.append(archived);
    }
}
void SessionController::finishRecording(const QString &id, const QString &path) {
    if (path.isEmpty()) { m_recordings.remove(id); return; }
    auto buffer = m_recordings.value(id);
    if (!buffer) {
        importRecording(path); return;
    }
    buffer->path = path;
    // The pipeline already rejects results older than 500ms. Give its final in-flight
    // frame time to return; exact recorded-frame filtering happens on the storage thread.
    QTimer::singleShot(600, this, [this, id] { submitRecording(id); });
}
void SessionController::submitRecording(const QString &id) {
    const auto buffer = m_recordings.take(id);
    if (!buffer || buffer->path.isEmpty()) return;
    importRecording(buffer->path, buffer->sourceKind, buffer->poses, buffer->context);
}
void SessionController::flushRecordings() {
    const auto ids = m_recordings.keys();
    for (const auto &id : ids) if (!m_recordings[id]->path.isEmpty()) submitRecording(id);
    m_data->drain();
}
bool SessionController::exportReport(const QString &path, const QString &format) {
    const auto session = current();
    if (!session || path.isEmpty()) return false;
    if (format == "html") return exportSample(path, false);
    if (!session->archived || format != "markdown" || m_failExport) {
        emit feedback("当前会话或格式不支持此导出", false); return false;
    }
    m_data->exportFile(session->id, path, format);
    return true;
}
QJsonObject SessionController::anglesForFrame(qint64 frame, qint64 captureMs) const {
    if (!m_currentFrames.contains(frame) || m_currentFrames[frame]["timestampMs"].toInteger(-1) != captureMs) return {};
    if (m_currentPoses.contains(frame)) return m_currentPoses[frame]["anglesDeg"].toObject();
    return m_currentFrames[frame]["anglesDeg"].toObject();
}
core::PoseResult SessionController::poseForFrame(qint64 frame, qint64 captureMs) const {
    core::PoseResult result;
    if (!m_currentFrames.contains(frame) || !m_currentPoses.contains(frame) ||
        m_currentFrames[frame]["timestampMs"].toInteger(-1) != captureMs ||
        frame > std::numeric_limits<int>::max()) return result;
    const auto p = m_currentPoses[frame];
    if (p["timestampMs"].toInteger(-1) != captureMs || !p["detected"].toBool()) return result;
    result.detected = true; result.frameId = int(frame); result.timestampMs = captureMs;
    result.modelName = p["modelName"].toString(); result.keypointCount = p["keypointPreset"].toInt();
    const auto points = p["keypoints"].toArray(); result.keypoints.clear();
    for (const auto &v : points) {
        const auto k = v.toObject();
        result.keypoints.append({float(k["x"].toDouble()), float(k["y"].toDouble()),
                                 float(k["confidence"].toDouble()), k["valid"].toBool()});
    }
    const auto angles = p["anglesDeg"].toObject();
    for (int i=0; i<core::kAngleCount; ++i)
        if (angles[QLatin1String(archiveChannels[i])].isDouble())
            result.setAngle(static_cast<core::JointAngle>(i), float(angles[QLatin1String(archiveChannels[i])].toDouble()));
    return result;
}
SessionController::PlaybackPose SessionController::playbackPoseForFrame(qint64 frame, qint64 captureMs) const {
    if (m_currentPoses.contains(frame))
        return {poseForFrame(frame, captureMs), false};

    const auto target = m_currentFrames.constFind(frame);
    if (target == m_currentFrames.cend() || target.value()["timestampMs"].toInteger(-1) != captureMs ||
        frame > std::numeric_limits<int>::max())
        return {};

    // Keep invalid observations in this index so a loss of tracking always breaks the span.
    const auto next = std::lower_bound(m_currentPoseFrames.cbegin(), m_currentPoseFrames.cend(), frame);
    if (next == m_currentPoseFrames.cbegin() || next == m_currentPoseFrames.cend()) return {};
    const qint64 left = *(next - 1), right = *next;
    const auto beforeMs = m_currentFrames.value(left)["timestampMs"].toInteger(-1);
    const auto afterMs = m_currentFrames.value(right)["timestampMs"].toInteger(-1);
    constexpr qint64 maxInterpolationGapMs = 500;
    if (beforeMs < 0 || captureMs <= beforeMs || captureMs >= afterMs ||
        afterMs - beforeMs > maxInterpolationGapMs)
        return {};
    const auto before = poseForFrame(left, beforeMs);
    const auto after = poseForFrame(right, afterMs);
    if (!before.detected || !after.detected || before.modelName != after.modelName ||
        before.keypointCount != after.keypointCount || before.keypoints.size() != core::kKeypointCount ||
        after.keypoints.size() != core::kKeypointCount)
        return {};

    core::PoseResult pose;
    pose.frameId = int(frame);
    pose.timestampMs = captureMs;
    pose.modelName = before.modelName;
    pose.keypointCount = before.keypointCount;
    pose.keypoints.resize(core::kKeypointCount);
    const float t = float(captureMs - beforeMs) / float(afterMs - beforeMs);
    for (int i = 0; i < core::kKeypointCount; ++i) {
        const auto &a = before.keypoints.at(i);
        const auto &b = after.keypoints.at(i);
        if (!a.valid || !b.valid) continue;
        pose.keypoints[i] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                             qMin(a.confidence, b.confidence), true};
        pose.detected = true;
    }
    if (!pose.detected) return {};
    return {std::move(pose), true};
}
} // namespace ui
