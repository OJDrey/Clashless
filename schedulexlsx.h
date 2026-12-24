#ifndef SCHEDULEXLSX_H
#define SCHEDULEXLSX_H

#include <QList>
#include <QString>
#include <QStringList>
#include "databasemanager.h"
#include "schedulefilter.h"

// Розклад у файлі Excel: сітка «пари × дні» на кожному аркуші й аркуш «Дані», з якого файл імпортують назад.
namespace ScheduleXlsx {

struct Sheet {
    QString name;  // назва аркуша; недозволені в Excel знаки замінюються, повтори отримують номер
    QString title;
    QString subtitle;
    QList<ScheduleRecord> records;
};

struct Book {
    QList<Sheet> sheets;
    QList<BellItem> bells;
    int days = WeekDays;
    SaturdayPeriod saturdays;
    ViewMode mode = ViewMode::Group;
    ScheduleFilter filter;       // пари, які не підходять, сірі
    QList<QStringList> data;     // рядки аркуша «Дані» разом із заголовком
};

bool save(const Book &book, const QString &path, QString &error);

}

#endif // SCHEDULEXLSX_H
