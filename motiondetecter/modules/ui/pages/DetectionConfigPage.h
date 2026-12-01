#pragma once
#include "app/AppState.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/Controls.h"
#include "modules/ui/controllers/PosePipeline.h"
class QLineEdit;
namespace ui {
class DetectionConfigPage : public QWidget {
    Q_OBJECT
  public:
    DetectionConfigPage(AppState *, SettingsController *, PosePipeline *, QWidget *parent = nullptr);
    UiConfig draft() const;
signals:
    void poseStartRequested(const QString &modelPath, bool synthetic);
    void poseStopRequested();

  private:
    AppState *m_state;
    SliderField *m_conf, *m_smoothing;
    ToggleField *m_interpolate;
    QMap<QString, QPushButton *> m_points;
    QPushButton *m_save, *m_nose;
    QLabel *m_status, *m_count;
    QLineEdit *m_modelPath, *m_runtimePath;
    void load(const UiConfig &);
    void updateCount();
};
} // namespace ui
