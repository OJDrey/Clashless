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

// Кінець семестру для полів із датами: вказаний користувачем або типовий, 16 тижнів.
inline QDate lastDay(const QDate &start, const StudyBreaks &breaks) {
    return breaks.semesterEnd.isValid() ? breaks.semesterEnd : start.addDays(16 * 7 - 1);
}

// Недійсний кінець означає, що його не вказано. Обидві дати записуються разом або не записується жодна.
inline bool saveSemester(const QDate &start, const QDate &end) {
    auto &db = DatabaseManager::instance();
    const QString text = start.toString(Qt::ISODate);
    if (!db.beginTransaction()) return false;
    if (!db.saveSetting("semesterStart", text) || !db.saveSetting("semesterEnd", end.isValid() ? end.toString(Qt::ISODate) : QString(""))
        || !db.commitTransaction()) {
        db.rollbackTransaction();
        return false;
    }
    QSettings settings("SmartSchedule", "SmartSchedule");
    settings.setValue("semesterStart", text);
    return true;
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
