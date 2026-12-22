#include "scheduleimporter.h"
#include "schedulefilter.h"
#include <QHash>
#include <QSet>

namespace {
QString normalize(const QString &text) {
    QString t = text.trimmed();
    t.replace(QChar(0x2019), QChar(0x27));
    t.replace(QChar(0x02BC), QChar(0x27));
    return t.toLower();
}

int parseDay(const QString &text) {
    const QString key = normalize(text);
    bool ok = false;
    const int number = key.toInt(&ok);
    if (ok) return (number >= 1 && number <= 5) ? number : 0;

    const auto &names = scheduleDayNames();
    for (int i = 0; i < names.size(); ++i) {
        if (normalize(names[i]) == key) return i + 1;
    }
    return 0;
}

// Номер на початку тексту («2-й тиждень», «1 підгрупа»), від 0 до 4. Порожній текст означає 0, хибний -1.
int parseNumber(const QString &text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) return 0;

    int digits = 0;
    while (digits < t.size() && t.at(digits).isDigit()) ++digits;
    // «1,3» чи «1-4» означає кілька тижнів, а запис зберігає лише один.
    for (const QChar ch : t.mid(digits)) {
        if (ch.isDigit()) return -1;
    }
    bool ok = false;
    const int number = t.left(digits).toInt(&ok);
    return ok && number <= 4 ? number : -1;
}

int parseWeek(const QString &text) {
    return normalize(text).startsWith("постійно") ? 0 : parseNumber(text);
}

int parseSubgroup(const QString &text) {
    static_assert(MaxSubgroup == 4, "parseNumber приймає номери до 4");
    return normalize(text) == normalize(subgroupName(0)) ? 0 : parseNumber(text);
}

// База розрізняє регістр назв, тому точний збіг має перевагу над нормалізованим.
struct NameIndex {
    QHash<QString, int> exact;
    QHash<QString, int> normalized;

    void add(const QString &name, int id) {
        exact.insert(name, id);
        normalized.insert(normalize(name), id);
    }
    int find(const QString &name) const {
        const int id = exact.value(name, 0);
        return id > 0 ? id : normalized.value(normalize(name), 0);
    }
};
}

QStringList ScheduleImporter::header() {
    return {"Група", "День", "Пара", "Тиждень", "Предмет", "Викладач", "Аудиторія", "Підгрупа"};
}

QList<QStringList> ScheduleImporter::toRows(const QList<ScheduleRecord> &records) {
    QList<QStringList> rows;
    rows.append(header());
    for (const auto &r : records) {
        rows.append(QStringList{r.groupName, scheduleDayNames().value(r.dayOfWeek - 1), QString::number(r.pairNumber),
                                weekTypeName(r.weekType), r.subjectName, r.teacherName, r.roomNumber,
                                r.subgroup > 0 ? QString::number(r.subgroup) : QString()});
    }
    return rows;
}

QList<ImportRow> ScheduleImporter::parse(const QList<QStringList> &rows) {
    QList<ImportRow> result;
    bool first = true;
    // У файлах попередніх версій підгруп немає, а у восьмому стовпці можуть бути власні нотатки.
    bool hasSubgroups = true;

    for (int i = 0; i < rows.size(); ++i) {
        const QStringList &cells = rows[i];
        if (cells.isEmpty()) continue;
        const bool isHeader = first && normalize(cells.value(0)) == normalize(header().first());
        first = false;
        if (isHeader) {
            hasSubgroups = normalize(cells.value(7)) == normalize(header().last());
            continue;
        }

        ImportRow row;
        row.sourceRow = i + 1;
        row.groupName = cells.value(0).trimmed();
        row.subjectName = cells.value(4).trimmed();
        row.teacherName = cells.value(5).trimmed();
        row.roomName = cells.value(6).trimmed();

        const int day = parseDay(cells.value(1));
        const int pair = cells.value(2).trimmed().toInt();
        const int week = parseWeek(cells.value(3));
        const int subgroup = hasSubgroups ? parseSubgroup(cells.value(7)) : 0;

        if (row.groupName.isEmpty() || row.subjectName.isEmpty() || row.teacherName.isEmpty() || row.roomName.isEmpty()) {
            row.error = "порожнє поле (група, предмет, викладач або аудиторія)";
        } else if (day == 0) {
            row.error = QString("невірний день тижня «%1»").arg(cells.value(1));
        } else if (pair <= 0) {
            row.error = QString("невірний номер пари «%1»").arg(cells.value(2));
        } else if (week < 0) {
            row.error = QString("невірний тиждень «%1»").arg(cells.value(3));
        } else if (subgroup < 0) {
            row.error = QString("невірна підгрупа «%1»").arg(cells.value(7));
        }

        row.record.dayOfWeek = day;
        row.record.pairNumber = pair;
        row.record.weekType = week < 0 ? 0 : week;
        row.record.subgroup = subgroup < 0 ? 0 : subgroup;
        result.append(row);
    }
    return result;
}

void ScheduleImporter::resolveReferences(QList<ImportRow> &rows) {
    auto &db = DatabaseManager::instance();

    NameIndex groups, teachers, subjects, rooms;
    for (const auto &g : db.getGroups()) groups.add(g.name, g.id);
    for (const auto &t : db.getTeachers()) teachers.add(t.name, t.id);
    for (const auto &s : db.getSubjects()) subjects.add(s.name, s.id);
    for (const auto &r : db.getClassrooms()) rooms.add(r.roomNumber, r.id);

    QSet<int> knownPairs;
    for (const auto &b : db.getBellSchedule()) knownPairs.insert(b.pairNumber);

    for (auto &row : rows) {
        row.missing.clear();
        if (!row.error.isEmpty()) continue;
        if (!knownPairs.contains(row.record.pairNumber)) {
            row.error = QString("пари %1 немає в розкладі дзвінків").arg(row.record.pairNumber);
            continue;
        }

        auto lookup = [&row](const NameIndex &names, const QString &name, const QString &label, int &target) {
            target = names.find(name);
            if (target == 0) row.missing << QString("%1 «%2»").arg(label, name);
        };

        lookup(groups, row.groupName, "група", row.record.groupId);
        lookup(teachers, row.teacherName, "викладач", row.record.teacherId);
        lookup(subjects, row.subjectName, "предмет", row.record.subjectId);
        lookup(rooms, row.roomName, "аудиторія", row.record.classroomId);
    }
}

ImportReport ScheduleImporter::run(QList<ImportRow> &rows, const ImportOptions &options) {
    auto &db = DatabaseManager::instance();
    ImportReport report;

    // Причину збою ставимо першою: вікно показує лише початок списку помилок.
    auto fail = [&report, &rows](const QString &failure) {
        report.total = rows.size();
        report.imported = 0;
        report.cancelled = true;
        report.failure = failure;
        report.errors.prepend(failure);
    };

    // Без довідників наявні групи здавалися б відсутніми, тому після збою читання не імпортуємо.
    db.clearReadError();
    resolveReferences(rows);
    if (!db.readError().isEmpty()) {
        fail("Не вдалося прочитати довідники (" + db.readError() + "); зміни не збережено.");
        return report;
    }
    if (!db.beginTransaction()) {
        fail("Не вдалося почати транзакцію в базі даних.");
        return report;
    }

    auto transactionLost = [&db, &fail](const QString &cause) {
        if (db.transactionActive()) return false;
        fail(QString("Збій запису в базу даних (%1); зміни не збережено.").arg(cause));
        return true;
    };

    QSet<QString> created;
    if (options.createMissing) {
        auto once = [&created](const QString &key) {
            if (created.contains(key)) return false;
            created.insert(key);
            return true;
        };

        bool lost = false;
        auto note = [&report, &lost, &transactionLost](bool ok, const QString &label, const QString &name, const QString &error) {
            if (ok) return;
            report.errors << QString("Не вдалося створити %1 «%2»: %3").arg(label, name, error);
            lost = transactionLost(error);
        };
        QString error;
        for (const auto &row : rows) {
            if (!row.error.isEmpty()) continue;
            if (row.record.groupId == 0 && once("g:" + normalize(row.groupName)))
                note(db.saveGroup(0, row.groupName, 0, error), "групу", row.groupName, error);
            if (!lost && row.record.teacherId == 0 && once("t:" + normalize(row.teacherName)))
                note(db.saveTeacher(0, row.teacherName, QString(), error), "викладача", row.teacherName, error);
            if (!lost && row.record.subjectId == 0 && once("s:" + normalize(row.subjectName)))
                note(db.saveSubject(0, row.subjectName, "#4CAF50", error), "предмет", row.subjectName, error);
            if (!lost && row.record.classroomId == 0 && once("c:" + normalize(row.roomName)))
                note(db.saveClassroom(0, row.roomName, 30, error), "аудиторію", row.roomName, error);
            if (lost) return report;
        }
        resolveReferences(rows);
        if (!db.readError().isEmpty()) {
            db.rollbackTransaction();
            fail("Не вдалося прочитати довідники (" + db.readError() + "); зміни не збережено.");
            return report;
        }
    }

    if (options.replaceGroups) {
        QSet<int> groupIds;
        for (const auto &row : rows) {
            if (row.error.isEmpty() && row.missing.isEmpty()) groupIds.insert(row.record.groupId);
        }
        for (int id : groupIds) {
            if (!db.deleteScheduleForGroup(id)) {
                db.rollbackTransaction();
                fail("Не вдалося очистити старий розклад групи; зміни не збережено.");
                return report;
            }
        }
    }

    for (const auto &row : rows) {
        ++report.total;

        if (!row.error.isEmpty()) {
            report.errors << QString("Рядок %1: %2").arg(row.sourceRow).arg(row.error);
            continue;
        }
        if (!row.missing.isEmpty()) {
            report.errors << QString("Рядок %1: не знайдено — %2").arg(row.sourceRow).arg(row.missing.join(", "));
            continue;
        }

        QString error;
        if (db.addScheduleRecord(row.record, error)) {
            ++report.imported;
        } else {
            report.errors << QString("Рядок %1: %2").arg(row.sourceRow).arg(error);
            if (transactionLost(error)) return report;
        }
    }

    // Довідники, створені лише для рядків, які не вдалося додати, не залишаємо.
    if (!created.isEmpty()) {
        QSet<int> groups, teachers, subjects, rooms;
        for (const auto &row : rows) {
            if (row.record.groupId > 0 && created.contains("g:" + normalize(row.groupName))) groups.insert(row.record.groupId);
            if (row.record.teacherId > 0 && created.contains("t:" + normalize(row.teacherName))) teachers.insert(row.record.teacherId);
            if (row.record.subjectId > 0 && created.contains("s:" + normalize(row.subjectName))) subjects.insert(row.record.subjectId);
            if (row.record.classroomId > 0 && created.contains("c:" + normalize(row.roomName))) rooms.insert(row.record.classroomId);
        }
        auto removeUnused = [&db](Entity entity, const QSet<int> &ids) {
            QString error;
            for (int id : ids) {
                if (db.countLessons(entity, id) == 0) db.deleteEntity(entity, id, error);
            }
        };
        removeUnused(Entity::Group, groups);
        removeUnused(Entity::Teacher, teachers);
        removeUnused(Entity::Subject, subjects);
        removeUnused(Entity::Classroom, rooms);
    }

    // Заміна виконується повністю або не виконується зовсім, інакше старі пари зникли б без нових.
    if (options.replaceGroups && report.imported < report.total) {
        db.rollbackTransaction();
        report.imported = 0;
        report.cancelled = true;
        return report;
    }

    if (!db.commitTransaction()) {
        db.rollbackTransaction();
        fail("Не вдалося зберегти зміни в базі даних.");
    }
    return report;
}
