#pragma once

#include "app/AppState.h"
#include "modules/ui/controllers/Controllers.h"
#include <QLabel>
#include <QWidget>

namespace ui {
class RealtimePage;

class DevicePage : public QWidget {
    Q_OBJECT
  public:
    DevicePage(AppState *, DeviceController *, RealtimePage *, QWidget *parent = nullptr);

  private:
    AppState *m_state;
    QLabel *m_status;
};
} // namespace ui
