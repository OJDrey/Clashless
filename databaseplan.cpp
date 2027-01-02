#include "databasemanager.h"
#include "language.h"
#include "databaseutils.h"
#include <QHash>
#include <algorithm>

QList<PlanItem> DatabaseManager::getPlanItems() {
    QHash<int, QStringList> names;
    QHash<int, QHash<QString, int>> ids;
    QSqlQuery groups("SELECT p.plan_id, g.id, g.name FROM plan_groups p JOIN groups g ON p.group_id = g.id;", m_db);
    while (groups.next()) {
        const int plan = groups.value(0).toInt();
        names[plan] << groups.value(2).toString();
        ids[plan].insert(groups.value(2).toString(), groups.value(1).toInt());
    }
    checkRead(groups);

    QList<PlanItem> list;
    QSqlQuery query(R"(SELECT p.id, p.subject_id, p.teacher_id, p.classroom_id, p.subgroup, p.pairs_per_two_weeks,
                              s.name, t.full_name, c.room_number, s.color_hex, p.lesson_type, p.room_type
                       FROM plan_items p JOIN subjects s ON p.subject_id = s.id JOIN teachers t ON p.teacher_id = t.id
                       LEFT JOIN classrooms c ON p.classroom_id = c.id ORDER BY p.id;)", m_db);
    const bool lessonTypes = usesLessonTypes(), roomTypes = usesRoomTypes();
    while (query.next()) {
        PlanItem item;
        item.id = query.value(0).toInt();
        item.subjectId = query.value(1).toInt();
        item.teacherId = query.value(2).toInt();
        item.classroomId = query.value(3).toInt();
        item.subgroup = query.value(4).toInt();
        item.pairsPerTwoWeeks = query.value(5).toInt();
        item.subjectName = query.value(6).toString();
        item.teacherName = query.value(7).toString();
        item.roomNumber = query.value(8).toString();
        item.colorHex = query.value(9).toString();
        item.lessonType = LessonType(query.value(10).toInt());
        item.roomType = RoomType(query.value(11).toInt());
        item.lessonTypeHidden = !lessonTypes;
        item.roomTypeHidden = !roomTypes;
        item.groupNames = names.value(item.id);
        sortNames(item.groupNames);
        for (const QString &name : item.groupNames) item.groupIds << ids[item.id].value(name);
        if (!item.groupIds.isEmpty()) list.append(item);
    }
    checkRead(query);
    sortByName(list, [](const PlanItem &p) { return p.subjectName; });
    sortByName(list, [](const PlanItem &p) { return p.groupNames.join(", "); });
    return list;
}

bool DatabaseManager::savePlanItem(const PlanItem &item, QString &outErrorMessage) {
    if (item.groupIds.isEmpty() || item.subjectId <= 0 || item.teacherId <= 0) {
        outErrorMessage = Lang::tr("Позначте хоча б одну групу, виберіть предмет і викладача.");
        return false;
    }
    QList<int> groupIds = item.groupIds;
    std::sort(groupIds.begin(), groupIds.end());

    const int lessonType = static_cast<int>(item.lessonType);
    const int roomType = static_cast<int>(item.classroomId > 0 ? RoomType::None : item.roomType);

    // Новий рядок, який від наявного відрізняється лише вимкненим типом, на екрані був би таким самим.
    const bool anyLessonType = item.id == 0 && !usesLessonTypes(), anyRoomType = item.id == 0 && !usesRoomTypes();
    QSqlQuery query(m_db);
    query.prepare(R"(SELECT 1 FROM plan_items p WHERE p.id != :id AND p.subject_id = :subject AND p.teacher_id = :teacher
                      AND p.subgroup = :subgroup AND COALESCE(p.classroom_id, 0) = :room
                      AND (:any_lesson_type OR p.lesson_type = :lesson_type) AND (:any_room_type OR p.room_type = :room_type)
                      AND (SELECT group_concat(group_id) FROM (SELECT group_id FROM plan_groups WHERE plan_id = p.id ORDER BY group_id)) = :groups;)");
    query.bindValue(":id", item.id);
    query.bindValue(":subject", item.subjectId);
    query.bindValue(":teacher", item.teacherId);
    query.bindValue(":subgroup", item.subgroup);
    query.bindValue(":room", item.classroomId);
    query.bindValue(":any_lesson_type", anyLessonType ? 1 : 0);
    query.bindValue(":lesson_type", lessonType);
    query.bindValue(":any_room_type", anyRoomType ? 1 : 0);
    query.bindValue(":room_type", roomType);
    query.bindValue(":groups", idList(groupIds));
    if (!query.exec()) {
        outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
        return false;
    }
    if (query.next()) {
        outErrorMessage = Lang::tr("Такий рядок у плані вже є. Змініть у ньому кількість пар.");
        return false;
    }
    query.finish();

    return runAtomic([&] {
        query.prepare(item.id > 0 ? "UPDATE plan_items SET subject_id = :subject, teacher_id = :teacher, classroom_id = :room, "
                                    "subgroup = :subgroup, pairs_per_two_weeks = :pairs, lesson_type = :lesson_type, room_type = :room_type WHERE id = :id;"
                                  : "INSERT INTO plan_items (subject_id, teacher_id, classroom_id, subgroup, pairs_per_two_weeks, lesson_type, room_type) "
                                    "VALUES (:subject, :teacher, :room, :subgroup, :pairs, :lesson_type, :room_type);");
        query.bindValue(":subject", item.subjectId);
        query.bindValue(":teacher", item.teacherId);
        query.bindValue(":room", item.classroomId > 0 ? QVariant(item.classroomId) : QVariant());
        query.bindValue(":subgroup", item.subgroup);
        query.bindValue(":pairs", item.pairsPerTwoWeeks);
        query.bindValue(":lesson_type", lessonType);
        query.bindValue(":room_type", roomType);
        if (item.id > 0) query.bindValue(":id", item.id);
        bool ok = query.exec();
        const int id = item.id > 0 ? item.id : query.lastInsertId().toInt();
        ok = ok && query.exec(QString("DELETE FROM plan_groups WHERE plan_id = %1;").arg(id));
        for (int groupId : groupIds) {
            ok = ok && query.exec(QString("INSERT INTO plan_groups (plan_id, group_id) VALUES (%1, %2);").arg(id).arg(groupId));
        }
        if (!ok) {
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
        }
        return ok;
    }, outErrorMessage);
}

bool DatabaseManager::deletePlanItem(int id, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    if (query.exec(QString("DELETE FROM plan_items WHERE id = %1;").arg(id)) && query.numRowsAffected() > 0) return true;
    outErrorMessage = query.lastError().isValid() ? Lang::tr("Помилка бази даних: ") + query.lastError().text() : Lang::tr("Рядок плану не знайдено.");
    return false;
}

int DatabaseManager::countPlanItems(Entity entity, int id) {
    const QString condition = entity == Entity::Group ? QString("id IN (SELECT plan_id FROM plan_groups WHERE group_id = %1)")
                                                      : QString(scheduleColumnOf(entity)) + " = %1";
    QSqlQuery query(m_db);
    return query.exec("SELECT COUNT(*) FROM plan_items WHERE " + condition.arg(id)) && query.next() ? query.value(0).toInt() : -1;
}
