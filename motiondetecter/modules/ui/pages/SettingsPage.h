#pragma once
#include "app/AppState.h"
#include "modules/ui/controllers/Controllers.h"
#include "modules/ui/widgets/Controls.h"
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
class QTextEdit;
namespace ui {
class SettingsPage : public QWidget {
    Q_OBJECT
  public:
    SettingsPage(AppState *, SettingsController *, QWidget *parent = nullptr);

  private:
    AppState *m_state;
    SettingsController *m_controller;
    QComboBox *m_resolution, *m_fps, *m_protocol;
    QSpinBox *m_threads;
    QLineEdit *m_aiKey, *m_aiBaseUrl, *m_aiModel;
    ToggleField *m_mirror, *m_adaptive;
    QPushButton *m_path;
    QTextEdit *m_storagePath;
    QLabel *m_status;
    bool m_loading = false;
    void load();
    void apply();
};
} // namespace ui
