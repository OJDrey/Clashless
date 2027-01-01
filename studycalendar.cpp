#include "studycalendar.h"
#include "language.h"
#include "scheduleanalysis.h"
#include "weekcycle.h"
#include <QHash>

namespace {
const QString kDateFormat = "dd.MM.yyyy";
}

QString lessonGroupsLabel(const ScheduleRecord &lesson) {
    return groupLabel(lessonGroups(lesson), lesson.subgroup);
}

QString changeText(const LessonChange &change, const QString &plannedRoom) {
    if (change.isCancelled()) return Lang::tr("скасовано");
    if (!change.isMoved()) return Lang::tr("в ауд. %1 замість %2").arg(change.roomNumber, plannedRoom);
    return Lang::tr("перенесено на ") + (change.newDate == change.date ? QString() : change.newDate.toString(kDateFormat) + ", ")
           + (change.newDate == change.date ? Lang::tr("%1 пару") : Lang::tr("%1 пара", "у реченні")).arg(change.newPair)
           + (change.classroomId > 0 ? Lang::tr(", ауд. ") + change.roomNumber : QString());
}

StudyCalendar::StudyCalendar(const QDate &semesterStart, const SaturdayPeriod &saturdays, const QList<ScheduleRecord> &schedule,
                             const QList<Substitution> &substitutions, const StudyBreaks &breaks, const QList<LessonChange> &changes)
    : m_start(semesterStart), m_saturdays(saturdays), m_breaks(breaks), m_cycle(qMax(2, ScheduleAnalyzer::cycleLength(schedule))),
      m_substitutions(substitutions), m_changes(changes) {
    QHash<QList<int>, qsizetype> known;
    for (const auto &r : schedule) {
        const QList<int> key = {r.dayOfWeek, r.pairNumber, r.weekType, r.subgroup, r.subjectId, r.teacherId, r.classroomId};
        if (!known.contains(key)) {
            known.insert(key, m_lessons.size());
            DatedLesson lesson;
            lesson.record = r;
            lesson.plannedRoom = r.roomNumber;
            m_lessons.append(lesson);
        }
        auto &lesson = m_lessons[known.value(key)];
        if (!lesson.groupIds.contains(r.groupId)) lesson.students += r.students;
        lesson.groupIds.insert(r.groupId);
    }
    std::stable_sort(m_lessons.begin(), m_lessons.end(), [](const DatedLesson &a, const DatedLesson &b) {
        return a.record.pairNumber < b.record.pairNumber;
    });
}

StudyCalendar StudyCalendar::load() {
    auto &db = DatabaseManager::instance();
    return StudyCalendar(WeekCycle::semesterStart(), db.saturdayPeriod(), db.getAllScheduleRecords(), db.getSubstitutions(), db.studyBreaks(),
                         db.getLessonChanges());
}

int StudyCalendar::week(const QDate &date) const {
    return WeekCycle::weekNumber(date, m_start, m_cycle);
}

QList<DatedLesson> StudyCalendar::scheduledOn(const QDate &date) const {
    QList<DatedLesson> result;
    const int day = date.dayOfWeek();
    if (!date.isValid() || date < m_start || (day == Qt::Saturday && !m_saturdays.includes(date))) return result;
    if (m_breaks.semesterEnd.isValid() && date > m_breaks.semesterEnd) return result;

    const int current = week(date);
    for (const auto &lesson : m_lessons) {
        if (lesson.record.dayOfWeek != day || !ScheduleAnalyzer::occupies(lesson.record, current)) continue;
        result << lesson;
        result.last().date = date;
        for (const auto &s : m_substitutions) {
            if (s.date != date || s.pairNumber != lesson.record.pairNumber || s.teacherId != lesson.record.teacherId) continue;
            result.last().substituteId = s.substituteId;
            result.last().substituteName = s.substituteName;
        }
    }
    return result;
}

bool StudyCalendar::applyChange(DatedLesson &lesson) const {
    for (const auto &c : m_changes) {
        if (c.date != lesson.date || c.pairNumber != lesson.record.pairNumber || c.teacherId != lesson.record.teacherId) continue;
        lesson.change = c;
        if (c.isCancelled()) return false;
        lesson.date = c.newDate;
        lesson.record.dayOfWeek = c.newDate.dayOfWeek();
        lesson.record.pairNumber = c.newPair;
        if (c.classroomId > 0) {
            lesson.record.classroomId = c.classroomId;
            lesson.record.roomNumber = c.roomNumber;
            lesson.record.roomCapacity = c.roomCapacity;
        }
        return true;
    }
    return true;
}

QList<DatedLesson> StudyCalendar::lessonsOn(const QDate &date) const {
    QList<DatedLesson> result;
    if (!date.isValid() || !closedReason(date).isEmpty()) return result;
    for (DatedLesson lesson : scheduledOn(date)) {
        if (applyChange(lesson) && lesson.date == date) result << lesson;
    }
    for (const auto &c : m_changes) {
        if (c.newDate == date && c.date != date) result << heldLessons(c);
    }
    std::stable_sort(result.begin(), result.end(), [](const DatedLesson &a, const DatedLesson &b) { return a.record.pairNumber < b.record.pairNumber; });
    return result;
}

QString StudyCalendar::closedReason(const QDate &date) const {
    if (date < m_start) return Lang::tr("Семестр починається ") + m_start.toString(kDateFormat) + ".";
    if (m_breaks.includes(date)) return m_breaks.reason(date);
    return date.dayOfWeek() == Qt::Sunday ? Lang::tr("Це неділя.") : QString();
}

QString StudyCalendar::emptyReason(const QDate &date) const {
    const QString closed = closedReason(date);
    if (!closed.isEmpty()) return closed;
    if (date.dayOfWeek() == Qt::Saturday && !m_saturdays.includes(date)) return Lang::tr("Ця субота не навчальна: період субот ") + m_saturdays.text() + ".";
    return Lang::tr("Цього дня пар немає.");
}

QDate StudyCalendar::nextDate(const ScheduleRecord &lesson, const QDate &from) const {
    const QDate first = qMax(from, m_start);
    // Пара найрідшого циклу трапляється раз на чотири тижні, а навчальні суботи можуть початися пізніше.
    for (int i = 0; i < 366; ++i) {
        const QDate date = first.addDays(i);
        if (m_breaks.includes(date)) continue;
        if (date.dayOfWeek() != lesson.dayOfWeek || !ScheduleAnalyzer::occupies(lesson, week(date))) continue;
        if (date.dayOfWeek() == Qt::Saturday && !m_saturdays.includes(date)) continue;
        const bool away = std::any_of(m_changes.cbegin(), m_changes.cend(), [&](const LessonChange &c) {
            return c.date == date && c.pairNumber == lesson.pairNumber && c.teacherId == lesson.teacherId && c.newDate != date;
        });
        if (!away) return date;
    }
    return QDate();
}

QDate StudyCalendar::nextLessonDate(int teacherId, const QDate &from) const {
    QDate nearest;
    const auto consider = [&nearest](const QDate &date) {
        if (date.isValid() && (!nearest.isValid() || date < nearest)) nearest = date;
    };
    for (const auto &lesson : m_lessons) {
        if (lesson.record.teacherId == teacherId) consider(nextDate(lesson.record, from));
    }
    for (const auto &c : m_changes) {
        if (c.teacherId == teacherId && c.isMoved() && c.newDate >= from && !heldLessons(c).isEmpty()) consider(c.newDate);
    }
    return nearest;
}

QList<DatedLesson> StudyCalendar::scheduledLessons(const LessonChange &change) const {
    auto lessons = scheduledOn(change.date);
    lessons.removeIf([&change](const DatedLesson &lesson) {
        return lesson.record.teacherId != change.teacherId || lesson.record.pairNumber != change.pairNumber;
    });
    return lessons;
}

QList<DatedLesson> StudyCalendar::heldLessons(const LessonChange &change) const {
    QList<DatedLesson> result;
    for (DatedLesson lesson : scheduledLessons(change)) {
        if (applyChange(lesson) && closedReason(lesson.date).isEmpty()) result << lesson;
    }
    return result;
}

QString StudyCalendar::clash(const DatedLesson &lesson, bool withRoom) const {
    for (const auto &other : lessonsOn(lesson.date)) {
        const auto &a = lesson.record;
        const auto &b = other.record;
        if (b.pairNumber != a.pairNumber || other.isSameLesson(lesson)) continue;
        if (other.teacherId() == lesson.teacherId()) return Lang::tr("%1 у цей час веде іншу пару: %2").arg(lesson.teacherName(), lessonGroupsLabel(b));
        if (lesson.groupIds.intersects(other.groupIds) && ScheduleAnalyzer::subgroupsOverlap(a, b))
            return Lang::tr("%1 у цей час має іншу пару: «%2»").arg(lesson.groupIds.size() > 1 ? Lang::tr("Група потоку") : lessonGroupsLabel(a), b.subjectName);
        if (withRoom && b.classroomId == a.classroomId) return Lang::tr("Аудиторія %1 у цей час зайнята: %2").arg(b.roomNumber, lessonGroupsLabel(b));
    }
    return QString();
}

QString StudyCalendar::problem(const LessonChange &change) const {
    if (scheduledLessons(change).isEmpty()) return Lang::tr("Такої пари в розкладі вже немає");
    if (change.isCancelled()) return QString();
    const QString closed = closedReason(change.newDate);
    if (!closed.isEmpty()) return (change.newDate == change.date ? QString() : Lang::tr("Дата ") + change.newDate.toString(kDateFormat) + Lang::tr(" не підходить. ")) + closed.chopped(1);
    for (const auto &lesson : heldLessons(change)) {
        const QString reason = clash(lesson);
        if (!reason.isEmpty()) return reason;
    }
    return QString();
}

QList<DatedLesson> StudyCalendar::lessonsOf(const Substitution &substitution) const {
    LessonChange key;
    key.date = substitution.date;
    key.pairNumber = substitution.pairNumber;
    key.teacherId = substitution.teacherId;
    return heldLessons(key);
}

QString StudyCalendar::problem(const Substitution &substitution) const {
    const auto held = lessonsOf(substitution);
    if (held.isEmpty()) {
        for (const auto &c : m_changes) {
            if (c.date != substitution.date || c.pairNumber != substitution.pairNumber || c.teacherId != substitution.teacherId) continue;
            if (c.isCancelled() && !scheduledLessons(c).isEmpty()) return Lang::tr("Цю пару скасовано");
            const QString reason = problem(c);
            if (!reason.isEmpty()) return reason;
        }
        return m_breaks.includes(substitution.date) ? m_breaks.reason(substitution.date).chopped(1) : Lang::tr("Такої пари в розкладі вже немає");
    }
    for (const auto &lesson : held) {
        for (const auto &other : lessonsOn(lesson.date)) {
            if (other.record.pairNumber != lesson.record.pairNumber || other.isSameLesson(lesson) || other.teacherId() != substitution.substituteId) continue;
            return substitution.substituteName + (other.substituteId > 0 ? Lang::tr(" у цей час замінює ще й на парі: ") : Lang::tr(" у цей час веде свою пару: "))
                   + lessonGroups(other.record);
        }
    }
    return QString();
}

QString StudyCalendar::busyReason(int teacherId, const QDate &date, int pair) const {
    for (const auto &lesson : lessonsOn(date)) {
        if (lesson.record.pairNumber != pair) continue;
        if (lesson.substituteId > 0 && lesson.substituteId == teacherId) return Lang::tr("уже замінює: ") + lesson.record.teacherName;
        if (lesson.record.teacherId != teacherId) continue;
        // Якщо пару викладача проведе інший, його самого цього дня, найпевніше, немає.
        return lesson.substituteId > 0 ? Lang::tr("на цей час має заміну") : Lang::tr("веде пару: ") + lessonGroups(lesson.record);
    }
    // База не дозволяє двох замін водночас, навіть якщо перша вже розійшлася з розкладом.
    for (const auto &s : m_substitutions) {
        if (s.date == date && s.pairNumber == pair && s.substituteId == teacherId) return Lang::tr("уже замінює: ") + s.teacherName;
    }
    return QString();
}

QString StudyCalendar::busyReason(int teacherId, const DatedLesson &lesson) const {
    const QString reason = busyReason(teacherId, lesson.date, lesson.record.pairNumber);
    if (!reason.isEmpty() || !lesson.isMoved()) return reason;
    // Заміну перенесеної пари записано за її місцем у розкладі.
    for (const auto &s : m_substitutions) {
        if (s.date == lesson.plannedDate() && s.pairNumber == lesson.plannedPair() && s.substituteId == teacherId) return Lang::tr("уже замінює: ") + s.teacherName;
    }
    return QString();
}

QList<ShownLesson> StudyCalendar::shownOn(const QDate &date, Entity entity, int id) const {
    const auto concerns = [entity, id](const DatedLesson &lesson) {
        switch (entity) {
        case Entity::Group: return lesson.groupIds.contains(id);
        case Entity::Teacher: return lesson.teacherId() == id;
        case Entity::Classroom: return lesson.record.classroomId == id;
        default: return lesson.record.subjectId == id;
        }
    };
    const auto shown = [](const DatedLesson &lesson, const QStringList &notes, const QStringList &details, bool dropped) {
        ShownLesson result{lesson.record, lesson};
        result.record.weekType = 0;
        result.record.note = notes.join(", ");
        result.record.noteDetails = details.join("; ");
        result.record.dropped = dropped;
        return result;
    };

    QList<ShownLesson> result;
    if (!closedReason(date).isEmpty()) return result;
    const auto held = lessonsOn(date);
    for (const auto &lesson : held) {
        if (!concerns(lesson)) continue;
        QStringList notes, details;
        if (lesson.substituteId > 0) {
            notes << Lang::tr("заміна");
            details << Lang::tr("заміна, за розкладом ") + lesson.record.teacherName;
        }
        if (lesson.isMoved()) {
            notes << Lang::tr("перенесено");
            details << Lang::tr("перенесено з ") + (lesson.plannedDate() == date ? QString() : lesson.plannedDate().toString("dd.MM") + ", ")
                           + (lesson.plannedDate() == date ? Lang::tr("%1 пари") : Lang::tr("%1 пара", "у реченні")).arg(lesson.plannedPair());
        }
        if (lesson.hasOtherRoom()) {
            notes << Lang::tr("інша ауд.");
            details << Lang::tr("за розкладом ауд. ") + lesson.plannedRoom;
        }
        auto item = shown(lesson, notes, details, false);
        item.record.teacherId = lesson.teacherId();
        item.record.teacherName = lesson.teacherName();
        result << item;
    }

    // Пари, які стоять у розкладі саме тут, але цього дня відбудуться інакше.
    for (const auto &planned : scheduledOn(date)) {
        DatedLesson bySchedule = planned;
        bySchedule.substituteId = 0;
        if (!concerns(bySchedule)) continue;
        DatedLesson actual = planned;
        const bool isHeld = applyChange(actual);
        const bool here = isHeld && actual.date == date && actual.record.pairNumber == planned.record.pairNumber;
        if (here && concerns(actual)) continue;
        QString note, details;
        if (!isHeld || actual.isMoved()) {
            note = isHeld ? Lang::tr("перенесено") : Lang::tr("скасовано");
            details = changeText(actual.change, planned.plannedRoom);
            if (isHeld && entity == Entity::Teacher && !concerns(actual)) details += Lang::tr("; веде ") + actual.teacherName();
        } else if (entity == Entity::Teacher) {
            note = Lang::tr("заміна");
            details = Lang::tr("цього дня веде ") + actual.teacherName();
        } else {
            note = Lang::tr("інша ауд.");
            details = Lang::tr("цього дня в ауд. ") + actual.record.roomNumber;
        }
        auto item = shown(actual, {note}, {details}, true);
        item.record.dayOfWeek = planned.record.dayOfWeek;
        item.record.pairNumber = planned.record.pairNumber;
        item.record.classroomId = planned.record.classroomId;
        item.record.roomNumber = planned.record.roomNumber;
        result << item;
    }
    return result;
}

QMap<int, ActualLoad> StudyCalendar::actualLoad(const QDate &from, const QDate &to, const QMap<int, double> &hoursByPair) const {
    QMap<int, ActualLoad> result;
    for (QDate date = from; date <= to; date = date.addDays(1)) {
        for (const auto &lesson : lessonsOn(date)) {
            auto &load = result[lesson.teacherId()];
            ++load.lessons;
            load.hours += hoursByPair.value(lesson.record.pairNumber);
        }
        if (!closedReason(date).isEmpty()) continue;
        for (const auto &lesson : scheduledOn(date)) {
            auto &load = result[lesson.record.teacherId];
            ++load.plannedLessons;
            load.plannedHours += hoursByPair.value(lesson.record.pairNumber);
        }
    }
    return result;
}
