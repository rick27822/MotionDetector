#include "DetectionConfigPage.h"
#include <QButtonGroup>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QFileDialog>
#include <QLineEdit>
#include "modules/pose/PoseResources.h"
namespace ui {
DetectionConfigPage::DetectionConfigPage(AppState *s, SettingsController *c, PosePipeline *pipeline, QWidget *p)
    : QWidget(p), m_state(s) {
    setObjectName("page");
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto content = new QWidget;
    auto root = new QVBoxLayout(content);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(14);
    auto pageHeading = title("姿态估计模型");
    root->addWidget(pageHeading);
    auto modelRow = new QWidget;
    modelRow->setFixedHeight(65);
    auto models = new QHBoxLayout(modelRow);
    models->setContentsMargins(0, 0, 0, 0);
    models->setSpacing(12);
    auto group = new QButtonGroup(this);
    const bool testMode = qEnvironmentVariableIsSet("MOTIONDETECTER_TEST_MODE");
    QStringList names = testMode ? QStringList{"YOLOv8-pose / 合成联调", "MoveNet Lightning", "HRNet-W48"}
                                 : QStringList{"YOLOv8-pose"};
    QStringList descriptions = testMode ? QStringList{"COCO-17 映射至 33 槽位 · 使用下方服务入口",
                                                       "17 关键点 · 真实后端尚未接入", "高精度 · 真实后端尚未接入"}
                                       : QStringList{"COCO-17 关键点 · ONNX Runtime CPU 推理"};
    for (int i = 0; i < names.size(); i++) {
        auto b = button("", "model");
        b->setCheckable(true);
        b->setFixedHeight(65);
        group->addButton(b, i);
        auto v = new QVBoxLayout(b);
        v->setContentsMargins(14, 10, 14, 10);
        v->setSpacing(4);
        auto h = label((i == 0 ? "◉  " : "○  ") + names[i]);
        h->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto d = label(descriptions[i], true);
        d->setStyleSheet("color:#A1A1AA;font-size:11px;");
        d->setAttribute(Qt::WA_TransparentForMouseEvents);
        v->addWidget(h);
        v->addWidget(d);
        if (i == 0)
            b->setChecked(true);
        else
            b->setEnabled(false);
        b->setToolTip(i == 0
                          ? (testMode ? "实际可用后端为 YOLOv8-pose CPU" : "使用 ONNX Runtime CPU 推理")
                          : "真实模型尚未接入");
        models->addWidget(b, 1);
    }
    root->addWidget(modelRow);
    auto live = new CardWidget("相机姿态服务", content, 14);
    auto pathRow = new QHBoxLayout;
    auto path = m_modelPath = new QLineEdit;
    path->setObjectName("poseModelPath");
    const auto modelDefault = pose::modelResourcePath(s->config.poseModelPath);
    path->setPlaceholderText(modelDefault.isEmpty() ? "选择 YOLOv8-pose ONNX 文件（CPU）" : "自动使用已配置的 YOLOv8n-pose 模型");
    path->setToolTip(modelDefault);
    auto choose = button("选择模型", "choosePoseModel");
    pathRow->addWidget(path,1);
    pathRow->addWidget(choose);
    live->body->addLayout(pathRow);
    auto runtimeRow = new QHBoxLayout;
    m_runtimePath = new QLineEdit;
    m_runtimePath->setObjectName("poseRuntimePath");
    m_runtimePath->setPlaceholderText("自动使用随应用提供的 ONNX Runtime，可选择其他运行库");
    m_runtimePath->setToolTip(pose::runtimeResourcePath(s->config.poseRuntimePath, modelDefault));
    auto chooseRuntime = button("选择运行库", "choosePoseRuntime");
    runtimeRow->addWidget(m_runtimePath, 1); runtimeRow->addWidget(chooseRuntime);
    live->body->addLayout(runtimeRow);
    connect(chooseRuntime, &QPushButton::clicked, this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, "选择 ONNX Runtime 动态库", {}, "运行库 (*.dylib *.dll *.so)");
        if (!file.isEmpty()) m_runtimePath->setText(file);
    });
    auto actionsRow = new QHBoxLayout;
    auto startOnnx = button("预加载 ONNX", "startOnnxPose", "primary");
    auto stop = button("停止姿态", "stopPosePipeline");
    actionsRow->addWidget(startOnnx);
    QPushButton *demo = nullptr;
    if (testMode) {
        demo = button("合成姿态联调", "startSyntheticPose");
        demo->setToolTip("仅对演示视频启用；生成测试关键点，不识别人像");
        actionsRow->addWidget(demo);
    }
    actionsRow->addWidget(stop);
    actionsRow->addStretch();
    live->body->addLayout(actionsRow);
    auto status = label(pipeline->status(), true);
    status->setObjectName("posePipelineStatus");
    status->setWordWrap(true);
    live->body->addWidget(status);
    auto modelNote = label("可在采集前预加载模型。实时检测启用姿态识别时，也会等模型就绪后开始采集。路径留空时使用随应用提供的模型和运行库。", true);
    modelNote->setWordWrap(true);
    live->body->addWidget(modelNote);
    connect(choose,&QPushButton::clicked,this,[this,path] {
        const auto file = QFileDialog::getOpenFileName(this,"选择 YOLOv8-pose ONNX",{},"ONNX 模型 (*.onnx)");
        if (!file.isEmpty()) path->setText(file);
    });
    connect(startOnnx,&QPushButton::clicked,this,[this,c] {
        const auto config = draft();
        if (!config.samePoseSettings(m_state->config) && !c->apply(config)) return;
        emit poseStartRequested(pose::modelResourcePath(m_state->config.poseModelPath),false);
    });
    if (demo)
        connect(demo,&QPushButton::clicked,this,[this] { emit poseStartRequested({},true); });
    connect(stop,&QPushButton::clicked,this,&DetectionConfigPage::poseStopRequested);
    connect(pipeline,&PosePipeline::stateChanged,this,[pipeline,status] { status->setText(pipeline->status()); });
    root->addWidget(live);
    auto mid = new QHBoxLayout;
    mid->setSpacing(14);
    auto params = new CardWidget("检测参数", content);
    params->body->setSpacing(12);
    m_conf = new SliderField("关键点置信度阈值", "confidenceSlider", 50);
    m_smoothing = new SliderField("关键点 EMA 系数（越小越平滑）", "smoothingSlider", 60);
    m_smoothing->slider->setMinimum(5);
    m_interpolate = new ToggleField("低置信度关键点插值补全", true);
    m_interpolate->setObjectName("interpolateMissing");
    params->body->addWidget(m_conf);
    params->body->addWidget(m_smoothing);
    params->body->addWidget(row("低置信度关键点插值补全", m_interpolate));
    mid->addWidget(params, 2);
    auto points = new CardWidget({}, content);
    points->body->setSpacing(8);
    points->setMinimumWidth(300);
    points->setMaximumWidth(380);
    auto header = new QHBoxLayout;
    header->addWidget(title("参与角度计算的关键点"));
    header->addStretch();
    m_count = label("", true);
    m_count->setProperty("role", "data");
    header->addWidget(m_count);
    points->body->addLayout(header);
    const QStringList keys = {"左肩", "右肩", "左肘", "右肘", "左腕", "右腕",
                              "左髋", "右髋", "左膝", "右膝", "左踝", "右踝"};
    for (int line = 0; line < 2; line++) {
        auto r = new QHBoxLayout;
        r->setSpacing(7);
        for (int i = line * 6; i < line * 6 + 6; i++) {
            auto b = button(keys[i], "chip");
            b->setCheckable(true);
            b->setProperty("pointName", keys[i]);
            b->setProperty("emphasis", keys[i].contains("膝"));
            m_points[keys[i]] = b;
            r->addWidget(b);
            connect(b, &QPushButton::toggled, this, &DetectionConfigPage::updateCount);
        }
        r->addStretch();
        points->body->addLayout(r);
    }
    auto nose = m_nose = button("启用鼻关键点与颈部角度", "enableNose");
    nose->setCheckable(true);
    nose->setFixedHeight(26);
    nose->setStyleSheet("padding:4px 9px;font-size:11px;");
    nose->setToolTip("保存后下发；躯干倾角由肩髋中点计算，不依赖鼻关键点");
    points->body->addWidget(nose, 0, Qt::AlignLeft);
    mid->addWidget(points, 1);
    root->addLayout(mid);
    auto actions = new QHBoxLayout;
    m_status = label("保存后更新姿态服务配置；模型是否加载成功以上方状态为准。", true);
    m_status->setWordWrap(true);
    actions->addWidget(m_status, 1);
    auto reset = button("恢复默认", "resetPoseConfig");
    m_save = button("保存配置", "savePoseConfig", "primary");
    actions->addWidget(reset);
    actions->addWidget(m_save);
    root->addLayout(actions);
    root->addStretch();
    scroll->setWidget(content);
    outer->addWidget(scroll);
    connect(reset, &QPushButton::clicked, this, [this] {
        UiConfig defaults;
        load(defaults);
        m_status->setText("已恢复默认草稿，点击保存配置后生效。");
    });
    connect(m_save, &QPushButton::clicked, this, [this, c] { c->apply(draft()); });
    connect(c, &SettingsController::feedback, this, [this](const QString &m, bool ok) {
        m_status->setText(m);
        m_status->setStyleSheet(ok ? "color:#A1A1AA;" : "color:#FF6B80;");
    });
    connect(s, &AppState::configChanged, this, [this] { load(m_state->config); });
    const auto updateLock = [=] {
        const bool enabled = !s->captureSettingsLocked && !s->recording && !s->captureRecording;
        for (QWidget *control : QList<QWidget *>{path, m_runtimePath, choose, chooseRuntime,
                                               startOnnx, stop, params, points, reset, m_save})
            control->setEnabled(enabled);
        if (demo) demo->setEnabled(enabled);
    };
    connect(s, &AppState::detectionChanged, this, updateLock);
    connect(s, &AppState::captureSettingsLockChanged, this, updateLock);
    updateLock();
    load(s->config);
}
UiConfig DetectionConfigPage::draft() const {
    auto c = m_state->config;
    c.confidence = m_conf->slider->value() / 100.f;
    c.smoothing = m_smoothing->slider->value() / 100.f;
    c.interpolate = m_interpolate->isChecked();
    c.nose = m_nose->isChecked();
    c.poseModelPath = m_modelPath->text().trimmed();
    c.poseRuntimePath = m_runtimePath->text().trimmed();
    c.enabledPoints.clear();
    for (auto it = m_points.begin(); it != m_points.end(); ++it)
        if (it.value()->isChecked())
            c.enabledPoints.append(it.key());
    return c;
}
void DetectionConfigPage::load(const UiConfig &c) {
    m_modelPath->setText(c.poseModelPath);
    m_runtimePath->setText(c.poseRuntimePath);
    m_conf->setValue(qRound(c.confidence * 100));
    m_smoothing->setValue(qRound(c.smoothing * 100));
    m_interpolate->setChecked(c.interpolate);
    m_nose->setChecked(c.nose);
    for (auto it = m_points.begin(); it != m_points.end(); ++it) {
        QSignalBlocker blocker(it.value());
        it.value()->setChecked(c.enabledPoints.contains(it.key()));
    }
    updateCount();
}
void DetectionConfigPage::updateCount() {
    int count = 0;
    for (auto b : m_points)
        count += b->isChecked();
    m_count->setText(QString::number(count) + "/12");
}
} // namespace ui
