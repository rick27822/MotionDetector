#pragma once
#include "app/AppState.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/ChartView.h"
#include "modules/ui/widgets/Controls.h"
#include <QComboBox>
#include <QTableWidget>
#include <QTextBrowser>
namespace ai {
class AiSuggestionService;
}
namespace ui {
class AnalysisPage : public QWidget {
    Q_OBJECT
  public:
    AnalysisPage(AppState *, SessionController *, QWidget *parent = nullptr);
  signals:
    void reviewCycleRequested(qint64 videoMs);

  private:
    AppState *m_state;
    SessionController *m_controller;
    QVector<QLabel *> m_metrics, m_metricNotes, m_metricNames;
    QLabel *m_heading, *m_status, *m_scoreNote, *m_legend;
    QVBoxLayout *m_history;
    QComboBox *m_sessionChoice;
    ScoreRing *m_ring;
    ChartView *m_chart;
    QPushButton *m_csv, *m_report, *m_scoreSettings, *m_scoreCsv;
    QPushButton *m_aiButton;
    QTextBrowser *m_aiAdvice;
    ai::AiSuggestionService *m_aiService;
    QTableWidget *m_cycleScores;
    void refresh();
    QJsonObject aiContext() const;
    void exportFile(bool csv);
    void configureScoring();
};
} // namespace ui
