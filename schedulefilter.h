#ifndef SCHEDULEFILTER_H
#define SCHEDULEFILTER_H

#include <QString>
#include "language.h"
#include <QStringList>
#include "databasemanager.h"

enum class ViewMode { Group = 0, Teacher = 1, Classroom = 2 };

inline Entity entityOf(ViewMode mode) {
    switch (mode) {
    case ViewMode::Teacher: return Entity::Teacher;
    case ViewMode::Classroom: return Entity::Classroom;
    default: return Entity::Group;
    }
}

inline QString viewModeTitle(ViewMode mode) {
    switch (mode) {
    case ViewMode::Teacher: return Lang::tr("Розклад викладача");
    case ViewMode::Classroom: return Lang::tr("Розклад аудиторії");
    default: return Lang::tr("Розклад групи");
    }
}

inline QStringList scheduleDayNames() {
    return {Lang::tr("Понеділок"), Lang::tr("Вівторок"), Lang::tr("Середа"), Lang::tr("Четвер"), Lang::tr("П'ятниця"), Lang::tr("Субота")};
}

inline QString dateDayName(const QDate &date) {
    return date.dayOfWeek() == Qt::Sunday ? Lang::tr("Неділя") : scheduleDayNames().value(date.dayOfWeek() - 1);
}

// Заголовок дня для друку й Excel; біля суботи стоять дати, коли вона навчальна.
inline QString scheduleDayTitle(int day, const SaturdayPeriod &saturdays) {
    const QString name = scheduleDayNames().value(day - 1);
    return day == Qt::Saturday && saturdays.isLimited() ? QString("%1 (%2)").arg(name, saturdays.text()) : name;
}

inline bool isStream(const ScheduleRecord &r) {
    return r.groupNames.size() > 1;
}

inline QString lessonGroups(const ScheduleRecord &r) {
    return isStream(r) ? r.groupNames.join(", ") : r.groupName;
}

struct ScheduleFilter {
    QString text;
    int teacherId = 0;
    int subjectId = 0;
    int classroomId = 0;

    bool isActive() const {
        return !text.trimmed().isEmpty() || teacherId > 0 || subjectId > 0 || classroomId > 0;
    }

    bool matches(const ScheduleRecord &r) const {
        if (teacherId > 0 && r.teacherId != teacherId) return false;
        if (subjectId > 0 && r.subjectId != subjectId) return false;
        if (classroomId > 0 && r.classroomId != classroomId) return false;

        const QString needle = text.trimmed();
        if (needle.isEmpty()) return true;
        return r.subjectName.contains(needle, Qt::CaseInsensitive)
               || r.teacherName.contains(needle, Qt::CaseInsensitive)
               || r.roomNumber.contains(needle, Qt::CaseInsensitive)
               || typeName(r.shownType()).contains(needle, Qt::CaseInsensitive)
               || lessonGroups(r).contains(needle, Qt::CaseInsensitive);
    }
};

inline QString recordTitle(const ScheduleRecord &r) {
    QStringList tags;
    if (r.shownType() != LessonType::None) tags << typeTag(r.shownType());
    if (r.weekType > 0) tags << Lang::tr("%1 тижд").arg(r.weekType);
    if (r.subgroup > 0) tags << Lang::tr("%1 підгр").arg(r.subgroup);
    return (tags.isEmpty() ? QString() : "[" + tags.join(", ") + "] ") + r.subjectName;
}

// Предмет разом із типом заняття для таблиць і календаря: «Бази даних (лекція)».
inline QString typedSubject(const ScheduleRecord &r) { return subjectWithType(r.subjectName, r.shownType()); }

// Аудиторія у списках, де її вибирають.
inline QString roomLabel(const ClassroomItem &room) {
    const QString type = typeName(room.type).toLower();
    return type.isEmpty() ? Lang::tr("Ауд. %1 (місткість: %2)").arg(room.roomNumber, QString::number(room.capacity))
                          : Lang::tr("Ауд. %1 (%2, місткість: %3)").arg(room.roomNumber, type, QString::number(room.capacity));
}

// Пара одним рядком для назви дії: «Бази даних, КІ-106, вівторок, 2 пара».
inline QString lessonSummary(const ScheduleRecord &r) {
    return Lang::tr("%1, %2, %3, %4 пара").arg(r.subjectName, groupLabel(lessonGroups(r), r.subgroup),
                                              Lang::dayInSentence(scheduleDayNames().value(r.dayOfWeek - 1)), QString::number(r.pairNumber));
}

inline QString recordDetails(const ScheduleRecord &r, ViewMode mode) {
    const QString groups = (isStream(r) ? Lang::tr("Потік: ") : Lang::tr("Група: ")) + lessonGroups(r);
    const QString note = r.noteDetails.isEmpty() ? QString() : " | " + r.noteDetails;
    switch (mode) {
    case ViewMode::Teacher: return groups + Lang::tr(" | Ауд: ") + r.roomNumber + note;
    case ViewMode::Classroom: return groups + Lang::tr(" | Викл: ") + r.teacherName + note;
    default: return Lang::tr("Викл: %1 | Ауд: %2").arg(r.teacherName, r.roomNumber) + (isStream(r) ? " | " + groups : QString()) + note;
    }
}

// Коротка позначка тижня для картки; порожня, якщо заняття щотижня.
inline QString weekTag(int weekType) {
    switch (weekType) {
    case 0: return QString();
    case 1: return Lang::tr("чис.");
    case 2: return Lang::tr("знам.");
    default: return Lang::tr("%1 тиж.").arg(weekType);
    }
}

// Позначка картки: тип заняття, тиждень і підгрупа, якщо пара не щотижнева чи не для всієї групи, та разова зміна.
inline QString cardTag(const ScheduleRecord &r, bool withType = true) {
    QStringList tags;
    if (!r.note.isEmpty()) tags << r.note;
    if (withType && r.shownType() != LessonType::None) tags << typeTag(r.shownType());
    if (r.weekType > 0) tags << weekTag(r.weekType);
    if (r.subgroup > 0) tags << Lang::tr("%1 підгр.").arg(r.subgroup);
    return tags.join(QString(" ") + QChar(0x00B7) + " ");
}

// Хто й де: два рядки картки заняття під назвою предмета.
inline QStringList recordPlace(const ScheduleRecord &r, ViewMode mode) {
    const QString room = Lang::tr("ауд. ") + r.roomNumber;
    switch (mode) {
    case ViewMode::Teacher: return {lessonGroups(r), room};
    case ViewMode::Classroom: return {lessonGroups(r), r.teacherName};
    default: return {r.teacherName, isStream(r) ? room + " " + QChar(0x00B7) + Lang::tr(" потік") : room};
    }
}

// Найважливіше для низької картки, де вміщається один рядок: аудиторія, а в розкладі аудиторії група.
inline QString recordShortPlace(const ScheduleRecord &r, ViewMode mode) {
    if (mode != ViewMode::Classroom) return r.roomNumber;
    return isStream(r) ? QString("%1 +%2").arg(r.groupNames.first()).arg(r.groupNames.size() - 1) : r.groupName;
}

inline QString recordText(const ScheduleRecord &r, ViewMode mode) {
    return recordTitle(r) + kNewLine + recordDetails(r, mode);
}

#endif // SCHEDULEFILTER_H
