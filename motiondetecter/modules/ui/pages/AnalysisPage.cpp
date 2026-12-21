#include "AnalysisPage.h"
#include "modules/ui/ExerciseDisplay.h"
#include "modules/ui/theme/Theme.h"
#include "modules/ui/adapters/OfflineAnalysisAdapter.h"
#include "modules/ai/AiSuggestionService.h"
#include <QDir>
#include <QFileDialog>
#include <QProgressBar>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include "../../../../modules/analysis/ActionScoring.h"
namespace ui {
AnalysisPage::AnalysisPage(AppState *s, SessionController *c, QWidget *p)
    : QWidget(p), m_state(s), m_controller(c) {
    setObjectName("page");
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto scroll = new QScrollArea;
    scroll->setObjectName("analysisScroll");
    scroll->setWidgetResizable(true);
    auto content = new QWidget;
    auto root = new QVBoxLayout(content);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(14);
    scroll->setWidget(content);
    outer->addWidget(scroll);

    auto sessionCard = new CardWidget({}, content, 12);
    auto selection=new QHBoxLayout;
    selection->addWidget(title("训练会话"));
    m_sessionChoice=new QComboBox;
    m_sessionChoice->setObjectName("analysisSession");
    m_sessionChoice->setAccessibleName("训练会话");
    m_sessionChoice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_sessionChoice->setMinimumContentsLength(12);
    m_sessionChoice->setPlaceholderText("暂无已归档会话");
    auto import=button("导入角度文件", "importAnalysisAngles");
    selection->addWidget(m_sessionChoice,1);
    selection->addWidget(import);
    sessionCard->body->addLayout(selection);
    root->addWidget(sessionCard);
    connect(m_sessionChoice,&QComboBox::currentIndexChanged,this,[this] {
        m_controller->select(m_sessionChoice->currentData().toString());
    });
    connect(import,&QPushButton::clicked,this,[this] {
        const auto title = QString("导入%1角度文件").arg(motion::exerciseName(m_state->exercise));
        const auto path=QFileDialog::getOpenFileName(this,title,{},"角度数据 (*.json *.jsonl)");
        if (!path.isEmpty()) m_controller->importAngles(path);
    });
    auto metrics = new QHBoxLayout;
    metrics->setSpacing(12);
    QStringList names = {"最大左膝角度", "左膝 ROM", "峰值角速度", "双膝ROM对称性"};
    for (int i = 0; i < 4; i++) {
        auto card = new CardWidget({}, content, 12);
        card->body->setSpacing(4);
        auto metricName = label(names[i], true);
        metricName->setWordWrap(true);
        m_metricNames.append(metricName);
        card->body->addWidget(metricName);
        auto value = label("—");
        value->setObjectName(QString("analysisMetric%1").arg(i));
        value->setProperty("role", "metric");
        if (i == 3)
            value->setStyleSheet(QString("color:%1;").arg(Cyan.name()));
        m_metrics.append(value);
        card->body->addWidget(value);
        auto delta = label("", true);
        m_metricNotes.append(delta);
        delta->setWordWrap(true);
        card->body->addWidget(delta);
        metrics->addWidget(card, 1);
    }
    root->addLayout(metrics);
    auto columns = new QHBoxLayout;
    columns->setSpacing(14);
    auto left = new QVBoxLayout;
    left->setSpacing(14);
    auto main = new CardWidget({}, content, 14);
    m_heading = title("角度 · 时间曲线");
    m_heading->setWordWrap(true);
    m_legend = label({}, true);
    m_legend->setWordWrap(true);
    main->body->setSpacing(6);
    main->body->addWidget(m_heading);
    main->body->addWidget(m_legend);
    m_chart = new ChartView;
    m_chart->setObjectName("analysisChart");
    m_chart->setMinimumHeight(210);
    m_chart->setSecondChannel(core::JointAngle::Trunk);
    m_chart->setPosition(9100);
    main->body->addWidget(m_chart, 1);
    left->addWidget(main, 2);

    auto cycles = new CardWidget({}, content, 14);
    auto cycleHeader = new QHBoxLayout;
    cycleHeader->addWidget(title("逐次动作评分"), 1);
    m_scoreSettings=button("计算 / 调整评分", "configureActionScoring");
    cycleHeader->addWidget(m_scoreSettings);
    cycles->body->addLayout(cycleHeader);
    cycles->body->addWidget(label("双击评分行可定位录像。", true));
    connect(m_scoreSettings,&QPushButton::clicked,this,&AnalysisPage::configureScoring);
    m_cycleScores=new QTableWidget(0,8);
    m_cycleScores->setObjectName("cycleScores");
    m_cycleScores->setHorizontalHeaderLabels({"次数","视频区间(s)","幅度","一致性","躯干","总分","等级","说明"});
    m_cycleScores->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cycleScores->setAlternatingRowColors(true);
    m_cycleScores->setShowGrid(false);
    m_cycleScores->setWordWrap(false);
    m_cycleScores->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cycleScores->verticalHeader()->hide();
    m_cycleScores->verticalHeader()->setDefaultSectionSize(28);
    m_cycleScores->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_cycleScores->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    m_cycleScores->horizontalHeader()->setMinimumSectionSize(36);
    m_cycleScores->setMinimumHeight(115);
    cycles->body->addWidget(m_cycleScores, 1);
    connect(m_cycleScores,&QTableWidget::cellDoubleClicked,this,[this](int row,int) {
        const auto item=m_cycleScores->item(row,0);
        if(item)emit reviewCycleRequested(item->data(Qt::UserRole).toLongLong());
    });
    m_status = label("", true);
    m_status->setWordWrap(true);
    cycles->body->addWidget(m_status);
    left->addWidget(cycles, 1);

    auto history = new CardWidget("最近会话", content, 14);
    auto historyRows = new QWidget;
    m_history = new QVBoxLayout(historyRows);
    m_history->setContentsMargins(0, 0, 0, 0);
    m_history->setSpacing(8);
    history->body->addWidget(historyRows);
    left->addWidget(history);
    columns->addLayout(left, 1);

    auto right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(14);
    auto score = new CardWidget("动作质量评分", content, 14);
    score->body->setSpacing(6);
    m_ring = new ScoreRing;
    m_ring->setObjectName("actionScoreRing");
    m_ring->setFixedHeight(112);
    score->body->addWidget(m_ring);
    auto desc = m_scoreNote = label("评分规则尚未启用", true);
    desc->setObjectName("analysisScoreNote");
    desc->setAlignment(Qt::AlignCenter);
    desc->setWordWrap(true);
    score->body->addWidget(desc);
    right->addWidget(score);
    auto aiCard = new CardWidget({}, content, 14);
    aiCard->body->setSpacing(8);
    auto aiHeader = new QHBoxLayout;
    aiHeader->addWidget(title("AI 动作建议"), 1);
    m_aiButton = button("生成 AI 建议", "generateAiAdvice", "primary");
    aiHeader->addWidget(m_aiButton);
    aiCard->body->addLayout(aiHeader);
    m_aiAdvice = new QTextBrowser;
    m_aiAdvice->setObjectName("aiActionAdvice");
    m_aiAdvice->setReadOnly(true);
    m_aiAdvice->setOpenExternalLinks(false);
    m_aiAdvice->setMarkdown("配置 API Key 后，可根据当前会话的动作指标生成训练建议。");
    m_aiAdvice->setMinimumHeight(216);
    m_aiAdvice->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_aiAdvice->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_aiAdvice->document()->setDefaultStyleSheet("p, li { line-height: 145%; }");
    aiCard->body->addWidget(m_aiAdvice, 1);
    right->addWidget(aiCard, 1);
    auto exports = new CardWidget({}, this, 10);
    auto actions = new QHBoxLayout;
    actions->setSpacing(10);
    actions->addWidget(title("导出当前会话"));
    actions->addStretch();
    m_report = button("导出报告", "exportReport");
    m_csv = button("导出角度 CSV", "exportCsv");
    actions->addWidget(m_report);
    actions->addWidget(m_csv);
    m_scoreCsv=button("导出逐次评分 CSV", "exportScoresCsv");
    actions->addWidget(m_scoreCsv);
    exports->body->addLayout(actions);
    auto exportFooter = new QVBoxLayout;
    exportFooter->setContentsMargins(20, 0, 20, 12);
    exportFooter->addWidget(exports);
    outer->addLayout(exportFooter);
    connect(m_scoreCsv,&QPushButton::clicked,this,[this] {
        const auto s=m_controller->current();if(!s)return;
        const auto path=QFileDialog::getSaveFileName(this,"导出逐次评分",QDir(m_state->config.storagePath).filePath("motionDetecter-scores-"+s->id+".csv"),"CSV 文件 (*.csv)");
        if(!path.isEmpty())m_controller->exportScores(path);
    });
    auto rightWidget = new QWidget;
    rightWidget->setMinimumWidth(270);
    rightWidget->setMaximumWidth(344);
    rightWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    rightWidget->setLayout(right);
    columns->setStretch(0, 2);
    columns->addWidget(rightWidget, 1);
    root->addLayout(columns, 1);
    connect(m_csv, &QPushButton::clicked, this, [this] { exportFile(true); });
    connect(m_report, &QPushButton::clicked, this, [this] { exportFile(false); });
    m_aiService = new ai::AiSuggestionService(this);
    connect(m_aiButton, &QPushButton::clicked, this, [this] {
        const auto session = m_controller->current();
        const auto metrics = m_controller->analysis();
        if (!session || !metrics.valid) {
            m_aiAdvice->setMarkdown("当前会话没有足够的有效动作数据，暂时无法生成建议。");
            return;
        }
        m_aiAdvice->setPlainText("正在请求 AI 建议…");
        m_aiService->request(m_state->config.aiApiKey, m_state->config.aiBaseUrl,
                             m_state->config.aiModel, aiContext());
    });
    connect(m_aiService, &ai::AiSuggestionService::busyChanged, this, [this](bool busy) {
        m_aiButton->setEnabled(!busy && m_controller->current() != nullptr);
        m_aiButton->setText(busy ? "正在生成…" : "生成 AI 建议");
    });
    connect(m_aiService, &ai::AiSuggestionService::suggestionsReady, this, [this](const QString &text) {
        m_aiAdvice->setMarkdown(text);
        m_aiAdvice->setToolTip("建议由配置的 AI 接口生成，结合当前会话指标。请结合实际动作判断。");
    });
    connect(m_aiService, &ai::AiSuggestionService::requestFailed, this, [this](const QString &message) {
        m_aiAdvice->setMarkdown("**生成失败**\n\n" + message);
        m_aiAdvice->setToolTip(message);
    });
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
    if (m_aiService) m_aiService->cancel();
    auto a = m_controller->analysis();
    auto s = m_controller->current();
    const auto exercise = s ? s->exercise : motion::Exercise::Squat;
    const bool pushUp = exercise == motion::Exercise::PushUp;
    const bool lunge = motion::isLunge(exercise);
    const auto primaryLabel = primaryExerciseLabel(exercise);
    m_metricNames[0]->setText("最大" + primaryLabel + "角度");
    m_metricNames[1]->setText(primaryLabel + " ROM");
    m_metricNames[3]->setText(lunge ? "完成次数" : pushUp ? "双肘 ROM 对称性" : "双膝 ROM 对称性");
    m_chart->setFirstChannel(primaryExerciseAngle(exercise));
    m_chart->setSecondChannel(pushUp || lunge ? secondaryExerciseAngle(exercise) : core::JointAngle::Trunk);
    m_legend->setText(QString("<font color='%1'>●</font> %2　<font color='%3'>●</font> %4")
                         .arg(Cyan.name(), primaryLabel, (pushUp || lunge ? SecondarySeries : Orange).name(),
                              pushUp || lunge ? secondaryExerciseLabel(exercise) : QString("躯干倾角")));
    m_cycleScores->horizontalHeaderItem(2)->setText(lunge ? "前膝幅度" : "幅度");
    m_cycleScores->setColumnHidden(3, lunge);
    m_cycleScores->horizontalHeaderItem(4)->setText(pushUp ? "身体对齐" : "躯干");
    m_chart->setSamples(s ? s->samples : QVector<core::AngleSample>{}, s ? s->observedSamples : QVector<bool>{});
    QStringList values = {QString::number(a.maximum, 'f', 0) + "°",
                          QString::number(a.rom, 'f', 0) + "°",
                          QString::number(a.peakSpeed, 'f', 0) + "°/s",
                          lunge ? QString::number(a.repetitions) + " 次" : QString::number(a.symmetryPercent, 'f', 0) + "%"};
    const bool available[]={a.valid,a.valid,a.valid&&a.speedAvailable,a.valid&&(lunge||a.symmetryAvailable)};
    const auto source=s ? (s->sourceLabel()) : QString();
    for (int i = 0; i < 4; i++) {
        m_metrics[i]->setText(available[i] ? values[i] : "—");
        m_metricNotes[i]->setText(available[i] ? source+" · 离线实算" : "有效数据不足");
    }
    m_heading->setText(source.isEmpty() ? "角度 · 时间曲线" : "角度 · 时间曲线（"+source+"）");
    m_ring->setScore(a.scoreAvailable ? a.scorePercent : -1,a.scoreAvailable ? a.grade+" · 参考" : "未评分");
    auto numeric=[](const QJsonValue &v) {return v.isDouble()?QString::number(v.toDouble(),'f',1):QString("—");};
    const auto scoring=a.scoring;
    QStringList reasons;for(const auto &r:scoring["reasons"].toArray())reasons<<motion::actionScoringReason(r.toString());
    if(scoring.isEmpty())m_scoreNote->setText("尚未计算评分\n完整动作次数："+(a.valid?QString::number(a.repetitions):"—"));
    else m_scoreNote->setText(QString("动作质量 %1 /100\n完整周期 %2 · 可评 %3 · 未评 %4\n")
        .arg(numeric(scoring["total"])).arg(scoring["completeCycles"].toInt()).arg(scoring["scoredCycles"].toInt()).arg(scoring["unscoredCycles"].toInt())
        + (lunge ? QString("前膝幅度 %1 · 躯干控制 %2\n").arg(numeric(scoring["romScore"]),numeric(scoring["trunkScore"]))
                 : QString("幅度 %1 · 一致性 %2 · %3 %4\n")
                       .arg(numeric(scoring["romScore"]),numeric(scoring["symmetryScore"]),pushUp?"身体对齐":"躯干",numeric(scoring["trunkScore"]))) +
        (reasons.isEmpty()?QString("评分基于当前姿态观测数据"):reasons.join("；")));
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
        m_cycleScores->item(row,2)->setToolTip(QString("%1活动范围 %2°；参考目标 %3°")
            .arg(primaryLabel,numeric(c[lunge?"frontRom":"leftRom"]),numeric(rule["targetRomDeg"])));
        m_cycleScores->item(row,3)->setToolTip(QString("左/右活动范围 %1° / %2°；差异率 %3%").arg(numeric(c["leftRom"]),numeric(c["rightRom"]),c["differenceRatio"].isDouble()?QString::number(100*c["differenceRatio"].toDouble(),'f',1):QString("—")));
        m_cycleScores->item(row,4)->setToolTip(QString(pushUp ? "肩—髋—膝最大偏离 %1°；满分≤%2°，零分≥%3°" : "最大躯干倾角 %1°；满分≤%2°，零分≥%3°").arg(numeric(c[pushUp?"maxBodyDeviationDeg":"maxTrunk"]),numeric(rule["trunkGoodDeg"]),numeric(rule["trunkBadDeg"])));
        m_cycleScores->item(row,0)->setData(Qt::UserRole,c["startVideoMs"].toVariant());
    }
    m_status->setText(s ? "会话："+s->name+" · "+source+"；本地分析服务计算。\n规则版本："+a.ruleVersion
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
    if (m_state->sessions.isEmpty())
        m_history->addWidget(label("暂无会话", true));
    for (const auto &session:m_state->sessions.mid(0,3)) {
        auto provider=OfflineAnalysisAdapter(session.exercise);
        const auto metrics=provider.analyze(session.samples);
        const auto stored = session.document["metrics"].toObject();
        const bool valid = session.archived ? stored["maximum"].isDouble() : metrics.valid;
        const double maximum = session.archived ? stored["maximum"].toDouble() : metrics.maximum;
        auto entry=label(session.name+" · "+(session.loaded ? session.sourceLabel() : "待加载")+"\n"+
                         (valid ? "最大" + primaryExerciseLabel(session.exercise) + "角 " + QString::number(maximum,'f',1)+"°" : "不可用"),true);
        entry->setWordWrap(true);
        entry->setTextFormat(Qt::PlainText);
        m_history->addWidget(entry);
    }
    m_csv->setEnabled(s != nullptr);
    m_report->setEnabled(s != nullptr);
    m_scoreSettings->setEnabled(s && s->loaded && !m_state->captureRecording);
    m_scoreCsv->setEnabled(s && s->archived && !scoring.isEmpty());
    m_scoreCsv->setToolTip("归档录像可导出逐次评分 CSV。");
    m_aiButton->setEnabled(s && a.valid);
    m_aiButton->setText("生成 AI 建议");
    m_aiAdvice->setMarkdown(s && a.valid
                                ? "点击“生成 AI 建议”，让 AI 根据当前会话指标给出训练调整建议。"
                                : "当前会话没有足够的有效动作数据，暂时无法生成建议。");
}
QJsonObject AnalysisPage::aiContext() const {
    const auto session = m_controller->current();
    const auto metrics = m_controller->analysis();
    const auto exercise = session ? session->exercise : motion::Exercise::Squat;
    const bool pushUp = exercise == motion::Exercise::PushUp;
    const bool lunge = motion::isLunge(exercise);
    QJsonObject context{{"sessionName", session ? session->name : QString()},
                        {"source", session ? session->sourceLabel() : QString()},
                        {"actionType", motion::exerciseId(exercise)},
                        {"actionName", motion::exerciseName(exercise)},
                        {"valid", metrics.valid},
                        {"repetitions", static_cast<double>(metrics.repetitions)},
                        {lunge?"maximumFrontKneeAngleDeg":pushUp?"maximumLeftElbowAngleDeg":"maximumLeftKneeAngleDeg", metrics.maximum},
                        {lunge?"frontKneeRomDeg":pushUp?"leftElbowRomDeg":"leftKneeRomDeg", metrics.rom},
                        {"peakAngularSpeedDegPerSec", metrics.speedAvailable ? metrics.peakSpeed : QJsonValue()},
                        {pushUp?"elbowSymmetryPercent":"kneeSymmetryPercent", metrics.symmetryAvailable ? metrics.symmetryPercent : QJsonValue()},
                        {"score", metrics.scoreAvailable ? metrics.scorePercent : QJsonValue()},
                        {"grade", metrics.grade},
                        {"ruleVersion", metrics.ruleVersion}};
    if (pushUp)
        context["bodyAlignmentBasis"] = "身体对齐分（trunkScore）依据二维侧面肩—髋—膝夹角偏离180°的程度";
    if (lunge) {
        context["actionType"] = "lunge";
        context["frontLeg"] = exercise == motion::Exercise::LungeRight ? "right" : "left";
        context.remove("kneeSymmetryPercent");
    }
    if (!metrics.scoring.isEmpty()) {
        QJsonObject scoring = metrics.scoring;
        auto cycles = scoring.value("cycles").toArray();
        if (cycles.size() > 12) {
            QJsonArray limited;
            for (int i = 0; i < 12; ++i) limited.append(cycles.at(i));
            cycles = limited;
        }
        scoring["cycles"] = cycles;
        context["scoring"] = scoring;
    }
    return context;
}
void AnalysisPage::configureScoring() {
    if(!m_controller->current())return;
    QDialog dialog(this);dialog.setObjectName("scoringSettingsDialog");dialog.setWindowTitle("评分规则设置");dialog.resize(580,650);
    auto layout=new QVBoxLayout(&dialog);
    auto notice=label("按逐次完整动作计算，综合分只汇总可评周期。你可以根据训练目标调整评分参数。",true);
    notice->setWordWrap(true);layout->addWidget(notice);
    auto form=new QFormLayout;layout->addLayout(form);
    const auto current=m_controller->scoringRule();
    const auto exercise = m_controller->current()->exercise;
    const bool pushUp = exercise == motion::Exercise::PushUp;
    const bool lunge = motion::isLunge(exercise);
    const bool squat = exercise == motion::Exercise::Squat;
    auto view=new QComboBox;view->setObjectName("scoringView");
    view->addItem("请选择拍摄视角","unconfirmed");
    view->addItem(pushUp ? "左侧面（左肘和左髋须可见）" : "侧面（双膝和躯干须可见）","side");
    view->addItem(pushUp ? "左斜侧面（左肘和左髋须可见）" : "斜侧面（双膝和躯干须可见）","oblique");
    if (squat) view->addItem("正面（辅助计次；仅观测一致性分项）","front");
    view->setCurrentIndex(view->findData(current["view"].toString()));form->addRow("拍摄视角",view);
    QHash<QString,QDoubleSpinBox*> fields;
    auto field=[&](const QString &name,const QString &key,double low,double high,const QString &suffix,int decimals=1,double scale=1) {
        auto spin=new QDoubleSpinBox;spin->setObjectName("score_"+key);spin->setRange(low,high);spin->setDecimals(decimals);spin->setSuffix(suffix);
        spin->setValue(current[key].toDouble()*scale);spin->setProperty("scale",scale);fields[key]=spin;form->addRow(name,spin);
    };
    field(primaryExerciseLabel(exercise)+"目标活动范围","targetRomDeg",1,180,"°");
    if (squat) field("左右幅度差异满分阈值","symmetryGood",0,99,"%",1,100);
    if (squat) field("左右幅度差异零分阈值","symmetryBad",1,100,"%",1,100);
    field(pushUp?"身体偏离满分阈值":"躯干倾角满分阈值","trunkGoodDeg",0,89,"°");field(pushUp?"身体偏离零分阈值":"躯干倾角零分阈值","trunkBadDeg",1,90,"°");
    field("幅度权重","romWeight",1,100,"");if (squat) field("一致性权重","symmetryWeight",1,100,"");field(pushUp?"身体对齐权重":"躯干权重","trunkWeight",1,100,"");
    field("A 等级最低分","gradeA",1,100," /100");field("B 等级最低分","gradeB",0,99," /100");
    if (squat) field("正面恢复站立比例","frontStandingRatio",10,100,"%",1,100);
    if (squat) field("正面下蹲识别比例","frontBottomRatio",1,99,"%",1,100);
    auto hint=label(lunge ? "前后腿分工不同。评分使用前膝活动幅度和躯干倾角，建议使用固定的侧面或斜侧面机位。"
                        : pushUp ? "按左肘活动幅度和肩—髋—膝对齐程度计算参考分。双肘一致性在两侧可见时显示，不计入总分。"
                                 : "正面比例相对于开始站立时的髋—踝垂直距离；使用固定机位、同一人物。正面不输出蹲深、躯干分或综合分。",true);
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
