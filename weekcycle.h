#ifndef WEEKCYCLE_H
#define WEEKCYCLE_H

#include <QDate>
#include <QSettings>
#include "databasemanager.h"

namespace WeekCycle {

inline QDate mondayOf(const QDate &date) {
    return date.addDays(1 - date.dayOfWeek());
}

// Перший тиждень семестру завжди є чисельником, далі тижні чергуються без прив'язки до номера тижня в році.
inline bool isNumerator(const QDate &date, const QDate &semesterStart) {
    const qint64 weeks = mondayOf(semesterStart).daysTo(mondayOf(date)) / 7;
    return weeks % 2 == 0;
}

// Типова точка відліку збігається з чергуванням, яке програма показувала у 2026 році.
inline QDate defaultSemesterStart() {
    return QDate(2026, 9, 7);
}

// Дата зберігається в базі, щоб переноситися разом із резервною копією.
// У версії 1.6.3 і старіших вона була лише в налаштуваннях комп'ютера, тому їх читаємо, якщо в базі дати немає.
inline QDate semesterStart() {
    const QDate inDatabase = QDate::fromString(DatabaseManager::instance().setting("semesterStart"), Qt::ISODate);
    if (inDatabase.isValid()) return inDatabase;

    QSettings settings("SmartSchedule", "SmartSchedule");
    const QDate local = QDate::fromString(settings.value("semesterStart").toString(), Qt::ISODate);
    return local.isValid() ? local : defaultSemesterStart();
}

inline bool saveSemesterStart(const QDate &date) {
    const QString text = date.toString(Qt::ISODate);
    QSettings settings("SmartSchedule", "SmartSchedule");
    settings.setValue("semesterStart", text);
    return DatabaseManager::instance().saveSetting("semesterStart", text);
}

// Записує чинну дату в базу, у якій її ще немає, щоб вона потрапила до наступної резервної копії.
inline void rememberSemesterStart() {
    auto &db = DatabaseManager::instance();
    if (db.setting("semesterStart").isEmpty()) db.saveSetting("semesterStart", semesterStart().toString(Qt::ISODate));
}

}

#endif // WEEKCYCLE_H
