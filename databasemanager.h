#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QString>
#include <QStringList>
#include <QList>
#include <QVariantMap>
#include <QColor>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

inline constexpr QChar kNewLine(QChar::LineFeed);

struct GroupItem {
    int id = 0;
    QString name;
};

struct TeacherItem {
    int id = 0;
    QString name;
    QString department;
};

struct ClassroomItem {
    int id = 0;
    QString roomNumber;
    int capacity = 0;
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

struct ScheduleRecord {
    int id = 0;
    int groupId = 0;
    int subjectId = 0;
    int teacherId = 0;
    int classroomId = 0;
    int dayOfWeek = 0;
    int pairNumber = 0;
    int weekType = 0;

    QString subjectName;
    QString teacherName;
    QString roomNumber;
    QString colorHex;
    QString groupName;
    QStringList groupNames;  // усі групи потокової пари, разом із groupName
};

// Потокова пара має окремий запис для кожної групи, а все інше в цих записах однакове.
inline bool sameLesson(const ScheduleRecord &a, const ScheduleRecord &b)
{
    return a.dayOfWeek == b.dayOfWeek && a.pairNumber == b.pairNumber && a.weekType == b.weekType
           && a.subjectId == b.subjectId && a.teacherId == b.teacherId && a.classroomId == b.classroomId;
}

enum class Entity { Group, Teacher, Classroom, Subject };

inline QString weekTypeName(int weekType)
{
    switch (weekType) {
    case 0: return "Постійно (Кожного тижня)";
    case 1: return "1-й тиждень (Чисельник)";
    case 2: return "2-й тиждень (Знаменник)";
    default: return QString("%1-й тиждень").arg(weekType);
    }
}

class DatabaseManager {
public:
    static DatabaseManager& instance();

    bool connectToDatabase(const QString &dbPath);
    void closeDatabase();

    QList<GroupItem> getGroups();
    QList<TeacherItem> getTeachers();
    QList<ClassroomItem> getClassrooms();
    QList<ClassroomItem> getFreeClassrooms(int dayOfWeek, int pairNumber, int weekType, const QList<int> &excludeRecordIds = {});
    QList<SubjectItem> getSubjects();
    QList<BellItem> getBellSchedule();

    bool saveGroup(int id, const QString &name, QString &outErrorMessage);
    bool saveTeacher(int id, const QString &fullName, const QString &department, QString &outErrorMessage);
    bool saveClassroom(int id, const QString &roomNumber, int capacity, QString &outErrorMessage);
    bool saveSubject(int id, const QString &name, const QString &colorHex, QString &outErrorMessage);
    bool deleteEntity(Entity entity, int id, QString &outErrorMessage);
    int countLessons(Entity entity, int id);  // потокова пара рахується один раз; -1, якщо запит не вдався

    int maxUsedPair();  // -1, якщо запит не вдався
    int maxWeekType();
    bool updateBellSchedule(const QList<BellItem> &bells, QString &outErrorMessage);
    bool addScheduleRecord(const ScheduleRecord &record, QString &outErrorMessage);
    // Замінює записи replacedIds парою lesson для кожної з груп: зберігаються всі зміни або жодна.
    bool saveLesson(const ScheduleRecord &lesson, const QList<int> &groupIds, const QList<int> &replacedIds, QString &outErrorMessage);
    QList<ScheduleRecord> getLessonRecords(const ScheduleRecord &lesson);  // по одному на кожну групу пари
    bool getScheduleRecord(int recordId, ScheduleRecord &outRecord);
    QList<ScheduleRecord> getScheduleForGroup(int groupId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForTeacher(int teacherId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForClassroom(int classroomId, int weekType = 0);
    QList<ScheduleRecord> getScheduleForEntity(Entity entity, int id, int weekType = 0);
    QList<ScheduleRecord> getAllScheduleRecords();
    bool deleteScheduleRecords(const QList<int> &recordIds);
    bool deleteScheduleForGroup(int groupId);

    // Список після збою читання не відрізнити від порожнього, тому перший збій запам'ятовуємо:
    // перед читанням викликають clearReadError(), після нього перевіряють readError().
    void clearReadError() { m_readError.clear(); }
    QString readError() const { return m_readError; }

    QString setting(const QString &key);
    bool saveSetting(const QString &key, const QString &value);

    bool beginTransaction();
    bool transactionActive();
    bool commitTransaction();
    void rollbackTransaction();

    bool backupTo(const QString &path, QString &outErrorMessage);
    bool restoreFrom(const QString &path, QString &outErrorMessage, QString *outPreviousPath = nullptr);

private:
    DatabaseManager() = default;
    ~DatabaseManager();
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    void checkRead(const QSqlQuery &query);
    int countTables();
    bool createTables();
    bool seedInitialData(bool withDemoData);
    bool runSave(int id, const QString &insertSql, const QString &updateSql, const QVariantMap &values,
                 const QString &duplicateMessage, QString &outErrorMessage);
    QString findConflict(const ScheduleRecord &record);
    bool isValidBackup(const QString &path);
    QList<ScheduleRecord> loadSchedule(const QString &filterColumn, int filterId, int weekType);

    QSqlDatabase m_db;
    QString m_dbPath;
    QString m_readError;
};

#endif // DATABASEMANAGER_H
