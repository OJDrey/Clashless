#include "databasemanager.h"
#include "language.h"

QList<Substitution> DatabaseManager::getSubstitutions() {
    QList<Substitution> list;
    QSqlQuery query("SELECT s.lesson_date, s.pair_number, s.teacher_id, s.substitute_id, t.full_name, r.full_name FROM substitutions s "
                    "JOIN teachers t ON s.teacher_id = t.id JOIN teachers r ON s.substitute_id = r.id "
                    "ORDER BY s.lesson_date, s.pair_number, t.full_name;", m_db);
    while (query.next()) {
        list.append({QDate::fromString(query.value(0).toString(), Qt::ISODate), query.value(1).toInt(), query.value(2).toInt(),
                     query.value(3).toInt(), query.value(4).toString(), query.value(5).toString()});
    }
    checkRead(query);
    return list;
}

bool DatabaseManager::changeSubstitutions(const QList<Substitution> &saved, const QList<Substitution> &removed, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        // Спершу прибираємо всі старі: інакше обмін викладачами між парами зачепився б за унікальність.
        query.prepare("DELETE FROM substitutions WHERE lesson_date = :date AND pair_number = :pair AND teacher_id = :teacher;");
        for (const auto &s : removed + saved) {
            query.bindValue(":date", s.date.toString(Qt::ISODate));
            query.bindValue(":pair", s.pairNumber);
            query.bindValue(":teacher", s.teacherId);
            if (query.exec()) continue;
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
            return false;
        }

        query.prepare("INSERT INTO substitutions (lesson_date, pair_number, teacher_id, substitute_id) VALUES (:date, :pair, :teacher, :substitute);");
        for (const auto &s : saved) {
            query.bindValue(":date", s.date.toString(Qt::ISODate));
            query.bindValue(":pair", s.pairNumber);
            query.bindValue(":teacher", s.teacherId);
            query.bindValue(":substitute", s.substituteId);
            if (query.exec()) continue;
            const QString text = query.lastError().text();
            outErrorMessage = text.contains("UNIQUE", Qt::CaseInsensitive) ? Lang::tr("Викладач уже замінює когось у цей час.")
                                                                         : Lang::tr("Помилка бази даних: ") + text;
            abortAfterFailure(query.lastError());
            return false;
        }
        return true;
    }, outErrorMessage);
}

QList<LessonChange> DatabaseManager::getLessonChanges() {
    QList<LessonChange> list;
    QSqlQuery query("SELECT x.lesson_date, x.pair_number, x.teacher_id, x.new_date, x.new_pair, x.classroom_id, t.full_name, c.room_number, c.capacity "
                    "FROM lesson_changes x JOIN teachers t ON x.teacher_id = t.id LEFT JOIN classrooms c ON x.classroom_id = c.id "
                    "ORDER BY x.lesson_date, x.pair_number, t.full_name;", m_db);
    while (query.next()) {
        list.append({QDate::fromString(query.value(0).toString(), Qt::ISODate), query.value(1).toInt(), query.value(2).toInt(),
                     QDate::fromString(query.value(3).toString(), Qt::ISODate), query.value(4).toInt(), query.value(5).toInt(),
                     query.value(6).toString(), query.value(7).toString(), query.value(8).toInt()});
    }
    checkRead(query);
    return list;
}

bool DatabaseManager::saveLessonChanges(const QList<LessonChange> &saved, const QList<LessonChange> &removed, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        const auto run = [&] {
            if (query.exec()) return true;
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
            return false;
        };
        const auto bindLesson = [&query](const LessonChange &c) {
            query.bindValue(":date", c.date.toString(Qt::ISODate));
            query.bindValue(":pair", c.pairNumber);
            query.bindValue(":teacher", c.teacherId);
        };
        query.prepare("DELETE FROM lesson_changes WHERE lesson_date = :date AND pair_number = :pair AND teacher_id = :teacher;");
        for (const auto &c : removed + saved) {
            bindLesson(c);
            if (!run()) return false;
        }

        query.prepare("INSERT INTO lesson_changes (lesson_date, pair_number, teacher_id, new_date, new_pair, classroom_id) "
                      "VALUES (:date, :pair, :teacher, :new_date, :new_pair, :room);");
        for (const auto &c : saved) {
            bindLesson(c);
            query.bindValue(":new_date", c.isCancelled() ? QVariant() : c.newDate.toString(Qt::ISODate));
            query.bindValue(":new_pair", c.isCancelled() ? QVariant() : c.newPair);
            query.bindValue(":room", c.classroomId > 0 ? QVariant(c.classroomId) : QVariant());
            if (!run()) return false;
        }
        return true;
    }, outErrorMessage);
}

int DatabaseManager::countLessonChanges(Entity entity, int id) {
    if (entity != Entity::Teacher && entity != Entity::Classroom) return 0;
    QSqlQuery query(m_db);
    return query.exec(QString("SELECT COUNT(*) FROM lesson_changes WHERE %1 = %2;").arg(entity == Entity::Teacher ? "teacher_id" : "classroom_id").arg(id)) && query.next()
               ? query.value(0).toInt() : -1;
}

int DatabaseManager::countSubstitutions(int teacherId) {
    QSqlQuery query(m_db);
    return query.exec(QString("SELECT COUNT(*) FROM substitutions WHERE teacher_id = %1 OR substitute_id = %1;").arg(teacherId)) && query.next()
               ? query.value(0).toInt() : -1;
}
