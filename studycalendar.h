#ifndef STUDYCALENDAR_H
#define STUDYCALENDAR_H

#include <QDate>
#include <QList>
#include <QSet>
#include <QString>
#include "databasemanager.h"

// Пара, що відбувається певного дня.
struct DatedLesson {
    ScheduleRecord record;  // як у розкладі; groupNames - усі групи пари
    QSet<int> groupIds;
    int substituteId = 0;   // хто веде її цього дня замість викладача за розкладом; 0, якщо заміни немає
    QString substituteName;

    int teacherId() const { return substituteId > 0 ? substituteId : record.teacherId; }
    QString teacherName() const { return substituteId > 0 ? substituteName : record.teacherName; }
};

// Розклад за датами: враховує тиждень циклу, навчальні суботи, свята, канікули, кінець семестру й заміни викладачів.
// Заміни та експорт у календар беруть пари звідси, тому завжди показують те саме.
class StudyCalendar {
public:
    StudyCalendar() = default;
    // schedule - увесь розклад: від нього залежить довжина циклу.
    StudyCalendar(const QDate &semesterStart, const SaturdayPeriod &saturdays, const QList<ScheduleRecord> &schedule,
                  const QList<Substitution> &substitutions, const StudyBreaks &breaks = {});
    static StudyCalendar load();  // після збою читання його видно в DatabaseManager::readError()

    QDate semesterStart() const { return m_start; }
    const StudyBreaks &breaks() const { return m_breaks; }
    int cycle() const { return m_cycle; }
    int week(const QDate &date) const;  // номер тижня в циклі, від 1
    QList<DatedLesson> lessonsOn(const QDate &date) const;  // за номером пари; поза семестром, у свята й канікули пар немає
    QString emptyReason(const QDate &date) const;           // чому цього дня немає пар
    // Найближча дата, від from, коли ця пара відбувається; недійсна, якщо такої немає.
    QDate nextDate(const ScheduleRecord &lesson, const QDate &from) const;
    QDate nextLessonDate(int teacherId, const QDate &from) const;  // найближчий день, коли у викладача є пари за розкладом

    const QList<Substitution> &substitutions() const { return m_substitutions; }
    void setSubstitutions(const QList<Substitution> &substitutions) { m_substitutions = substitutions; }
    // Пари, яких стосується заміна. Порожньо, якщо після заміни розклад змінили й такої пари вже немає.
    QList<DatedLesson> lessonsOf(const Substitution &substitution) const;
    // Чому викладач не може провести ще одну пару в цей час; порожньо, якщо може.
    QString busyReason(int teacherId, const QDate &date, int pair) const;
    // Чим заміна розійшлася з розкладом, який відтоді змінили; порожньо, якщо все гаразд.
    QString problem(const Substitution &substitution) const;

private:
    QDate m_start;
    SaturdayPeriod m_saturdays;
    StudyBreaks m_breaks;
    int m_cycle = 2;
    QList<DatedLesson> m_lessons;  // потокова пара один раз
    QList<Substitution> m_substitutions;
};

#endif // STUDYCALENDAR_H
