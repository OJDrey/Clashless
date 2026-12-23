#ifndef DATABASEUTILS_H
#define DATABASEUTILS_H

#include <QCollator>
#include <QList>
#include <QString>
#include <QStringList>
#include <algorithm>
#include "databasemanager.h"

// Спільне для частин DatabaseManager; решті програми цей файл не потрібен.

// SQLite порівнює коди символів, тому Є, І, Ї опинялися перед А, а Ґ після Я.
// Числа порівнюємо за значенням: аудиторія 9 стоїть перед 101.
inline const QCollator &nameCollator()
{
    static const QCollator collator = [] {
        QCollator c(QLocale(QLocale::Ukrainian, QLocale::Ukraine));
        c.setNumericMode(true);
        return c;
    }();
    return collator;
}

template <typename Item, typename Name>
void sortByName(QList<Item> &items, Name name)
{
    const QCollator &collator = nameCollator();
    std::stable_sort(items.begin(), items.end(), [&](const Item &a, const Item &b) {
        return collator.compare(name(a), name(b)) < 0;
    });
}

inline QString idList(const QList<int> &ids)
{
    QStringList parts;
    for (int id : ids) parts << QString::number(id);
    return parts.join(',');
}

inline const char *scheduleColumnOf(Entity entity)
{
    switch (entity) {
    case Entity::Group: return "group_id";
    case Entity::Teacher: return "teacher_id";
    case Entity::Classroom: return "classroom_id";
    default: return "subject_id";
    }
}

#endif // DATABASEUTILS_H
