#ifndef LINEICON_H
#define LINEICON_H

#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QString>

// Лінійні значки з ресурсів. Колір береться з поточної палітри під час малювання,
// тому після зміни теми значки не потрібно створювати знову.
namespace LineIcon {
QIcon get(const QString &name, QPalette::ColorRole role = QPalette::ButtonText);
QIcon colored(const QString &name, const QColor &color);
}

#endif // LINEICON_H
