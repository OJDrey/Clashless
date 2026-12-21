#ifndef WEEKCYCLE_H
#define WEEKCYCLE_H

#include <QDate>
#include <QSettings>
#include "databasemanager.h"

namespace WeekCycle {

inline QDate mondayOf(const QDate &date) {
    return date.addDays(1 - date.dayOfWeek());
}

// Номер тижня в циклі, від 1. Семестр завжди починається з 1-го, без прив'язки до номера тижня в році.
inline int weekNumber(const QDate &date, const QDate &semesterStart, int cycle) {
    const qint64 weeks = mondayOf(semesterStart).daysTo(mondayOf(date)) / 7;
    return static_cast<int>((weeks % cycle + cycle) % cycle) + 1;
}

inline bool isNumerator(const QDate &date, const QDate &semesterStart) {
    return weekNumber(date, semesterStart, 2) == 1;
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
    db.clearReadError();
    const QString saved = db.setting("semesterStart");
    // Непрочитану дату не замінюємо: вона в базі є.
    if (saved.isEmpty() && db.readError().isEmpty()) db.saveSetting("semesterStart", semesterStart().toString(Qt::ISODate));
}

}

#endif // WEEKCYCLE_H
