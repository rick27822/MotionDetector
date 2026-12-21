#include "SettingsPage.h"
#include <QAbstractTextDocumentLayout>
#include <QDir>
#include <QFileDialog>
#include <QSaveFile>
#include <QScrollArea>
#include <QTemporaryFile>
#include <QTextEdit>
#include <QtMath>
namespace ui {
SettingsPage::SettingsPage(AppState *s, SettingsController *c, QWidget *p)
    : QWidget(p), m_state(s), m_controller(c) {
    setObjectName("page");
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto content = new QWidget;
    auto root = new QVBoxLayout(content);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(16);
    auto columns = new QHBoxLayout;
    columns->setSpacing(20);
    auto left = new QVBoxLayout;
    left->setSpacing(20);
    auto right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(20);
    auto general = new CardWidget("通用");
    general->setFixedHeight(145);
    general->body->setSpacing(4);
    auto lang = button("简体中文");
    lang->setEnabled(false);
    lang->setToolTip("阶段一提供简体中文界面");
    auto theme = button("深色（专业）");
    theme->setEnabled(false);
    general->body->addWidget(row("界面语言", lang));
    general->body->addWidget(row("界面主题", theme));
    left->addWidget(general);
    auto camera = new CardWidget("摄像头与推流");
    camera->setFixedHeight(246);
    camera->body->setSpacing(4);
    m_resolution = new QComboBox;
    m_resolution->setFixedHeight(28);
    m_resolution->setObjectName("captureResolution");
    m_resolution->addItems({"1920 × 1080", "1280 × 720", "640 × 480"});
    m_fps = new QComboBox;
    m_fps->setFixedHeight(28);
    m_fps->setObjectName("captureFps");
    for (int v : {15, 25, 30, 60})
        m_fps->addItem(QString::number(v) + " fps", v);
    m_protocol = new QComboBox;
    m_protocol->setObjectName("networkProtocol");
    m_protocol->addItems({"WebRTC","RTSP"});
    auto degrade = m_adaptive = new ToggleField("手机弱网时降低采集质量");
    degrade->setObjectName("cameraAdaptiveQuality");
    m_mirror = new ToggleField("镜像画面");
    m_mirror->setObjectName("mirrorVideo");
    camera->body->addWidget(row("目标分辨率", m_resolution));
    camera->body->addWidget(row("目标帧率", m_fps));
    camera->body->addWidget(label("预览中应用；录像期间的更改在片段结束后应用。", true));
    camera->body->addWidget(row("下次网络连接协议", m_protocol));
    camera->body->addWidget(row("弱网时自动降低分辨率", degrade));
    camera->body->addWidget(row("镜像预览画面", m_mirror));
    left->addWidget(camera);
    left->addStretch();
    columns->addLayout(left, 1);
    auto inference = new CardWidget("模型与推理");
    inference->setFixedHeight(147);
    inference->body->setSpacing(4);
    auto backend = label(s->poseStatus);
    backend->setWordWrap(true);
    backend->setObjectName("settingsPoseBackend");
    connect(s,&AppState::poseChanged,backend,[s,backend] { backend->setText(s->poseStatus); });
    backend->setStyleSheet("font-size:11px;color:#00E5FF;");
    m_threads = new QSpinBox;
    m_threads->setFixedHeight(28);
    m_threads->setObjectName("inferenceThreads");
    m_threads->setRange(1, 16);
    m_threads->setFixedWidth(72);
    inference->body->addWidget(row("推理设备", backend));
    inference->body->addWidget(row("CPU 推理线程数", m_threads));
    right->addWidget(inference);
    auto ai = new CardWidget("AI 动作建议");
    ai->setFixedHeight(242);
    ai->body->setSpacing(5);
    m_aiBaseUrl = new QLineEdit;
    m_aiBaseUrl->setObjectName("aiBaseUrl");
    m_aiBaseUrl->setPlaceholderText("https://api.openai.com/v1");
    m_aiModel = new QLineEdit;
    m_aiModel->setObjectName("aiModel");
    m_aiModel->setPlaceholderText("gpt-4o-mini");
    m_aiKey = new QLineEdit;
    m_aiKey->setObjectName("aiApiKey");
    m_aiKey->setEchoMode(QLineEdit::Password);
    m_aiKey->setPlaceholderText("sk-…");
    ai->body->addWidget(row("接口地址", m_aiBaseUrl));
    ai->body->addWidget(row("模型名称", m_aiModel));
    ai->body->addWidget(row("API Key", m_aiKey));
    auto aiNote = label("分析页会把当前会话的动作指标发送到此 OpenAI 兼容接口。Key 保存在本机配置文件中。", true);
    aiNote->setWordWrap(true);
    aiNote->setStyleSheet("font-size:10px;color:#A1A1AA;");
    ai->body->addWidget(aiNote);
    right->addWidget(ai);
    auto storage = new CardWidget("数据与存储");
    storage->body->setSpacing(8);
    m_path = button("更改目录", "storageDirectory");
    storage->body->addWidget(row("录像与导出默认目录", m_path));
    m_storagePath = new QTextEdit;
    m_storagePath->setObjectName("currentStorageDirectory");
    m_storagePath->setReadOnly(true);
    m_storagePath->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_storagePath->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_storagePath->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_storagePath->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_storagePath->setAccessibleName("当前录像与导出默认目录");
    m_storagePath->setStyleSheet("QTextEdit { color:#00E5FF; background:transparent; border:0; }");
    m_storagePath->document()->setDocumentMargin(0);
    connect(m_storagePath->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
            m_storagePath, [path = m_storagePath](const QSizeF &size) {
                path->setFixedHeight(qMax(path->fontMetrics().lineSpacing(), qCeil(size.height())));
            });
    storage->body->addWidget(m_storagePath);
    right->addWidget(storage);
    auto about = new CardWidget("关于");
    about->setFixedHeight(90);
    about->body->addWidget(row("版本", label("0.6.0", true)));
    right->addWidget(about);
    right->addStretch();
    auto rightWidget = new QWidget;
    rightWidget->setLayout(right);
    rightWidget->setFixedWidth(340);
    columns->addWidget(rightWidget);
    root->addLayout(columns, 1);
    m_status = label("设置自动保存到本机。", true);
    m_status->setWordWrap(true);
    root->addWidget(m_status);
    scroll->setWidget(content);
    outer->addWidget(scroll);
    connect(m_resolution, &QComboBox::currentIndexChanged, this, [this] { apply(); });
    connect(m_fps, &QComboBox::currentIndexChanged, this, [this] { apply(); });
    connect(m_protocol, &QComboBox::currentIndexChanged, this, [this] { apply(); });
    connect(m_threads, &QSpinBox::valueChanged, this, [this] { apply(); });
    connect(m_mirror, &QAbstractButton::toggled, this, [this] { apply(); });
    connect(m_adaptive, &QAbstractButton::toggled, this, [this] { apply(); });
    connect(m_aiBaseUrl, &QLineEdit::editingFinished, this, [this] { apply(); });
    connect(m_aiModel, &QLineEdit::editingFinished, this, [this] { apply(); });
    connect(m_aiKey, &QLineEdit::editingFinished, this, [this] { apply(); });
    connect(m_path, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getExistingDirectory(this, "选择录像与导出默认目录",
                                                      m_state->config.storagePath);
        if (path.isEmpty())
            return;
        QTemporaryFile probe(QDir(path).filePath(".motionDetecter-write-XXXXXX"));
        if (!probe.open()) {
            m_status->setText("目录不可写，请选择其他路径。");
            return;
        }
        auto config = m_state->config;
        config.storagePath = path;
        m_controller->apply(config);
    });
    connect(c, &SettingsController::feedback, this, [this](const QString &m, bool ok) {
        m_status->setText(m);
        m_status->setStyleSheet(ok ? "color:#A1A1AA;" : "color:#FF6B80;");
        if (!ok)
            load();
    });
    connect(s, &AppState::configChanged, this, &SettingsPage::load);
    connect(s, &AppState::detectionChanged, this, [this] {
        bool enabled = !m_state->recording;
        m_resolution->setEnabled(enabled);
        m_fps->setEnabled(enabled);
        m_threads->setEnabled(enabled);
        m_mirror->setEnabled(enabled);
        m_path->setEnabled(enabled);
    });
    load();
}
void SettingsPage::load() {
    m_loading = true;
    m_resolution->setCurrentText(m_state->config.resolution);
    m_fps->setCurrentIndex(m_fps->findData(m_state->config.fps));
    m_threads->setValue(m_state->config.threads);
    m_mirror->setChecked(m_state->config.mirror);
    m_adaptive->setChecked(m_state->config.adaptiveQuality);
    m_protocol->setCurrentText(m_state->config.networkProtocol);
    m_aiBaseUrl->setText(m_state->config.aiBaseUrl);
    m_aiModel->setText(m_state->config.aiModel);
    m_aiKey->setText(m_state->config.aiApiKey);
    m_storagePath->setPlainText(QDir::toNativeSeparators(m_state->config.storagePath));
    m_loading = false;
}
void SettingsPage::apply() {
    if (m_loading)
        return;
    auto c = m_state->config;
    c.resolution = m_resolution->currentText();
    c.fps = m_fps->currentData().toInt();
    c.threads = m_threads->value();
    c.mirror = m_mirror->isChecked();
    c.adaptiveQuality = m_adaptive->isChecked();
    c.networkProtocol = m_protocol->currentText();
    c.aiBaseUrl = m_aiBaseUrl->text().trimmed();
    c.aiModel = m_aiModel->text().trimmed();
    c.aiApiKey = m_aiKey->text();
    m_controller->apply(c);
}
} // namespace ui
