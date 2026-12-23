#include "databasemanager.h"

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
            outErrorMessage = "Помилка бази даних: " + query.lastError().text();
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
            outErrorMessage = text.contains("UNIQUE", Qt::CaseInsensitive) ? QString("Викладач уже замінює когось у цей час.")
                                                                         : "Помилка бази даних: " + text;
            abortAfterFailure(query.lastError());
            return false;
        }
        return true;
    }, outErrorMessage);
}

int DatabaseManager::countSubstitutions(int teacherId) {
    QSqlQuery query(m_db);
    return query.exec(QString("SELECT COUNT(*) FROM substitutions WHERE teacher_id = %1 OR substitute_id = %1;").arg(teacherId)) && query.next()
               ? query.value(0).toInt() : -1;
}
