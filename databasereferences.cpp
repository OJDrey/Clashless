#include "databasemanager.h"
#include "language.h"
#include "databaseutils.h"

namespace {
const char *tableOf(Entity entity)
{
    switch (entity) {
    case Entity::Group: return "groups";
    case Entity::Teacher: return "teachers";
    case Entity::Classroom: return "classrooms";
    default: return "subjects";
    }
}
}

QList<GroupItem> DatabaseManager::getGroups() {
    QList<GroupItem> list;
    QSqlQuery query("SELECT g.id, g.name, g.student_count, (SELECT MAX(s.subgroup) FROM schedule s WHERE s.group_id = g.id) "
                    "FROM groups g ORDER BY g.id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt(), query.value(3).toInt()});
    }
    checkRead(query);
    sortByName(list, [](const GroupItem &g) { return g.name; });
    return list;
}

QList<TeacherItem> DatabaseManager::getTeachers() {
    QList<TeacherItem> list;
    QSqlQuery query("SELECT id, full_name, department FROM teachers ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    sortByName(list, [](const TeacherItem &t) { return t.name; });
    return list;
}

QList<ClassroomItem> DatabaseManager::getClassrooms() {
    QList<ClassroomItem> list;
    const bool typed = usesRoomTypes();
    QSqlQuery query("SELECT id, room_number, capacity, room_type FROM classrooms ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt(), typed ? RoomType(query.value(3).toInt()) : RoomType::None});
    }
    checkRead(query);
    sortByName(list, [](const ClassroomItem &c) { return c.roomNumber; });
    return list;
}

QList<SubjectItem> DatabaseManager::getSubjects() {
    QList<SubjectItem> list;
    QSqlQuery query("SELECT id, name, color_hex FROM subjects ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    sortByName(list, [](const SubjectItem &s) { return s.name; });
    return list;
}

QList<BellItem> DatabaseManager::getBellSchedule() {
    QList<BellItem> list;
    QSqlQuery query("SELECT pair_number, start_time, end_time FROM bells ORDER BY pair_number;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    return list;
}

bool DatabaseManager::runSave(int id, const QString &insertSql, const QString &updateSql, const QVariantMap &values,
                              const QString &duplicateMessage, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    query.prepare(id > 0 ? updateSql : insertSql);
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        query.bindValue(":" + it.key(), it.value());
    }
    if (id > 0) query.bindValue(":id", id);

    if (!query.exec()) {
        const QString text = query.lastError().text();
        outErrorMessage = text.contains("UNIQUE", Qt::CaseInsensitive)
                              ? duplicateMessage
                              : Lang::tr("Помилка бази даних: ") + text;
        abortAfterFailure(query.lastError());
        return false;
    }
    return true;
}

bool DatabaseManager::saveGroup(int id, const QString &name, int students, QString &outErrorMessage) {
    if (name.trimmed().isEmpty()) {
        outErrorMessage = Lang::tr("Назва групи не може бути порожньою.");
        return false;
    }
    return runSave(id,
                   "INSERT INTO groups (name, student_count) VALUES (:name, :students);",
                   "UPDATE groups SET name = :name, student_count = :students WHERE id = :id;",
                   {{"name", name.trimmed()}, {"students", qMax(0, students)}},
                   Lang::tr("Група з такою назвою вже існує."), outErrorMessage);
}

bool DatabaseManager::saveTeacher(int id, const QString &fullName, const QString &department, QString &outErrorMessage) {
    if (fullName.trimmed().isEmpty()) {
        outErrorMessage = Lang::tr("ПІБ викладача не може бути порожнім.");
        return false;
    }
    return runSave(id,
                   "INSERT INTO teachers (full_name, department) VALUES (:name, :dept);",
                   "UPDATE teachers SET full_name = :name, department = :dept WHERE id = :id;",
                   {{"name", fullName.trimmed()}, {"dept", department.trimmed()}},
                   Lang::tr("Такий викладач вже існує."), outErrorMessage);
}

bool DatabaseManager::saveClassroom(int id, const QString &roomNumber, int capacity, QString &outErrorMessage, std::optional<RoomType> type) {
    if (roomNumber.trimmed().isEmpty()) {
        outErrorMessage = Lang::tr("Номер аудиторії не може бути порожнім.");
        return false;
    }
    return runSave(id,
                   "INSERT INTO classrooms (room_number, capacity, room_type) VALUES (:room, :cap, COALESCE(:type, 0));",
                   "UPDATE classrooms SET room_number = :room, capacity = :cap, room_type = COALESCE(:type, room_type) WHERE id = :id;",
                   {{"room", roomNumber.trimmed()}, {"cap", capacity > 0 ? capacity : 30}, {"type", type ? QVariant(static_cast<int>(*type)) : QVariant()}},
                   Lang::tr("Аудиторія з таким номером вже існує."), outErrorMessage);
}

bool DatabaseManager::saveSubject(int id, const QString &name, const QString &colorHex, QString &outErrorMessage) {
    if (name.trimmed().isEmpty()) {
        outErrorMessage = Lang::tr("Назва предмета не може бути порожньою.");
        return false;
    }
    const QString color = QColor::isValidColorName(colorHex) ? colorHex : QString("#4CAF50");
    return runSave(id,
                   "INSERT INTO subjects (name, color_hex) VALUES (:name, :color);",
                   "UPDATE subjects SET name = :name, color_hex = :color WHERE id = :id;",
                   {{"name", name.trimmed()}, {"color", color}},
                   Lang::tr("Такий предмет вже існує."), outErrorMessage);
}

bool DatabaseManager::deleteEntity(Entity entity, int id, QString &outErrorMessage) {
    if (id <= 0) {
        outErrorMessage = Lang::tr("Некоректний ідентифікатор запису.");
        return false;
    }

    return runAtomic([&] {
        QSqlQuery query(m_db);
        query.prepare(QString("DELETE FROM %1 WHERE id = :id;").arg(tableOf(entity)));
        query.bindValue(":id", id);
        if (!query.exec()) {
            outErrorMessage = Lang::tr("Помилка видалення: ") + query.lastError().text();
            return false;
        }
        if (query.numRowsAffected() <= 0) {
            outErrorMessage = Lang::tr("Запис не знайдено.");
            return false;
        }
        // Рядок плану без жодної групи нікому не потрібен.
        if (entity == Entity::Group && !query.exec("DELETE FROM plan_items WHERE id NOT IN (SELECT plan_id FROM plan_groups);")) {
            outErrorMessage = Lang::tr("Помилка видалення: ") + query.lastError().text();
            return false;
        }
        return true;
    }, outErrorMessage);
}

GroupSubjects DatabaseManager::getGroupSubjects() {
    GroupSubjects subjects;
    QSqlQuery query("SELECT group_id, subject_id FROM group_subjects;", m_db);
    while (query.next()) subjects[query.value(0).toInt()].insert(query.value(1).toInt());
    checkRead(query);
    return subjects;
}

bool DatabaseManager::saveGroupSubjects(const GroupSubjects &subjects, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        bool ok = true;
        for (auto it = subjects.cbegin(); it != subjects.cend(); ++it) {
            ok = ok && query.exec(QString("DELETE FROM group_subjects WHERE group_id = %1;").arg(it.key()));
            for (int subjectId : it.value()) {
                ok = ok && query.exec(QString("INSERT INTO group_subjects (group_id, subject_id) VALUES (%1, %2);").arg(it.key()).arg(subjectId));
            }
        }
        if (!ok) {
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
        }
        return ok;
    }, outErrorMessage);
}

TeacherWishes DatabaseManager::getTeacherWishes(int teacherId) {
    TeacherWishes wishes;
    QSqlQuery query(m_db);
    const bool prepared = query.prepare("SELECT day_of_week, pair_number, unwanted FROM teacher_busy_times WHERE teacher_id = :id;");
    query.bindValue(":id", teacherId);
    if (prepared) query.exec();
    while (query.next()) (query.value(2).toBool() ? wishes.unwanted : wishes.busy).insert(qMakePair(query.value(0).toInt(), query.value(1).toInt()));
    checkRead(query);
    return wishes;
}

bool DatabaseManager::saveTeacherWishes(int teacherId, const TeacherWishes &wishes, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        query.prepare("DELETE FROM teacher_busy_times WHERE teacher_id = :id;");
        query.bindValue(":id", teacherId);
        bool ok = query.exec();
        if (ok) ok = query.prepare("INSERT INTO teacher_busy_times (teacher_id, day_of_week, pair_number, unwanted) VALUES (:id, :day, :pair, :unwanted);");
        const auto insert = [&](const BusyTimes &times, bool unwanted) {
            for (const auto &time : times) {
                if (!ok) return;
                query.bindValue(":id", teacherId);
                query.bindValue(":day", time.first);
                query.bindValue(":pair", time.second);
                query.bindValue(":unwanted", unwanted ? 1 : 0);
                ok = query.exec();
            }
        };
        insert(wishes.busy, false);
        insert(wishes.unwanted - wishes.busy, true);
        if (!ok) {
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
        }
        return ok;
    }, outErrorMessage);
}

// Заняття на парах, яких немає в дзвінках (зі старого імпорту), не мають блокувати зміну наявних пар.
int DatabaseManager::maxUsedPair() {
    QSqlQuery query("SELECT COALESCE(MAX(pair_number), 0) FROM schedule "
                    "WHERE pair_number IN (SELECT pair_number FROM bells);", m_db);
    return query.next() ? query.value(0).toInt() : -1;
}

bool DatabaseManager::updateBellSchedule(const QList<BellItem> &bells, QString &outErrorMessage) {
    if (bells.isEmpty()) {
        outErrorMessage = Lang::tr("Розклад дзвінків не може бути порожнім.");
        return false;
    }

    QSqlQuery query(m_db);
    const int usedPair = maxUsedPair();
    if (usedPair < 0) {
        outErrorMessage = Lang::tr("Не вдалося перевірити, які пари використовуються. Дзвінки не змінено.");
        return false;
    }
    if (usedPair > bells.size()) {
        outErrorMessage = Lang::tr("У розкладі вже є заняття на %1-й парі. Видалення пар, що використовуються, неможливе.")
                              .arg(usedPair);
        return false;
    }

    if (!m_db.transaction()) {
        outErrorMessage = m_db.lastError().text();
        return false;
    }
    if (!query.exec("DELETE FROM bells;")) {
        outErrorMessage = query.lastError().text();
        m_db.rollback();
        return false;
    }

    query.prepare("INSERT INTO bells (pair_number, start_time, end_time) VALUES (:p, :s, :e);");
    for (const auto &b : bells) {
        query.bindValue(":p", b.pairNumber);
        query.bindValue(":s", b.startTime);
        query.bindValue(":e", b.endTime);
        if (!query.exec()) {
            outErrorMessage = query.lastError().text();
            m_db.rollback();
            return false;
        }
    }

    if (!m_db.commit()) {
        outErrorMessage = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}
