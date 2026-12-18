#ifndef WEEKCYCLE_H
#define WEEKCYCLE_H

#include <QDate>
#include <QSettings>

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

inline QDate semesterStart() {
    QSettings settings("SmartSchedule", "SmartSchedule");
    const QDate saved = QDate::fromString(settings.value("semesterStart").toString(), Qt::ISODate);
    return saved.isValid() ? saved : defaultSemesterStart();
}

inline void saveSemesterStart(const QDate &date) {
    QSettings settings("SmartSchedule", "SmartSchedule");
    settings.setValue("semesterStart", date.toString(Qt::ISODate));
}

}

#endif // WEEKCYCLE_H
