#include "AnalysisPage.h"
#include "modules/ui/adapters/OfflineAnalysisAdapter.h"
#include <QDir>
#include <QFileDialog>
#include <QProgressBar>
#include <QSignalBlocker>
namespace ui {
AnalysisPage::AnalysisPage(AppState *s, SessionController *c, QWidget *p)
    : QWidget(p), m_state(s), m_controller(c) {
    setObjectName("page");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(20);
    auto selection=new QHBoxLayout;
    m_sessionChoice=new QComboBox;
    m_sessionChoice->setObjectName("analysisSession");
    auto import=button("导入角度文件", "importAnalysisAngles");
    selection->addWidget(m_sessionChoice,1);
    selection->addWidget(import);
    root->addLayout(selection);
    connect(m_sessionChoice,&QComboBox::currentIndexChanged,this,[this] {
        m_controller->select(m_sessionChoice->currentData().toString());
    });
    connect(import,&QPushButton::clicked,this,[this] {
        const auto path=QFileDialog::getOpenFileName(this,"导入姿态JSON或角度JSONL",{},"角度数据 (*.json *.jsonl)");
        if (!path.isEmpty()) m_controller->importAngles(path);
    });
    auto metrics = new QHBoxLayout;
    metrics->setSpacing(16);
    QStringList names = {"最大左膝角度", "左膝 ROM", "峰值角速度", "双膝ROM对称性"};
    for (int i = 0; i < 4; i++) {
        auto card = new CardWidget({}, this, 16);
        card->setFixedHeight(104);
        card->body->setSpacing(5);
        card->body->addWidget(label(names[i], true));
        auto value = label("—");
        value->setObjectName(QString("analysisMetric%1").arg(i));
        value->setProperty("role", "metric");
        if (i == 3)
            value->setStyleSheet("color:#00E5FF;font-size:27px;font-weight:600;");
        m_metrics.append(value);
        card->body->addWidget(value);
        auto delta = label("", true);
        m_metricNotes.append(delta);
        delta->setStyleSheet("font-size:10px;color:#00D776;");
        card->body->addWidget(delta);
        metrics->addWidget(card, 1);
    }
    root->addLayout(metrics);
    auto columns = new QHBoxLayout;
    columns->setSpacing(20);
    auto main = new CardWidget({}, this, 18);
    auto h = new QHBoxLayout;
    m_heading = title("角度 · 时间曲线（合成样例）");
    h->addWidget(m_heading);
    h->addStretch();
    auto legend =
        label("<font color='#00E5FF'>●</font> 左膝　<font color='#FF8800'>●</font> 躯干倾角", true);
    legend->setStyleSheet("font-size:10px;");
    h->addWidget(legend);
    main->body->addLayout(h);
    m_chart = new ChartView;
    m_chart->setObjectName("analysisChart");
    m_chart->setSecondChannel(core::JointAngle::Trunk);
    m_chart->setPosition(9100);
    main->body->addWidget(m_chart, 1);
    m_status = label("", true);
    m_status->setWordWrap(true);
    m_status->setStyleSheet("font-size:11px;color:#A1A1AA;");
    main->body->addWidget(m_status);
    columns->addWidget(main, 1);
    auto right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(20);
    auto score = new CardWidget({}, this, 18);
    score->setFixedHeight(225);
    auto st = title("动作质量评分");
    st->setAlignment(Qt::AlignCenter);
    score->body->addWidget(st);
    m_ring = new ScoreRing;
    m_ring->setMinimumHeight(130);
    score->body->addWidget(m_ring, 1);
    auto desc = m_scoreNote = label("评分规则尚未启用", true);
    desc->setObjectName("analysisScoreNote");
    desc->setStyleSheet("font-size:10px;color:#A1A1AA;");
    desc->setAlignment(Qt::AlignCenter);
    score->body->addWidget(desc);
    right->addWidget(score);
    auto history = new CardWidget("会话最大左膝角", this, 18);
    history->body->setSpacing(12);
    auto historyRows=new QWidget;
    m_history=new QVBoxLayout(historyRows);
    m_history->setContentsMargins(0,0,0,0);
    history->body->addWidget(historyRows);
    auto note = label("按当前会话序列计算；来源标记随会话保存。", true);
    note->setWordWrap(true);
    note->setStyleSheet("font-size:10px;color:#71717A;");
    history->body->addWidget(note);
    history->body->addStretch();
    right->addWidget(history, 1);
    auto actions = new QHBoxLayout;
    actions->setSpacing(10);
    m_report = button("导出报告", "exportReport", "primary");
    m_csv = button("导出角度 CSV", "exportCsv");
    actions->addWidget(m_report);
    actions->addWidget(m_csv);
    right->addLayout(actions);
    auto rightWidget = new QWidget;
    rightWidget->setFixedWidth(300);
    rightWidget->setLayout(right);
    columns->addWidget(rightWidget);
    root->addLayout(columns, 1);
    connect(m_csv, &QPushButton::clicked, this, [this] { exportFile(true); });
    connect(m_report, &QPushButton::clicked, this, [this] { exportFile(false); });
    connect(s, &AppState::sessionChanged, this, &AnalysisPage::refresh);
    connect(s, &AppState::sessionsChanged, this, &AnalysisPage::refresh);
    connect(c, &SessionController::feedback, this, [this](const QString &m, bool ok) {
        m_status->setText(m);
        m_status->setStyleSheet(ok ? "color:#A1A1AA;font-size:11px;"
                                   : "color:#FF6B80;font-size:11px;");
    });
    refresh();
}
void AnalysisPage::refresh() {
    auto a = m_controller->analysis();
    auto s = m_controller->current();
    m_chart->setSamples(s ? s->samples : QVector<core::AngleSample>{}, s ? s->observedSamples : QVector<bool>{});
    QStringList values = {QString::number(a.maximum, 'f', 0) + "°",
                          QString::number(a.rom, 'f', 0) + "°",
                          QString::number(a.peakSpeed, 'f', 0) + "°/s",
                          QString::number(a.symmetryPercent, 'f', 0) + "%"};
    const bool available[]={a.valid,a.valid,a.valid&&a.speedAvailable,a.valid&&a.symmetryAvailable};
    const auto source=s ? (s->sourceLabel()) : QString();
    for (int i = 0; i < 4; i++) {
        m_metrics[i]->setText(available[i] ? values[i] : "—");
        m_metricNotes[i]->setText(available[i] ? source+" · 离线实算" : "有效数据不足");
    }
    m_heading->setText("角度 · 时间曲线（"+source+"）");
    m_ring->setScore(a.valid&&a.scoreAvailable ? a.scorePercent : -1,a.valid ? a.grade : "未评分");
    m_scoreNote->setText((a.scoreAvailable ? QString("工程评分 %1/10 · 圆环按百分制显示").arg(a.scorePercent/10,0,'f',1)
                                         : QString("评分规则尚未启用"))+QString("\n完整动作次数：")+(a.valid ? QString::number(a.repetitions) : "—"));
    m_status->setText(s ? "会话："+s->name+" · "+source+"；陈艺夫离线算法计算。\n规则版本："+a.ruleVersion
                        : "暂无会话，可导入角度文件进行离线分析。");
    if (s&&!a.valid) m_status->setText("当前序列无法分析："+a.error);
    if (s && s->document["metrics"].toObject()["ambiguousTimeFrames"].toInt() > 0)
        m_status->setText(m_status->text() + "\n同毫秒帧组按缺失处理；回放和导出保留全部原始帧。");
    {
        QSignalBlocker block(m_sessionChoice);
        m_sessionChoice->clear();
        for (const auto &session:m_state->sessions)
            m_sessionChoice->addItem(session.name+" · "+(session.loaded ? session.sourceLabel() : "已归档"),session.id);
        m_sessionChoice->setCurrentIndex(m_sessionChoice->findData(m_state->sessionId));
    }
    while (auto item=m_history->takeAt(0)) { delete item->widget(); delete item; }
    for (const auto &session:m_state->sessions.mid(0,3)) {
        auto provider=OfflineAnalysisAdapter{};
        const auto metrics=provider.analyze(session.samples);
        const auto stored = session.document["metrics"].toObject();
        const bool valid = session.archived ? stored["maximum"].isDouble() : metrics.valid;
        const double maximum = session.archived ? stored["maximum"].toDouble() : metrics.maximum;
        auto entry=label(session.name+" · "+(session.loaded ? session.sourceLabel() : "待加载")+"\n"+
                         (valid ? QString::number(maximum,'f',1)+"°" : "不可用"),true);
        entry->setWordWrap(true);
        m_history->addWidget(entry);
    }
    m_csv->setEnabled(s != nullptr);
    m_report->setEnabled(s != nullptr);
}
void AnalysisPage::exportFile(bool csv) {
    auto s = m_controller->current();
    if (!s)
        return;
    QString dir = m_state->config.storagePath;
    QDir().mkpath(dir);
    auto path = QFileDialog::getSaveFileName(
        this, csv ? "导出角度 CSV" : "导出会话报告",
        QDir(dir).filePath("motionDetecter-" + s->id + (csv ? ".csv" : ".html")),
        csv ? "CSV 文件 (*.csv)" : (s->archived ? "HTML 报告 (*.html);;Markdown 摘要 (*.md)" : "HTML 摘要 (*.html)"));
    if (!path.isEmpty()) {
        if (!csv && path.endsWith(".md", Qt::CaseInsensitive)) m_controller->exportReport(path, "markdown");
        else m_controller->exportSample(path, csv);
    }
}
} // namespace ui
