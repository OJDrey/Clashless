#ifndef ICALENDAR_H
#define ICALENDAR_H

#include <QByteArray>
#include <QDateTime>
#include <QTimeZone>
#include "schedulefilter.h"
#include "studycalendar.h"

// Розклад як файл iCalendar (.ics, RFC 5545), який відкривають Google Календар, Outlook і телефони.
namespace ICalendar {

struct Owner {
    ViewMode mode = ViewMode::Group;  // група або викладач
    int id = 0;
    QString name;
    int subgroup = 0;                 // для групи: лише її спільні пари та пари цієї підгрупи; 0 - усі
};

struct Result {
    QByteArray data;
    int lessons = 0;
    int substitutions = 0;  // скільки з них проводить не той, хто за розкладом
    int changed = 0;        // скільки перенесено або проведено в іншій аудиторії
    int withoutTime = 0;    // скільки пар пропущено, бо для них немає дзвінка
};

// Київський час, у якому складено розклад дзвінків, незалежно від налаштувань комп'ютера.
QTimeZone zone();

// Кожна пара - окрема подія: перенесення, заміни й навчальні суботи не вкладаються в просте повторення.
Result build(const StudyCalendar &calendar, const Owner &owner, const QDate &from, const QDate &to, const QList<BellItem> &bells,
             const QTimeZone &zone, const QDateTime &now);

bool save(const QString &path, const QByteArray &data, QString &error);

QString escaped(QString text);
QByteArray folded(const QByteArray &line);  // рядок не довший за 75 байтів, літери не розрізано

}

#endif // ICALENDAR_H
