#include "AnalysisPage.h"
#include "modules/ui/adapters/OfflineAnalysisAdapter.h"
#include <QDir>
#include <QFileDialog>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include "../../../../modules/analysis/ActionScoring.h"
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
    m_scoreSettings=button("计算 / 调整评分", "configureActionScoring", "primary");
    selection->addWidget(m_scoreSettings);
    connect(m_scoreSettings,&QPushButton::clicked,this,&AnalysisPage::configureScoring);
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
    auto cycleHeading=label("逐次动作评分 · 双击定位录像",true);
    main->body->addWidget(cycleHeading);
    m_cycleScores=new QTableWidget(0,8);
    m_cycleScores->setObjectName("cycleScores");
    m_cycleScores->setHorizontalHeaderLabels({"次数","视频区间(s)","幅度","一致性","躯干","总分","等级","说明"});
    m_cycleScores->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cycleScores->setStyleSheet("QTableWidget{background:#111114;color:#D4D4D8;gridline-color:#303034;font-size:11px;selection-background-color:#342411;}"
        "QHeaderView::section{background:#1C1C21;color:#A1A1AA;border:0;border-right:1px solid #303034;padding:5px;}"
        "QTableCornerButton::section{background:#1C1C21;border:0;}");
    m_cycleScores->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cycleScores->verticalHeader()->hide();
    m_cycleScores->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_cycleScores->horizontalHeader()->setStretchLastSection(true);
    m_cycleScores->setMaximumHeight(170);m_cycleScores->setMinimumHeight(85);
    main->body->addWidget(m_cycleScores);
    connect(m_cycleScores,&QTableWidget::cellDoubleClicked,this,[this](int row,int) {
        const auto item=m_cycleScores->item(row,0);
        if(item)emit reviewCycleRequested(item->data(Qt::UserRole).toLongLong());
    });
    m_status = label("", true);
    m_status->setWordWrap(true);
    m_status->setStyleSheet("font-size:11px;color:#A1A1AA;");
    main->body->addWidget(m_status);
    columns->addWidget(main, 1);
    auto right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(12);
    auto score = new CardWidget({}, this, 18);
    score->setFixedHeight(270);
    auto st = title("动作评分 · 工程试验");
    st->setAlignment(Qt::AlignCenter);
    score->body->addWidget(st);
    m_ring = new ScoreRing;
    m_ring->setObjectName("actionScoreRing");
    m_ring->setMinimumHeight(110);
    score->body->addWidget(m_ring, 1);
    auto desc = m_scoreNote = label("评分规则尚未启用", true);
    desc->setObjectName("analysisScoreNote");
    desc->setStyleSheet("font-size:10px;color:#A1A1AA;");
    desc->setAlignment(Qt::AlignCenter);
    desc->setWordWrap(true);
    score->body->addWidget(desc);
    right->addWidget(score);
    auto history = new CardWidget("会话最大左膝角", this, 18);
    history->body->setSpacing(8);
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
    m_scoreCsv=button("导出逐次评分 CSV", "exportScoresCsv");
    right->addWidget(m_scoreCsv);
    connect(m_scoreCsv,&QPushButton::clicked,this,[this] {
        const auto s=m_controller->current();if(!s)return;
        const auto path=QFileDialog::getSaveFileName(this,"导出逐次评分",QDir(m_state->config.storagePath).filePath("motionDetecter-scores-"+s->id+".csv"),"CSV 文件 (*.csv)");
        if(!path.isEmpty())m_controller->exportScores(path);
    });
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
    m_ring->setScore(a.scoreAvailable ? a.scorePercent : -1,a.scoreAvailable ? a.grade+" · 参考" : "未评分");
    auto numeric=[](const QJsonValue &v) {return v.isDouble()?QString::number(v.toDouble(),'f',1):QString("—");};
    const auto scoring=a.scoring;
    QStringList reasons;for(const auto &r:scoring["reasons"].toArray())reasons<<motion::actionScoringReason(r.toString());
    if(scoring.isEmpty())m_scoreNote->setText("尚未计算 · 点击上方“计算 / 调整评分”\n完整动作次数："+(a.valid?QString::number(a.repetitions):"—"));
    else m_scoreNote->setText(QString("工程参考 %1 /100\n完整周期 %2 · 可评 %3 · 未评 %4\n幅度 %5 · 一致性 %6 · 躯干 %7\n")
        .arg(numeric(scoring["total"])).arg(scoring["completeCycles"].toInt()).arg(scoring["scoredCycles"].toInt()).arg(scoring["unscoredCycles"].toInt())
        .arg(numeric(scoring["romScore"]),numeric(scoring["symmetryScore"]),numeric(scoring["trunkScore"]))+
        (reasons.isEmpty()?QString("二维观测，未经真人评分校准"):reasons.join("；")));
    m_scoreNote->setToolTip(scoring.isEmpty()?QString():scoring["notice"].toString()+"\n规则："+scoring["version"].toString());
    const auto cycles=scoring["cycles"].toArray();m_cycleScores->setRowCount(cycles.size());
    for(int row=0;row<cycles.size();++row) {
        const auto c=cycles[row].toObject();QStringList why;
        for(const auto &r:c["reasons"].toArray())why<<motion::actionScoringReason(r.toString());
        for(const auto &r:c["advice"].toArray())why<<r.toString();
        const QStringList cells={QString::number(row+1),QString("%1–%2").arg(c["startVideoMs"].toDouble()/1000,0,'f',2).arg(c["endVideoMs"].toDouble()/1000,0,'f',2),
            numeric(c["romScore"]),numeric(c["symmetryScore"]),numeric(c["trunkScore"]),numeric(c["total"]),c["grade"].toString(),why.isEmpty()?QString("可评"):why.join("；")};
        for(int col=0;col<cells.size();++col) {auto item=new QTableWidgetItem(cells[col]);item->setToolTip(cells[col]);m_cycleScores->setItem(row,col,item);}
        const auto rule=scoring["rule"].toObject();
        m_cycleScores->item(row,2)->setToolTip(QString("左膝活动范围 %1°；试验目标 %2°").arg(numeric(c["leftRom"]),numeric(rule["targetRomDeg"])));
        m_cycleScores->item(row,3)->setToolTip(QString("左/右活动范围 %1° / %2°；差异率 %3%").arg(numeric(c["leftRom"]),numeric(c["rightRom"]),c["differenceRatio"].isDouble()?QString::number(100*c["differenceRatio"].toDouble(),'f',1):QString("—")));
        m_cycleScores->item(row,4)->setToolTip(QString("最大躯干倾角 %1°；满分≤%2°，零分≥%3°").arg(numeric(c["maxTrunk"]),numeric(rule["trunkGoodDeg"]),numeric(rule["trunkBadDeg"])));
        m_cycleScores->item(row,0)->setData(Qt::UserRole,c["startVideoMs"].toVariant());
    }
    m_status->setText(s ? "会话："+s->name+" · "+source+"；陈艺夫离线算法计算。\n规则版本："+a.ruleVersion
                        : "暂无会话，可导入角度文件进行离线分析。");
    if (s&&!a.valid) m_status->setText("当前序列无法分析："+a.error);
    if (s && s->document["metrics"].toObject()["ambiguousTimeFrames"].toInt() > 0)
        m_status->setText(m_status->text() + "\n同毫秒帧组按缺失处理；回放和导出保留全部原始帧。");
    if(!scoring.isEmpty())m_status->setText(m_status->text()+"\n评分规则："+scoring["version"].toString()+" · 已保存参数快照");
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
    m_scoreSettings->setEnabled(s && s->loaded && !m_state->captureRecording);
    m_scoreCsv->setEnabled(s && s->archived && !scoring.isEmpty());
    m_scoreCsv->setToolTip("归档录像可导出逐次CSV；临时角度导入和UI样例可导出HTML评分报告。");
}
void AnalysisPage::configureScoring() {
    if(!m_controller->current())return;
    QDialog dialog(this);dialog.setObjectName("scoringSettingsDialog");dialog.setWindowTitle("工程试验评分设置");dialog.resize(580,650);
    auto layout=new QVBoxLayout(&dialog);
    auto notice=label("按逐次完整动作计算，综合分只汇总可评周期。参数为工程试验默认值，可调整；结果未经真人评分校准。",true);
    notice->setWordWrap(true);layout->addWidget(notice);
    auto form=new QFormLayout;layout->addLayout(form);
    const auto current=m_controller->scoringRule();
    auto view=new QComboBox;view->setObjectName("scoringView");
    view->addItem("请选择拍摄视角","unconfirmed");view->addItem("侧面（双侧及躯干角度须完整）","side");
    view->addItem("斜侧面（双侧及躯干角度须完整）","oblique");view->addItem("正面（辅助计次；仅观测一致性分项）","front");
    view->setCurrentIndex(view->findData(current["view"].toString()));form->addRow("拍摄视角",view);
    QHash<QString,QDoubleSpinBox*> fields;
    auto field=[&](const QString &name,const QString &key,double low,double high,const QString &suffix,int decimals=1,double scale=1) {
        auto spin=new QDoubleSpinBox;spin->setObjectName("score_"+key);spin->setRange(low,high);spin->setDecimals(decimals);spin->setSuffix(suffix);
        spin->setValue(current[key].toDouble()*scale);spin->setProperty("scale",scale);fields[key]=spin;form->addRow(name,spin);
    };
    field("左膝目标活动范围","targetRomDeg",1,180,"°");
    field("左右幅度差异满分阈值","symmetryGood",0,99,"%",1,100);
    field("左右幅度差异零分阈值","symmetryBad",1,100,"%",1,100);
    field("躯干倾角满分阈值","trunkGoodDeg",0,89,"°");field("躯干倾角零分阈值","trunkBadDeg",1,90,"°");
    field("幅度权重","romWeight",1,100,"");field("一致性权重","symmetryWeight",1,100,"");field("躯干权重","trunkWeight",1,100,"");
    field("A 等级最低分","gradeA",1,100," /100");field("B 等级最低分","gradeB",0,99," /100");
    field("正面恢复站立比例","frontStandingRatio",10,100,"%",1,100);
    field("正面下蹲识别比例","frontBottomRatio",1,99,"%",1,100);
    auto hint=label("正面比例相对于开始站立时的髋—踝垂直距离；使用固定机位、同一人物。正面不输出蹲深、躯干分或综合分。",true);
    hint->setWordWrap(true);layout->addWidget(hint);
    auto error=label("");error->setObjectName("scoringRuleError");error->setWordWrap(true);error->setStyleSheet("color:#FF6B80;");layout->addWidget(error);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setText("计算并保存");buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        auto rule=current;rule["view"]=view->currentData().toString();
        for(auto i=fields.begin();i!=fields.end();++i)rule[i.key()]=i.value()->value()/i.value()->property("scale").toDouble();
        QJsonObject checked;const auto result=motion::normalizeActionScoringRule(rule,checked);
        if(!result.ok() || view->currentData()=="unconfirmed") {error->setText(result.ok()?"请选择拍摄视角。":result.message);return;}
        if(m_controller->scoreCurrent(checked))dialog.accept();
    });
    dialog.exec();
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
