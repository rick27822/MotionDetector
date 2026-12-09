#pragma once
#include "app/AppState.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/ChartView.h"
#include "modules/ui/widgets/Controls.h"
#include <QComboBox>
#include <QTableWidget>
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
    QVector<QLabel *> m_metrics, m_metricNotes;
    QLabel *m_heading, *m_status, *m_scoreNote;
    QVBoxLayout *m_history;
    QComboBox *m_sessionChoice;
    ScoreRing *m_ring;
    ChartView *m_chart;
    QPushButton *m_csv, *m_report, *m_scoreSettings, *m_scoreCsv;
    QTableWidget *m_cycleScores;
    void refresh();
    void exportFile(bool csv);
    void configureScoring();
};
} // namespace ui
