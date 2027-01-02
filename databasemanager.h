#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QString>
#include "language.h"
#include <QStringList>
#include <QList>
#include <QPair>
#include <QSet>
#include <QVariantMap>
#include <QColor>
#include <QDate>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <functional>
#include <optional>
#include "lessontypes.h"
#include "undolog.h"

inline constexpr QChar kNewLine(QChar::LineFeed);

struct GroupItem {
    int id = 0;
    QString name;
    int students = 0;   // 0, якщо кількість не вказано
    int subgroups = 0;  // найбільший номер підгрупи в розкладі групи
};

// Упорядковує назви так само, як списки програми: за абеткою, а числа в назвах за значенням.
void sortNames(QStringList &names);

struct TeacherItem {
    int id = 0;
    QString name;
    QString department;
};

struct ClassroomItem {
    int id = 0;
    QString roomNumber;
    int capacity = 0;
    RoomType type = RoomType::None;  // None й тоді, коли типи аудиторій вимкнено
};

struct SubjectItem {
    int id = 0;
    QString name;
    QString colorHex;
};

struct BellItem {
    int pairNumber = 0;
    QString startTime;
    QString endTime;
};

// Чи зручний викладачеві час: у «не може» складання розкладу пар не ставить ніколи, а «небажано» займає, лише коли інакше розклад гірший.
enum class WishLevel { None, Unwanted, Busy };

struct ScheduleRecord {
    int id = 0;
    int groupId = 0;
    int subjectId = 0;
    int teacherId = 0;
    int classroomId = 0;
    int dayOfWeek = 0;
    int pairNumber = 0;
    int weekType = 0;
    int subgroup = 0;  // 0 - уся група
    bool pinned = false;  // складання розкладу за планом не переносить цю пару; однаково для всіх груп потоку
    LessonType lessonType = LessonType::None;  // як записано в базі; так само однаково для всіх груп потоку
    bool typeHidden = false;                   // типи занять вимкнено: значення зберігаємо, але ніде не показуємо

    QString subjectName;
    QString teacherName;
    QString roomNumber;
    QString colorHex;
    QString groupName;
    QStringList groupNames;  // усі групи потокової пари, разом із groupName

    int students = 0;        // скільки студентів цієї групи на парі; 0, якщо невідомо
    int roomCapacity = 0;
    RoomType roomType = RoomType::None;
    WishLevel wish = WishLevel::None;  // що викладач просив про цей час

    // Лише для перегляду за датами: чим пара цього дня відрізняється від розкладу.
    QString note;          // коротко, для картки: «заміна», «скасовано»
    QString noteDetails;   // докладно, для підказки й друку
    bool dropped = false;  // стоїть у розкладі тут, але цього дня її не буде

    LessonType shownType() const { return typeHidden ? LessonType::None : lessonType; }
};

inline constexpr int MaxPlanPairs = 60;

// Рядок навчального плану: скільки пар предмета потрібно групам. Кілька груп означають потокову пару.
struct PlanItem {
    int id = 0;
    QList<int> groupIds;
    int subjectId = 0;
    int teacherId = 0;
    int classroomId = 0;       // 0 - будь-яка, де вистачить місць
    int subgroup = 0;          // 0 - уся група
    int pairsPerTwoWeeks = 2;  // 2 - пара щотижня, 1 - через тиждень
    LessonType lessonType = LessonType::None;
    RoomType roomType = RoomType::None;  // якого типу потрібна аудиторія, коли певної не вибрано
    bool lessonTypeHidden = false;       // ці типи вимкнено: значення лише зберігаємо
    bool roomTypeHidden = false;

    QStringList groupNames;
    QString subjectName;
    QString teacherName;
    QString roomNumber;
    QString colorHex;

    LessonType shownType() const { return lessonTypeHidden ? LessonType::None : lessonType; }
    RoomType neededRoomType() const { return roomTypeHidden || classroomId > 0 ? RoomType::None : roomType; }
};

// Потокова пара має окремий запис для кожної групи, а все інше в цих записах однакове.
inline bool sameLesson(const ScheduleRecord &a, const ScheduleRecord &b)
{
    return a.dayOfWeek == b.dayOfWeek && a.pairNumber == b.pairNumber && a.weekType == b.weekType && a.subgroup == b.subgroup
           && a.subjectId == b.subjectId && a.teacherId == b.teacherId && a.classroomId == b.classroomId && a.dropped == b.dropped;
}

inline constexpr int MaxSubgroup = 4;

inline QString subgroupName(int subgroup)
{
    return subgroup > 0 ? Lang::tr("%1 підгрупа").arg(subgroup) : Lang::tr("Уся група");
}

inline QString groupLabel(const QString &name, int subgroup)
{
    return subgroup > 0 ? name + Lang::tr(" (%1 підгр.)").arg(subgroup) : name;
}

// Розмір підгрупи в базі не зберігається: вважаємо, що група ділиться порівну, щонайменше на дві частини.
inline int studentsOnLesson(int groupStudents, int subgroups, int subgroup)
{
    if (subgroup <= 0) return groupStudents;
    const int parts = qMax(2, qMax(subgroups, subgroup));
    return (groupStudents + parts - 1) / parts;
}

// Дні й номери пар; пара 0 означає весь день.
using BusyTimes = QSet<QPair<int, int>>;

// Предмети, позначені для груп: за номером групи номери предметів.
using GroupSubjects = QHash<int, QSet<int>>;

inline bool containsTime(const BusyTimes &times, int day, int pair)
{
    return times.contains(qMakePair(day, 0)) || times.contains(qMakePair(day, pair));
}

// Побажання викладача: коли він не може вести пари, а коли лише не хотів би.
struct TeacherWishes {
    BusyTimes busy;
    BusyTimes unwanted;

    WishLevel at(int day, int pair) const {
        return containsTime(busy, day, pair) ? WishLevel::Busy : containsTime(unwanted, day, pair) ? WishLevel::Unwanted : WishLevel::None;
    }
    bool isEmpty() const { return busy.isEmpty() && unwanted.isEmpty(); }
    bool operator==(const TeacherWishes &other) const { return busy == other.busy && unwanted == other.unwanted; }
};

// Заміна викладача на одну дату. Пару позначають дата, номер і викладач за розкладом, а не її запис у базі:
// кожна зміна пари створює новий запис, і заміна зникала б разом зі старим.
struct Substitution {
    QDate date;
    int pairNumber = 0;
    int teacherId = 0;
    int substituteId = 0;

    QString teacherName;
    QString substituteName;
};

// Разова зміна пари: її скасовано, перенесено або проведено в іншій аудиторії. Пару позначено так само, як у заміні.
struct LessonChange {
    QDate date;           // коли пара мала бути за розкладом
    int pairNumber = 0;
    int teacherId = 0;
    QDate newDate;        // коли вона відбудеться; недійсна, якщо пару скасовано
    int newPair = 0;
    int classroomId = 0;  // 0 - аудиторія за розкладом

    QString teacherName;
    QString roomNumber;   // нової аудиторії
    int roomCapacity = 0;

    bool isCancelled() const { return date.isValid() && !newDate.isValid(); }
    bool isMoved() const { return newDate.isValid() && (newDate != date || newPair != pairNumber); }
    bool isSameLesson(const LessonChange &other) const { return date == other.date && pairNumber == other.pairNumber && teacherId == other.teacherId; }
    bool isSameChange(const LessonChange &other) const {
        return isSameLesson(other) && newDate == other.newDate && newPair == other.newPair && classroomId == other.classroomId;
    }
};

enum class Entity { Group, Teacher, Classroom, Subject };

// Навчальний тиждень: п'ять днів або шість, із суботою.
inline constexpr int WeekDays = 5;
inline constexpr int MaxWeekDays = 6;

// З якої до якої дати суботи навчальні, разом із цими датами. Без дат навчальна кожна субота.
struct SaturdayPeriod {
    QDate from;
    QDate to;

    bool isLimited() const { return from.isValid() && to.isValid(); }
    bool includes(const QDate &date) const { return !isLimited() || (from <= date && date <= to); }
    QList<QDate> saturdays() const;
    QString text() const;  // порожній, якщо період не обмежено
};

// Свято або канікули, разом із першим і останнім днем.
struct DayOff {
    QDate from;
    QDate to;
    QString name;

    bool includes(const QDate &date) const { return from <= date && date <= to; }
    bool operator==(const DayOff &other) const { return from == other.from && to == other.to && name == other.name; }
};

// Коли пар немає ні в кого, хоч би що стояло в розкладі.
struct StudyBreaks {
    QDate semesterEnd;  // останній день семестру; недійсна, якщо його не вказано
    QList<DayOff> daysOff;

    QString title(const QDate &date) const;   // назва свята чи «семестр закінчився»; порожньо, якщо пари відбуваються
    QString reason(const QDate &date) const;  // те саме реченням, разом із датами
    bool includes(const QDate &date) const { return !title(date).isEmpty(); }
};

inline QString weekTypeName(int weekType)
{
    switch (weekType) {
    case 0: return Lang::tr("Постійно (Кожного тижня)");
    case 1: return Lang::tr("1-й тиждень (Чисельник)");
    case 2: return Lang::tr("2-й тиждень (Знаменник)");
    case 3: return Lang::tr("3-й тиждень");
    default: return Lang::tr("4-й тиждень");
    }
}

class DatabaseManager {
public:
    static DatabaseManager& instance();

    bool connectToDatabase(const QString &dbPath);
    void closeDatabase();
    QString path() const { return m_dbPath; }

    QList<GroupItem> getGroups();
    QList<TeacherItem> getTeachers();
    QList<ClassroomItem> getClassrooms();
    QList<ClassroomItem> getFreeClassrooms(int dayOfWeek, int pairNumber, int weekType, const QList<int> &excludeRecordIds = {});
    QList<SubjectItem> getSubjects();
    QList<BellItem> getBellSchedule();

    bool saveGroup(int id, const QString &name, int students, QString &outErrorMessage);
    bool saveTeacher(int id, const QString &fullName, const QString &department, QString &outErrorMessage);
    // Без type тип наявної аудиторії лишається таким, як був.
    bool saveClassroom(int id, const QString &roomNumber, int capacity, QString &outErrorMessage, std::optional<RoomType> type = std::nullopt);
    bool saveSubject(int id, const QString &name, const QString &colorHex, QString &outErrorMessage);
    bool deleteEntity(Entity entity, int id, QString &outErrorMessage);
    int countLessons(Entity entity, int id);  // потокова пара рахується один раз; -1, якщо запит не вдався

    QList<PlanItem> getPlanItems();
    bool savePlanItem(const PlanItem &item, QString &outErrorMessage);
    bool deletePlanItem(int id, QString &outErrorMessage);
    int countPlanItems(Entity entity, int id);  // -1, якщо запит не вдався

    GroupSubjects getGroupSubjects();
    // Замінює списки лише тих груп, які є в subjects: зберігаються всі або жоден.
    bool saveGroupSubjects(const GroupSubjects &subjects, QString &outErrorMessage);

    QList<Substitution> getSubstitutions();
    // Усі зміни записуються разом або не записується жодна. Наявна заміна тієї самої пари замінюється новою.
    bool changeSubstitutions(const QList<Substitution> &saved, const QList<Substitution> &removed, QString &outErrorMessage);
    int countSubstitutions(int teacherId);  // де він за розкладом або замінює іншого; -1, якщо запит не вдався

    QList<LessonChange> getLessonChanges();
    // Так само разом або жодної. Наявна зміна тієї самої пари замінюється новою.
    bool saveLessonChanges(const QList<LessonChange> &saved, const QList<LessonChange> &removed, QString &outErrorMessage);
    int countLessonChanges(Entity entity, int id);  // для викладача чи нової аудиторії; -1, якщо запит не вдався

    TeacherWishes getTeacherWishes(int teacherId);
    bool saveTeacherWishes(int teacherId, const TeacherWishes &wishes, QString &outErrorMessage);

    int maxUsedPair();  // -1, якщо запит не вдався
    int maxWeekType();
    int studyDays();  // 6, якщо суботу ввімкнено або на неї вже є пари
    SaturdayPeriod saturdayPeriod();
    bool saveSaturday(bool enabled, const SaturdayPeriod &period = {});
    QList<DayOff> getDaysOff();
    bool saveDaysOff(const QList<DayOff> &daysOff, QString &outErrorMessage);  // замінює весь список
    StudyBreaks studyBreaks();
    int countLessonsOnDay(int day);  // потокова пара рахується один раз; -1, якщо запит не вдався
    bool updateBellSchedule(const QList<BellItem> &bells, QString &outErrorMessage);
    bool addScheduleRecord(const ScheduleRecord &record, QString &outErrorMessage);
    // Замінює записи replacedIds парою lesson для кожної з груп: зберігаються всі зміни або жодна.
    bool saveLesson(const ScheduleRecord &lesson, const QList<int> &groupIds, const QList<int> &replacedIds, QString &outErrorMessage);
    // Те саме для довільних записів: видаляє replacedIds і додає records.
    bool replaceRecords(const QList<int> &replacedIds, const QList<ScheduleRecord> &records, QString &outErrorMessage);
    QList<ScheduleRecord> getLessonRecords(const ScheduleRecord &lesson);  // по одному на кожну групу пари
    bool getScheduleRecord(int recordId, ScheduleRecord &outRecord);
    QList<ScheduleRecord> getScheduleForGroup(int groupId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForTeacher(int teacherId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForClassroom(int classroomId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForEntity(Entity entity, int id, int weekType = 0);
    QList<ScheduleRecord> getAllScheduleRecords();
    bool setLessonPinned(const ScheduleRecord &lesson, bool pinned, QString &outErrorMessage);  // для всіх груп пари
    bool setLessonType(const ScheduleRecord &lesson, LessonType type, QString &outErrorMessage);  // так само
    bool deleteScheduleRecords(const QList<int> &recordIds);
    bool deleteScheduleForGroup(int groupId);

    // Список після збою читання не відрізнити від порожнього, тому перший збій запам'ятовуємо:
    // перед читанням викликають clearReadError(), після нього перевіряють readError().
    void clearReadError() { m_readError.clear(); }
    QString readError() const { return m_readError; }

    QString setting(const QString &key);
    bool saveSetting(const QString &key, const QString &value);

    // Вимкнених типів програма не показує й не враховує, але записаних у базі не видаляє.
    bool usesLessonTypes() { return setting("lessonTypes") != "0"; }
    bool usesRoomTypes() { return setting("roomTypes") != "0"; }

    bool isEmpty();     // жодної групи, викладача, предмета, аудиторії чи свята; false й тоді, коли прочитати не вдалося
    bool needsSetup();  // базу щойно створено, і майстер першого запуску ще не показано
    // Видаляє все, разом із налаштуваннями в базі, повертає типові дзвінки й викликає fill: зберігаються всі зміни або жодна.
    bool startOver(const std::function<bool()> &fill, QString &outErrorMessage);

    UndoLog &undoLog() { return m_undoLog; }

    bool beginTransaction();
    bool transactionActive();
    bool commitTransaction();
    void rollbackTransaction();

    bool backupTo(const QString &path, QString &outErrorMessage);
    bool isValidBackup(const QString &path);  // чи це ціла база програми
    bool restoreFrom(const QString &path, QString &outErrorMessage, QString *outPreviousPath = nullptr);

private:
    DatabaseManager() = default;
    ~DatabaseManager();
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    void checkRead(const QSqlQuery &query);
    void abortAfterFailure(const QSqlError &error);
    bool runAtomic(const std::function<bool()> &action, QString &outErrorMessage);
    int countLessonsWhere(const char *column, int value);
    int countTables();
    bool createTables();
    bool upgradeTables();
    bool allowSaturday();
    bool seedBells();
    bool updateLesson(const ScheduleRecord &lesson, const char *column, int value, QString &outErrorMessage);
    bool runSave(int id, const QString &insertSql, const QString &updateSql, const QVariantMap &values,
                 const QString &duplicateMessage, QString &outErrorMessage);
    QString findConflict(const ScheduleRecord &record);
    QList<ScheduleRecord> loadSchedule(const QString &filterColumn, int filterId, int weekType);

    QSqlDatabase m_db;
    UndoLog m_undoLog;
    QString m_dbPath;
    QString m_readError;
};

// Дія користувача: усе, що змінено за життя цього об'єкта, скасовується одним Ctrl+Z.
class UndoStep {
public:
    explicit UndoStep(const QString &name) { DatabaseManager::instance().undoLog().beginStep(name); }
    ~UndoStep() { DatabaseManager::instance().undoLog().endStep(); }
    UndoStep(const UndoStep&) = delete;
    UndoStep& operator=(const UndoStep&) = delete;
};

#endif // DATABASEMANAGER_H
