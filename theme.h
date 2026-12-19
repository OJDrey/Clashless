#ifndef THEME_H
#define THEME_H

#include <QIcon>
#include <QWidget>
#include "themepalette.h"

namespace ThemeManager {
Theme saved();
void save(Theme theme);
void apply(Theme theme);
// Роль у спільному стилі: primary для кнопки; title, strong, secondary, success, error, week, weekNow для напису.
void setRole(QWidget *widget, const char *role);
QIcon swatch(const ThemeInfo &theme);
// Зразок кольору предмета.
QIcon colorDot(const QColor &color);
}

#endif // THEME_H
