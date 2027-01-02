#include "databasemanager.h"
#include "language.h"
#include "databaseutils.h"
#include <algorithm>

namespace {
// Записи тієї самої пари, по одному на групу.
const char *const SameLesson = "day_of_week = :day AND pair_number = :pair AND week_type = :w_type AND subgroup = :sub "
                               "AND subject_id = :s_id AND teacher_id = :t_id AND classroom_id = :c_id";

void bindLesson(QSqlQuery &query, const ScheduleRecord &lesson)
{
    query.bindValue(":s_id", lesson.subjectId);
    query.bindValue(":t_id", lesson.teacherId);
    query.bindValue(":c_id", lesson.classroomId);
    query.bindValue(":day", lesson.dayOfWeek);
    query.bindValue(":pair", lesson.pairNumber);
    query.bindValue(":w_type", lesson.weekType);
    query.bindValue(":sub", lesson.subgroup);
}
}

QList<QDate> SaturdayPeriod::saturdays() const {
    QList<QDate> dates;
    if (!isLimited()) return dates;
    for (QDate d = from.addDays((Qt::Saturday - from.dayOfWeek() + 7) % 7); d <= to; d = d.addDays(7)) dates << d;
    return dates;
}

QString SaturdayPeriod::text() const {
    if (!isLimited()) return QString();
    const QString format = from.year() == to.year() ? "dd.MM" : "dd.MM.yyyy";
    return from.toString(format) + " - " + to.toString(format);
}

QString StudyBreaks::title(const QDate &date) const {
    for (const auto &dayOff : daysOff) {
        if (dayOff.includes(date)) return dayOff.name;
    }
    return semesterEnd.isValid() && date > semesterEnd ? Lang::tr("семестр закінчився") : QString();
}

QString StudyBreaks::reason(const QDate &date) const {
    const QString format = "dd.MM.yyyy";
    for (const auto &dayOff : daysOff) {
        if (!dayOff.includes(date)) continue;
        const QString dates = dayOff.from == dayOff.to ? dayOff.from.toString(format) : dayOff.from.toString(format) + " - " + dayOff.to.toString(format);
        return Lang::tr("Пар немає: %1 (%2).").arg(dayOff.name, dates);
    }
    return semesterEnd.isValid() && date > semesterEnd ? Lang::tr("Семестр закінчився ") + semesterEnd.toString(format) + "." : QString();
}

int DatabaseManager::maxWeekType() {
    QSqlQuery query("SELECT COALESCE(MAX(week_type), 0) FROM schedule;", m_db);
    const int type = query.next() ? query.value(0).toInt() : 0;
    checkRead(query);
    return type;
}

int DatabaseManager::studyDays() {
    if (setting("saturday") == "1") return MaxWeekDays;
    QSqlQuery query("SELECT EXISTS (SELECT 1 FROM schedule WHERE day_of_week > 5);", m_db);
    const bool used = query.next() && query.value(0).toBool();
    checkRead(query);
    return used ? MaxWeekDays : WeekDays;
}

// Обидві дати лежать в одному записі, щоб період не міг зберегтися наполовину.
SaturdayPeriod DatabaseManager::saturdayPeriod() {
    const QStringList dates = setting("saturdayPeriod").split('/');
    const SaturdayPeriod period{QDate::fromString(dates.value(0), Qt::ISODate), QDate::fromString(dates.value(1), Qt::ISODate)};
    return period.saturdays().isEmpty() ? SaturdayPeriod() : period;
}

bool DatabaseManager::saveSaturday(bool enabled, const SaturdayPeriod &period) {
    const QString dates = enabled && period.isLimited()
                              ? period.from.toString(Qt::ISODate) + '/' + period.to.toString(Qt::ISODate) : QString("");
    if (!m_db.transaction()) return false;
    if (saveSetting("saturday", enabled ? "1" : "0") && saveSetting("saturdayPeriod", dates) && m_db.commit()) return true;
    m_db.rollback();
    return false;
}

QList<DayOff> DatabaseManager::getDaysOff() {
    QList<DayOff> list;
    QSqlQuery query("SELECT first_date, last_date, name FROM days_off ORDER BY first_date, last_date, id;", m_db);
    while (query.next()) {
        const DayOff dayOff{QDate::fromString(query.value(0).toString(), Qt::ISODate), QDate::fromString(query.value(1).toString(), Qt::ISODate),
                            query.value(2).toString()};
        if (dayOff.from.isValid() && dayOff.to.isValid()) list << dayOff;
    }
    checkRead(query);
    return list;
}

bool DatabaseManager::saveDaysOff(const QList<DayOff> &daysOff, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        bool ok = query.exec("DELETE FROM days_off;");
        if (ok) query.prepare("INSERT INTO days_off (first_date, last_date, name) VALUES (:first, :last, :name);");
        for (const auto &dayOff : daysOff) {
            if (!ok) break;
            query.bindValue(":first", dayOff.from.toString(Qt::ISODate));
            query.bindValue(":last", dayOff.to.toString(Qt::ISODate));
            query.bindValue(":name", dayOff.name);
            ok = query.exec();
        }
        if (ok) return true;
        outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
        abortAfterFailure(query.lastError());
        return false;
    }, outErrorMessage);
}

StudyBreaks DatabaseManager::studyBreaks() {
    StudyBreaks breaks{QDate::fromString(setting("semesterEnd"), Qt::ISODate), getDaysOff()};
    // Попередня версія програми змінює лише початок. Кінець, що лишився від минулого семестру, сховав би всі пари.
    const QDate start = QDate::fromString(setting("semesterStart"), Qt::ISODate);
    if (start.isValid() && breaks.semesterEnd < start) breaks.semesterEnd = QDate();
    return breaks;
}

int DatabaseManager::countLessons(Entity entity, int id) {
    return countLessonsWhere(scheduleColumnOf(entity), id);
}

int DatabaseManager::countLessonsOnDay(int day) {
    return countLessonsWhere("day_of_week", day);
}

int DatabaseManager::countLessonsWhere(const char *column, int value) {
    QSqlQuery query(m_db);
    query.prepare(QString("SELECT COUNT(*) FROM (SELECT DISTINCT subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup "
                          "FROM schedule WHERE %1 = :value);").arg(column));
    query.bindValue(":value", value);
    return (query.exec() && query.next()) ? query.value(0).toInt() : -1;
}

QList<ClassroomItem> DatabaseManager::getFreeClassrooms(int dayOfWeek, int pairNumber, int weekType, const QList<int> &excludeRecordIds) {
    QList<ClassroomItem> list;
    QSqlQuery query(m_db);
    const bool prepared = query.prepare(QString(R"(
        SELECT c.id, c.room_number, c.capacity, c.room_type FROM classrooms c
        WHERE c.id NOT IN (
            SELECT s.classroom_id FROM schedule s
            WHERE s.id NOT IN (%1) AND s.day_of_week = :day AND s.pair_number = :pair
              AND (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type))
        ORDER BY c.id;
    )").arg(idList(excludeRecordIds)));
    query.bindValue(":day", dayOfWeek);
    query.bindValue(":pair", pairNumber);
    query.bindValue(":w_all", weekType);
    query.bindValue(":w_type", weekType);

    const bool typed = usesRoomTypes();
    if (prepared) query.exec();
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt(), typed ? RoomType(query.value(3).toInt()) : RoomType::None});
    }
    checkRead(query);
    sortByName(list, [](const ClassroomItem &c) { return c.roomNumber; });
    std::stable_sort(list.begin(), list.end(), [](const ClassroomItem &a, const ClassroomItem &b) { return a.capacity < b.capacity; });
    return list;
}

QString DatabaseManager::findConflict(const ScheduleRecord &record) {
    struct Check {
        const char *column;
        int value;
        int subgroup;  // різні підгрупи займаються одночасно, але викладач і аудиторія в них мають бути різні
        QString message;
    };

    const Check checks[] = {
        {"s.teacher_id", record.teacherId, 0, Lang::tr("Конфлікт: викладач вже веде пару у групи %1 у цей час!")},
        {"s.classroom_id", record.classroomId, 0, Lang::tr("Конфлікт: аудиторія вже зайнята групою %1 у цей час!")},
        {"s.group_id", record.groupId, record.subgroup, Lang::tr("Конфлікт: у групи %1 вже є пара у цей час!")}
    };

    for (const auto &c : checks) {
        QSqlQuery query(m_db);
        query.prepare(QString("SELECT g.name, s.subgroup FROM schedule s JOIN groups g ON s.group_id = g.id "
                              "WHERE %1 = :value AND s.id != :self AND s.day_of_week = :day AND s.pair_number = :pair "
                              "AND (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type) "
                              "AND (s.subgroup = 0 OR :sub_all = 0 OR s.subgroup = :sub) "
                              // Та сама пара іншої групи: групи займаються разом, це потік, а не конфлікт.
                              "AND NOT (s.group_id != :group AND s.subject_id = :subject AND s.teacher_id = :teacher "
                              "AND s.classroom_id = :room AND s.week_type = :w_same AND s.subgroup = :sub_same) LIMIT 1;")
                          .arg(c.column));
        query.bindValue(":value", c.value);
        query.bindValue(":self", record.id);
        query.bindValue(":day", record.dayOfWeek);
        query.bindValue(":pair", record.pairNumber);
        query.bindValue(":w_all", record.weekType);
        query.bindValue(":w_type", record.weekType);
        query.bindValue(":sub_all", c.subgroup);
        query.bindValue(":sub", c.subgroup);
        query.bindValue(":group", record.groupId);
        query.bindValue(":subject", record.subjectId);
        query.bindValue(":teacher", record.teacherId);
        query.bindValue(":room", record.classroomId);
        query.bindValue(":w_same", record.weekType);
        query.bindValue(":sub_same", record.subgroup);

        if (!query.exec())
            return Lang::tr("Помилка бази даних: ") + query.lastError().text();
        if (query.next())
            return c.message.arg(groupLabel(query.value(0).toString(), query.value(1).toInt()));
    }
    return QString();
}

bool DatabaseManager::addScheduleRecord(const ScheduleRecord &record, QString &outErrorMessage) {
    if (record.groupId <= 0 || record.subjectId <= 0 || record.teacherId <= 0 || record.classroomId <= 0) {
        outErrorMessage = Lang::tr("Заповніть усі поля: група, предмет, викладач та аудиторія.");
        return false;
    }

    outErrorMessage = findConflict(record);
    if (!outErrorMessage.isEmpty())
        return false;

    // Група, що приєднується до закріпленого потоку, теж закріплена; закріплена пара закріплює потік, до якого потрапила.
    // Так само з типом заняття: не вказаний беремо з потоку, а вказаний стає типом усього потоку.
    QSqlQuery query(m_db);
    query.prepare(QString("SELECT MAX(pinned), MAX(lesson_type) FROM schedule WHERE %1;").arg(SameLesson));
    bindLesson(query, record);
    const bool found = query.exec() && query.next();
    const bool pinned = record.pinned || (found && query.value(0).toBool());
    const LessonType type = found && record.lessonType == LessonType::None ? LessonType(query.value(1).toInt()) : record.lessonType;

    query.prepare("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup, pinned, lesson_type) "
                  "VALUES (:g_id, :s_id, :t_id, :c_id, :day, :pair, :w_type, :sub, :pinned, :type);");
    query.bindValue(":g_id", record.groupId);
    query.bindValue(":pinned", pinned ? 1 : 0);
    query.bindValue(":type", static_cast<int>(type));
    bindLesson(query, record);

    if (!query.exec()) {
        outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
        abortAfterFailure(query.lastError());
        return false;
    }
    return (!pinned || setLessonPinned(record, true, outErrorMessage))
           && (type == LessonType::None || setLessonType(record, type, outErrorMessage));
}

bool DatabaseManager::setLessonPinned(const ScheduleRecord &lesson, bool pinned, QString &outErrorMessage) {
    return updateLesson(lesson, "pinned", pinned ? 1 : 0, outErrorMessage);
}

bool DatabaseManager::setLessonType(const ScheduleRecord &lesson, LessonType type, QString &outErrorMessage) {
    return updateLesson(lesson, "lesson_type", static_cast<int>(type), outErrorMessage);
}

// Записує в усі групи пари те, що в них спільне.
bool DatabaseManager::updateLesson(const ScheduleRecord &lesson, const char *column, int value, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    query.prepare(QString("UPDATE schedule SET %1 = :value WHERE %1 != :value_now AND %2;").arg(column, SameLesson));
    query.bindValue(":value", value);
    query.bindValue(":value_now", value);
    bindLesson(query, lesson);
    if (query.exec()) return true;
    outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
    abortAfterFailure(query.lastError());
    return false;
}

bool DatabaseManager::saveLesson(const ScheduleRecord &lesson, const QList<int> &groupIds, const QList<int> &replacedIds,
                                 QString &outErrorMessage) {
    if (groupIds.isEmpty()) {
        outErrorMessage = Lang::tr("Позначте хоча б одну групу.");
        return false;
    }
    QList<ScheduleRecord> records;
    for (int groupId : groupIds) {
        records.append(lesson);
        records.last().groupId = groupId;
    }
    return replaceRecords(replacedIds, records, outErrorMessage);
}

bool DatabaseManager::replaceRecords(const QList<int> &replacedIds, const QList<ScheduleRecord> &records, QString &outErrorMessage) {
    if (!m_db.transaction()) {
        outErrorMessage = Lang::tr("Помилка бази даних: ") + m_db.lastError().text();
        return false;
    }

    // Старі записи прибираємо до перевірки: інакше пара конфліктувала б сама із собою.
    bool ok = replacedIds.isEmpty() || deleteScheduleRecords(replacedIds);
    if (!ok) outErrorMessage = Lang::tr("Не вдалося замінити пару: її вже видалено або база недоступна.");
    for (int i = 0; ok && i < records.size(); ++i) ok = addScheduleRecord(records[i], outErrorMessage);
    if (ok && !m_db.commit()) {
        outErrorMessage = Lang::tr("Помилка бази даних: ") + m_db.lastError().text();
        ok = false;
    }
    if (!ok) m_db.rollback();
    return ok;
}

bool DatabaseManager::getScheduleRecord(int recordId, ScheduleRecord &outRecord) {
    QSqlQuery query(m_db);
    const bool prepared = query.prepare("SELECT id, group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup, pinned, lesson_type "
                  "FROM schedule WHERE id = :id;");
    query.bindValue(":id", recordId);
    if (!prepared || !query.exec() || !query.next()) {
        checkRead(query);
        return false;
    }

    outRecord.id = query.value(0).toInt();
    outRecord.groupId = query.value(1).toInt();
    outRecord.subjectId = query.value(2).toInt();
    outRecord.teacherId = query.value(3).toInt();
    outRecord.classroomId = query.value(4).toInt();
    outRecord.dayOfWeek = query.value(5).toInt();
    outRecord.pairNumber = query.value(6).toInt();
    outRecord.weekType = query.value(7).toInt();
    outRecord.subgroup = query.value(8).toInt();
    outRecord.pinned = query.value(9).toBool();
    outRecord.lessonType = LessonType(query.value(10).toInt());
    outRecord.typeHidden = !usesLessonTypes();
    return true;
}

QList<ScheduleRecord> DatabaseManager::loadSchedule(const QString &filterColumn, int filterId, int weekType) {
    QList<ScheduleRecord> list;

    QString sql = R"SQL(
        SELECT s.id, s.group_id, s.subject_id, s.teacher_id, s.classroom_id,
               s.day_of_week, s.pair_number, s.week_type,
               sub.name, t.full_name, c.room_number, sub.color_hex, g.name,
               (SELECT group_concat(g2.name, char(31)) FROM schedule s2 JOIN groups g2 ON s2.group_id = g2.id
                WHERE s2.day_of_week = s.day_of_week AND s2.pair_number = s.pair_number AND s2.week_type = s.week_type
                  AND s2.subject_id = s.subject_id AND s2.teacher_id = s.teacher_id AND s2.classroom_id = s.classroom_id
                  AND s2.subgroup = s.subgroup),
               s.subgroup, g.student_count, (SELECT MAX(s3.subgroup) FROM schedule s3 WHERE s3.group_id = s.group_id), c.capacity,
               (SELECT MIN(b.unwanted) FROM teacher_busy_times b WHERE b.teacher_id = s.teacher_id AND b.day_of_week = s.day_of_week
                       AND b.pair_number IN (0, s.pair_number)), s.pinned, s.lesson_type, c.room_type
        FROM schedule s
        JOIN subjects sub ON s.subject_id = sub.id
        JOIN teachers t ON s.teacher_id = t.id
        JOIN classrooms c ON s.classroom_id = c.id
        JOIN groups g ON s.group_id = g.id
        WHERE (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type)
    )SQL";
    if (!filterColumn.isEmpty()) {
        sql += QString(" AND %1 = :filter").arg(filterColumn);
    }
    sql += " ORDER BY s.day_of_week, s.pair_number, s.week_type, s.subgroup;";

    QSqlQuery query(m_db);
    const bool prepared = query.prepare(sql);
    query.bindValue(":w_all", weekType);
    query.bindValue(":w_type", weekType);
    if (!filterColumn.isEmpty()) query.bindValue(":filter", filterId);

    const bool lessonTypes = usesLessonTypes(), roomTypes = usesRoomTypes();
    if (prepared) query.exec();
    while (query.next()) {
        ScheduleRecord r;
        r.id = query.value(0).toInt();
        r.groupId = query.value(1).toInt();
        r.subjectId = query.value(2).toInt();
        r.teacherId = query.value(3).toInt();
        r.classroomId = query.value(4).toInt();
        r.dayOfWeek = query.value(5).toInt();
        r.pairNumber = query.value(6).toInt();
        r.weekType = query.value(7).toInt();
        r.subjectName = query.value(8).toString();
        r.teacherName = query.value(9).toString();
        r.roomNumber = query.value(10).toString();
        r.colorHex = query.value(11).toString();
        r.groupName = query.value(12).toString();
        r.groupNames = query.value(13).toString().split(QChar(31));
        r.groupNames.removeDuplicates();  // у старих базах трапляються однакові записи однієї групи
        if (r.groupNames.size() > 1) sortNames(r.groupNames);
        r.subgroup = query.value(14).toInt();
        r.students = studentsOnLesson(query.value(15).toInt(), query.value(16).toInt(), r.subgroup);
        r.roomCapacity = query.value(17).toInt();
        // Коли час позначено двічі, важить суворіша позначка.
        r.wish = query.value(18).isNull() ? WishLevel::None : query.value(18).toBool() ? WishLevel::Unwanted : WishLevel::Busy;
        r.pinned = query.value(19).toBool();
        r.lessonType = LessonType(query.value(20).toInt());
        r.typeHidden = !lessonTypes;
        if (roomTypes) r.roomType = RoomType(query.value(21).toInt());
        list.append(r);
    }
    checkRead(query);
    return list;
}

QList<ScheduleRecord> DatabaseManager::getScheduleForEntity(Entity entity, int id, int weekType) {
    switch (entity) {
    case Entity::Group: return loadSchedule("s.group_id", id, weekType);
    case Entity::Teacher: return loadSchedule("s.teacher_id", id, weekType);
    case Entity::Classroom: return loadSchedule("s.classroom_id", id, weekType);
    default: return loadSchedule("s.subject_id", id, weekType);
    }
}

QList<ScheduleRecord> DatabaseManager::getScheduleForGroup(int groupId, int weekType) {
    return loadSchedule("s.group_id", groupId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getScheduleForTeacher(int teacherId, int weekType) {
    return loadSchedule("s.teacher_id", teacherId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getScheduleForClassroom(int classroomId, int weekType) {
    return loadSchedule("s.classroom_id", classroomId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getLessonRecords(const ScheduleRecord &lesson) {
    QList<ScheduleRecord> records;
    for (const auto &r : loadSchedule("s.teacher_id", lesson.teacherId, lesson.weekType)) {
        if (sameLesson(r, lesson)) records.append(r);
    }
    return records;
}

QList<ScheduleRecord> DatabaseManager::getAllScheduleRecords() {
    return loadSchedule(QString(), 0, 0);
}

bool DatabaseManager::deleteScheduleRecords(const QList<int> &recordIds) {
    QSqlQuery query(m_db);
    return query.exec(QString("DELETE FROM schedule WHERE id IN (%1);").arg(idList(recordIds)))
           && query.numRowsAffected() > 0;
}

bool DatabaseManager::deleteScheduleForGroup(int groupId) {
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM schedule WHERE group_id = :id;");
    query.bindValue(":id", groupId);
    return query.exec();
}
