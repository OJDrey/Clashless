#ifndef CURRICULUM_H
#define CURRICULUM_H

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>
#include "databasemanager.h"

// Навчальний план: порівняння з розкладом і обмін файлами.
namespace Curriculum {

// Скільки разів на чотири тижні відбувається пара. cycle - довжина циклу тижнів, 2 або 4.
inline int lessonsPerFourWeeks(int weekType, int cycle) { return weekType == 0 ? 4 : 4 / cycle; }
// Потреба рядка плану в тих самих одиницях.
inline int neededPerFourWeeks(const PlanItem &item) { return item.pairsPerTwoWeeks * 2; }
int weekCycle(const QList<ScheduleRecord> &records);

struct Coverage {
    QHash<int, int> placed;  // за рядком плану: скільки пар на чотири тижні вже є в розкладі
    QSet<int> recordIds;     // записи розкладу, зараховані до плану
    QHash<int, QList<ScheduleRecord>> lessons;  // ті самі пари за рядком плану, по одному запису на кожну
};
// Пару зараховуємо один раз: спершу до рядка з тими самими групами й аудиторією, далі до решти.
// Лекцію не зараховуємо до рядка лабораторних; якщо в пари чи в рядка типу немає, підходить будь-який.
// cycle 0 - цикл самих records. pinnedFirst - спершу зарахувати закріплені пари, а решту лише там, де їх бракує.
Coverage cover(const QList<PlanItem> &plan, const QList<ScheduleRecord> &records, int cycle = 0, bool pinnedFirst = false);

// Рядки плану для пар розкладу, яких у ньому ще немає.
QList<PlanItem> fromSchedule(const QList<PlanItem> &plan, const QList<ScheduleRecord> &records);

// Предмети, які має вивчати кожна з груп: позначені вручну або наявні в її плані.
// Групи, для яких нічого не вказано, не враховуємо.
GroupSubjects subjectsWithPlan(const GroupSubjects &marked, const QList<PlanItem> &plan);
QSet<int> commonSubjects(const GroupSubjects &subjects, const QList<int> &groupIds);
// Позначені предмети, яких у плані групи ще немає; лише групи, де такі є.
GroupSubjects missingInPlan(const GroupSubjects &marked, const QList<PlanItem> &plan);

// «1,5»: пар на тиждень.
QString pairsText(double pairsPerWeek);

struct FileRow {
    int sourceRow = 0;
    QString groups;  // як у файлі; на назви ділимо, коли відомо, які групи вже є
    QString subject;
    QString teacher;
    QString room;    // порожньо - будь-яка
    int subgroup = 0;
    int pairsPerTwoWeeks = 0;
    // Порожні, якщо такого стовпця у файлі немає або ці типи вимкнено: тоді в наявному рядку плану тип не змінюється.
    std::optional<LessonType> lessonType;
    std::optional<RoomType> roomType;
    QString error;
};

struct ImportReport {
    int saved = 0;
    QString failure;  // збій бази: план не змінено
    QStringList errors;
};

QStringList header();
QList<QStringList> toRows(const QList<PlanItem> &plan);
QList<FileRow> parse(const QList<QStringList> &rows);
QStringList missingNames(const QList<FileRow> &rows);  // чого немає в довідниках: «група «КІ-101»»
// Додає рядки плану; для наявного рядка змінює кількість пар. Створює те, чого немає в довідниках.
ImportReport import(const QList<FileRow> &rows);

}

#endif // CURRICULUM_H
