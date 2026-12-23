#ifndef STUDYCALENDAR_H
#define STUDYCALENDAR_H

#include <QDate>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include "databasemanager.h"

// Пара, що відбувається певного дня.
struct DatedLesson {
    ScheduleRecord record;  // день, пара й аудиторія - справжні, решта як у розкладі; groupNames - усі групи пари
    QSet<int> groupIds;
    int students = 0;       // усіх груп разом; груп, для яких кількість невідома, тут немає
    int substituteId = 0;   // хто веде її цього дня замість викладача за розкладом; 0, якщо заміни немає
    QString substituteName;
    QDate date;
    LessonChange change;    // без дати, якщо разової зміни немає
    QString plannedRoom;    // аудиторія за розкладом

    int teacherId() const { return substituteId > 0 ? substituteId : record.teacherId; }
    QString teacherName() const { return substituteId > 0 ? substituteName : record.teacherName; }
    bool isChanged() const { return change.date.isValid(); }
    bool isMoved() const { return change.isMoved(); }
    bool hasOtherRoom() const { return change.classroomId > 0; }
    // Місце в розкладі: за ним пару впізнають заміни, разові зміни й мітка події в календарі.
    QDate plannedDate() const { return isChanged() ? change.date : date; }
    int plannedPair() const { return isChanged() ? change.pairNumber : record.pairNumber; }
    bool isSameLesson(const DatedLesson &other) const {
        return plannedDate() == other.plannedDate() && plannedPair() == other.plannedPair() && record.teacherId == other.record.teacherId;
    }
};

// Пара для перегляду за датами. Скасована чи перенесена теж лишається на своєму місці, але позначена.
struct ShownLesson {
    ScheduleRecord record;  // уже з викладачем, який веде пару, і позначкою, чим вона відрізняється від розкладу
    DatedLesson lesson;
};

// Скільки викладач провів за період і скільки мав би провести за розкладом.
struct ActualLoad {
    int lessons = 0;
    double hours = 0;
    int plannedLessons = 0;
    double plannedHours = 0;
};

// Розклад за датами: враховує тиждень циклу, навчальні суботи, свята, канікули, кінець семестру, заміни викладачів
// і разові зміни пар. Усе, що стосується дат, бере пари звідси, тому завжди показує те саме.
class StudyCalendar {
public:
    StudyCalendar() = default;
    // schedule - увесь розклад: від нього залежить довжина циклу.
    StudyCalendar(const QDate &semesterStart, const SaturdayPeriod &saturdays, const QList<ScheduleRecord> &schedule,
                  const QList<Substitution> &substitutions, const StudyBreaks &breaks = {}, const QList<LessonChange> &changes = {});
    static StudyCalendar load();  // після збою читання його видно в DatabaseManager::readError()

    QDate semesterStart() const { return m_start; }
    const StudyBreaks &breaks() const { return m_breaks; }
    int cycle() const { return m_cycle; }
    int week(const QDate &date) const;  // номер тижня в циклі, від 1
    QList<DatedLesson> lessonsOn(const QDate &date) const;  // за номером пари; поза семестром, у свята й канікули пар немає
    // Те, що стоїть у розкладі на цей день, із замінами, але без разових змін. Пари у свята теж є: їх можна перенести.
    QList<DatedLesson> scheduledOn(const QDate &date) const;
    QString emptyReason(const QDate &date) const;           // чому цього дня немає пар
    QString closedReason(const QDate &date) const;          // чому цього дня їх і не може бути; порожньо, якщо можуть
    // Найближча дата, від from, коли ця пара відбувається за розкладом; недійсна, якщо такої немає.
    QDate nextDate(const ScheduleRecord &lesson, const QDate &from) const;
    QDate nextLessonDate(int teacherId, const QDate &from) const;  // найближчий день, коли у викладача за розкладом є пари

    const QList<Substitution> &substitutions() const { return m_substitutions; }
    void setSubstitutions(const QList<Substitution> &substitutions) { m_substitutions = substitutions; }
    // Пари, яких стосується заміна. Порожньо, якщо після заміни розклад змінили й така пара вже не відбудеться.
    QList<DatedLesson> lessonsOf(const Substitution &substitution) const;
    // Чому викладач не може провести ще одну пару в цей час; порожньо, якщо може.
    QString busyReason(int teacherId, const QDate &date, int pair) const;
    // Чому він не може замінити викладача на цій парі.
    QString busyReason(int teacherId, const DatedLesson &lesson) const;
    // Чим заміна розійшлася з розкладом, який відтоді змінили; порожньо, якщо все гаразд.
    QString problem(const Substitution &substitution) const;

    const QList<LessonChange> &changes() const { return m_changes; }
    void setChanges(const QList<LessonChange> &changes) { m_changes = changes; }
    // Пари, яких стосується разова зміна, як вони стоять у розкладі; порожньо, якщо їх там уже немає.
    QList<DatedLesson> scheduledLessons(const LessonChange &change) const;
    // Ті самі пари, як вони відбудуться; порожньо, якщо їх скасовано.
    QList<DatedLesson> heldLessons(const LessonChange &change) const;
    // Що заважає парі відбутися саме тоді й там: викладач, група або аудиторія зайняті; порожньо, якщо нічого.
    QString clash(const DatedLesson &lesson, bool withRoom = true) const;
    QString problem(const LessonChange &change) const;

    // Пари групи, викладача чи аудиторії цього дня, разом із тими, що мали бути тут за розкладом.
    QList<ShownLesson> shownOn(const QDate &date, Entity entity, int id) const;
    // За викладачем, який справді веде пари; потокова пара рахується один раз.
    QMap<int, ActualLoad> actualLoad(const QDate &from, const QDate &to, const QMap<int, double> &hoursByPair) const;

private:
    bool applyChange(DatedLesson &lesson) const;  // false, якщо пару скасовано

    QDate m_start;
    SaturdayPeriod m_saturdays;
    StudyBreaks m_breaks;
    int m_cycle = 2;
    QList<DatedLesson> m_lessons;  // потокова пара один раз
    QList<Substitution> m_substitutions;
    QList<LessonChange> m_changes;
};

// Групи пари разом із підгрупою.
QString lessonGroupsLabel(const ScheduleRecord &lesson);
// Що змінено: «скасовано», «перенесено на 15.09.2026, 3 пара» чи «в ауд. 305 замість 201».
QString changeText(const LessonChange &change, const QString &plannedRoom);

#endif // STUDYCALENDAR_H
