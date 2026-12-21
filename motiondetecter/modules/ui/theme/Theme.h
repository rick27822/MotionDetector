#pragma once
#include <QColor>
#include <QIcon>
class QApplication;
namespace ui {
inline const QColor Orange{"#FFAB61"}, Cyan{"#60D7E3"}, Muted{"#A7AFBA"}, SecondarySeries{"#A9A9CD"};
void initializeResources();
void applyTheme(QApplication &app);
QIcon icon(const QString &name, QColor color = Muted);
} // namespace ui
