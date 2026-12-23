#ifndef SCHEDULESITE_H
#define SCHEDULESITE_H

#include <QList>
#include <QString>
#include "studycalendar.h"

// Сторінка з розкладами груп для сайту: один файл .html, який нічого не завантажує з мережі й нічого туди не надсилає.
namespace ScheduleSite {

struct Group {
    GroupItem item;
    QList<ScheduleRecord> records;  // повний розклад, на всі тижні
};

struct Page {
    QString title;
    QDate created;
    QList<BellItem> bells;
    int days = WeekDays;
    SaturdayPeriod saturdays;
    QList<Group> groups;
};

// Без JavaScript на сторінці видно всі групи одну за одною, з ним - лише вибрану. Адреса зі «#g<id>» відкриває одразу потрібну групу.
QString html(const Page &page, const StudyCalendar &calendar);
bool save(const QString &path, const QString &html, QString &error);

}

#endif // SCHEDULESITE_H
