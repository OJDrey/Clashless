#ifndef LESSONACTIONS_H
#define LESSONACTIONS_H

#include <QList>
#include <QString>
#include "databasemanager.h"

class QWidget;

// Спільне для вікна пари й перетягування: питання про потік і зауваження, а потім запис у базу.
namespace LessonActions {

// planned - записи, якими стане пара; previous - її наявні записи, порожньо для нової; replacedIds - які записи замінити.
// Помилку читання бази, що сталася під час підготовки planned, перевіряємо тут.
bool save(QWidget *parent, const QString &action, const ScheduleRecord &lesson, QList<ScheduleRecord> planned,
          const QList<ScheduleRecord> &previous, const QList<int> &replacedIds);

// Переносить пару в інший час, потокову - для всіх її груп.
bool move(QWidget *parent, int recordId, int day, int pair);

}

#endif // LESSONACTIONS_H
