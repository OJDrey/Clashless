#include "studycalendar.h"
#include "scheduleanalysis.h"
#include "weekcycle.h"
#include <QHash>

StudyCalendar::StudyCalendar(const QDate &semesterStart, const SaturdayPeriod &saturdays, const QList<ScheduleRecord> &schedule,
                             const QList<Substitution> &substitutions, const StudyBreaks &breaks)
    : m_start(semesterStart), m_saturdays(saturdays), m_breaks(breaks), m_cycle(qMax(2, ScheduleAnalyzer::cycleLength(schedule))), m_substitutions(substitutions) {
    QHash<QList<int>, qsizetype> known;
    for (const auto &r : schedule) {
        const QList<int> key = {r.dayOfWeek, r.pairNumber, r.weekType, r.subgroup, r.subjectId, r.teacherId, r.classroomId};
        if (!known.contains(key)) {
            known.insert(key, m_lessons.size());
            m_lessons.append(DatedLesson{r, {}, 0, QString()});
        }
        m_lessons[known.value(key)].groupIds.insert(r.groupId);
    }
    std::stable_sort(m_lessons.begin(), m_lessons.end(), [](const DatedLesson &a, const DatedLesson &b) {
        return a.record.pairNumber < b.record.pairNumber;
    });
}

StudyCalendar StudyCalendar::load() {
    auto &db = DatabaseManager::instance();
    return StudyCalendar(WeekCycle::semesterStart(), db.saturdayPeriod(), db.getAllScheduleRecords(), db.getSubstitutions(), db.studyBreaks());
}

int StudyCalendar::week(const QDate &date) const {
    return WeekCycle::weekNumber(date, m_start, m_cycle);
}

QList<DatedLesson> StudyCalendar::lessonsOn(const QDate &date) const {
    QList<DatedLesson> result;
    const int day = date.dayOfWeek();
    if (!date.isValid() || date < m_start || (day == Qt::Saturday && !m_saturdays.includes(date)) || m_breaks.includes(date)) return result;

    const int current = week(date);
    for (const auto &lesson : m_lessons) {
        if (lesson.record.dayOfWeek != day || !ScheduleAnalyzer::occupies(lesson.record, current)) continue;
        result << lesson;
        for (const auto &s : m_substitutions) {
            if (s.date != date || s.pairNumber != lesson.record.pairNumber || s.teacherId != lesson.record.teacherId) continue;
            result.last().substituteId = s.substituteId;
            result.last().substituteName = s.substituteName;
        }
    }
    return result;
}

QString StudyCalendar::emptyReason(const QDate &date) const {
    if (date < m_start) return "Семестр починається " + m_start.toString("dd.MM.yyyy") + ".";
    if (m_breaks.includes(date)) return m_breaks.reason(date);
    if (date.dayOfWeek() == Qt::Saturday && !m_saturdays.includes(date)) return "Ця субота не навчальна: період субот " + m_saturdays.text() + ".";
    return date.dayOfWeek() == Qt::Sunday ? "Це неділя." : "Цього дня пар немає.";
}

QDate StudyCalendar::nextDate(const ScheduleRecord &lesson, const QDate &from) const {
    const QDate first = qMax(from, m_start);
    // Пара найрідшого циклу трапляється раз на чотири тижні, а навчальні суботи можуть початися пізніше.
    for (int i = 0; i < 366; ++i) {
        const QDate date = first.addDays(i);
        if (m_breaks.includes(date)) continue;
        if (date.dayOfWeek() != lesson.dayOfWeek || !ScheduleAnalyzer::occupies(lesson, week(date))) continue;
        if (date.dayOfWeek() != Qt::Saturday || m_saturdays.includes(date)) return date;
    }
    return QDate();
}

QList<DatedLesson> StudyCalendar::lessonsOf(const Substitution &substitution) const {
    auto lessons = lessonsOn(substitution.date);
    lessons.removeIf([&substitution](const DatedLesson &lesson) {
        return lesson.record.teacherId != substitution.teacherId || lesson.record.pairNumber != substitution.pairNumber;
    });
    return lessons;
}

QDate StudyCalendar::nextLessonDate(int teacherId, const QDate &from) const {
    QDate nearest;
    for (const auto &lesson : m_lessons) {
        if (lesson.record.teacherId != teacherId) continue;
        const QDate date = nextDate(lesson.record, from);
        if (date.isValid() && (!nearest.isValid() || date < nearest)) nearest = date;
    }
    return nearest;
}

QString StudyCalendar::problem(const Substitution &substitution) const {
    const auto lessons = lessonsOn(substitution.date);
    bool found = false;
    QString own;
    for (const auto &lesson : lessons) {
        if (lesson.record.pairNumber != substitution.pairNumber) continue;
        found = found || lesson.record.teacherId == substitution.teacherId;
        if (lesson.teacherId() == substitution.substituteId && lesson.record.teacherId == substitution.substituteId) own = lessonGroups(lesson.record);
    }
    if (!found && m_breaks.includes(substitution.date)) return m_breaks.reason(substitution.date).chopped(1);
    if (!found) return "Такої пари в розкладі вже немає";
    return own.isEmpty() ? QString() : substitution.substituteName + " у цей час веде свою пару: " + own;
}

QString StudyCalendar::busyReason(int teacherId, const QDate &date, int pair) const {
    // Список замін, а не пар: база не дозволяє двох замін водночас, навіть якщо перша вже розійшлася з розкладом.
    for (const auto &s : m_substitutions) {
        if (s.date == date && s.pairNumber == pair && s.substituteId == teacherId) return "уже замінює: " + s.teacherName;
    }
    for (const auto &lesson : lessonsOn(date)) {
        if (lesson.record.pairNumber != pair || lesson.record.teacherId != teacherId) continue;
        // Якщо пару викладача проведе інший, його самого цього дня, найпевніше, немає.
        return lesson.substituteId > 0 ? QString("на цей час має заміну") : "веде пару: " + lessonGroups(lesson.record);
    }
    return QString();
}
