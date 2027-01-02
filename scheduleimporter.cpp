#include "scheduleimporter.h"
#include "language.h"
#include "namelookup.h"
#include "schedulefilter.h"
#include <QSet>

using NameLookup::NameIndex;
using NameLookup::isLabel;
using NameLookup::normalize;
using NameLookup::parseNumber;
using NameLookup::parseSubgroup;

namespace {
int parseDay(const QString &text) {
    const QString key = normalize(text);
    bool ok = false;
    const int number = key.toInt(&ok);
    if (ok) return (number >= 1 && number <= MaxWeekDays) ? number : 0;

    const char *names[] = {"Понеділок", "Вівторок", "Середа", "Четвер", "П'ятниця", "Субота"};
    for (int i = 0; i < MaxWeekDays; ++i) {
        if (isLabel(text, names[i])) return i + 1;
    }
    return 0;
}

int parseWeek(const QString &text) {
    // Початку досить: «Постійно» чи «Every week» дописують і від руки.
    for (const QString &name : Lang::everywhere("Постійно (Кожного тижня)")) {
        if (normalize(text).startsWith(normalize(name.section(" (", 0, 0)))) return 0;
    }
    return parseNumber(text);
}
}

QStringList ScheduleImporter::header() {
    return QStringList{Lang::tr("Група"), Lang::tr("День"), Lang::tr("Пара"), Lang::tr("Тиждень"), Lang::tr("Предмет"), Lang::tr("Викладач"), Lang::tr("Аудиторія"), Lang::tr("Підгрупа"), Lang::tr("Закріплено")}
           + (DatabaseManager::instance().usesLessonTypes() ? QStringList{Lang::tr("Тип заняття")} : QStringList());
}

QList<QStringList> ScheduleImporter::toRows(const QList<ScheduleRecord> &records) {
    const bool typed = DatabaseManager::instance().usesLessonTypes();
    QList<QStringList> rows;
    rows.append(header());
    for (const auto &r : records) {
        rows.append(QStringList{r.groupName, scheduleDayNames().value(r.dayOfWeek - 1), QString::number(r.pairNumber),
                                weekTypeName(r.weekType), r.subjectName, r.teacherName, r.roomNumber,
                                r.subgroup > 0 ? QString::number(r.subgroup) : QString(), r.pinned ? Lang::tr("так") : QString()});
        if (typed) rows.last() << typeName(r.shownType());
    }
    return rows;
}

QList<ImportRow> ScheduleImporter::parse(const QList<QStringList> &rows) {
    QList<ImportRow> result;
    bool first = true;
    // У файлах попередніх версій підгруп немає, а у восьмому стовпці можуть бути власні нотатки.
    bool hasSubgroups = true;
    bool hasPins = false;  // так само у файлах версії 1.14.0 і старіших немає дев'ятого
    int typeColumn = -1;   // а у файлах до 1.21.0 - типу заняття; вимкнені типи не читаємо

    for (int i = 0; i < rows.size(); ++i) {
        const QStringList &cells = rows[i];
        if (cells.isEmpty()) continue;
        const bool isHeader = first && isLabel(cells.value(0), "Група");
        first = false;
        if (isHeader) {
            hasSubgroups = isLabel(cells.value(7), "Підгрупа");
            hasPins = isLabel(cells.value(8), "Закріплено");
            if (DatabaseManager::instance().usesLessonTypes()) typeColumn = NameLookup::columnOf(cells, "Тип заняття", 7);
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
        const QString pin = hasPins ? cells.value(8).trimmed() : QString();
        const auto type = NameLookup::parseType(cells.value(typeColumn), LessonTypes);

        if (row.groupName.isEmpty() || row.subjectName.isEmpty() || row.teacherName.isEmpty() || row.roomName.isEmpty()) {
            row.error = Lang::tr("порожнє поле (група, предмет, викладач або аудиторія)");
        } else if (day == 0) {
            row.error = Lang::tr("невірний день тижня «%1»").arg(cells.value(1));
        } else if (pair <= 0) {
            row.error = Lang::tr("невірний номер пари «%1»").arg(cells.value(2));
        } else if (week < 0) {
            row.error = Lang::tr("невірний тиждень «%1»").arg(cells.value(3));
        } else if (subgroup < 0) {
            row.error = Lang::tr("невірна підгрупа «%1»").arg(cells.value(7));
        } else if (!pin.isEmpty() && !isLabel(pin, "так") && !isLabel(pin, QT_TRANSLATE_NOOP("Lang", "ні"))) {
            row.error = Lang::tr("невірна позначка закріплення «%1»: потрібно «так» або порожньо").arg(cells.value(8));
        } else if (!type) {
            row.error = NameLookup::unknownLessonType(cells.value(typeColumn));
        }

        row.record.dayOfWeek = day;
        row.record.pairNumber = pair;
        row.record.weekType = week < 0 ? 0 : week;
        row.record.subgroup = subgroup < 0 ? 0 : subgroup;
        row.record.pinned = isLabel(pin, "так");
        row.record.lessonType = type.value_or(LessonType::None);
        result.append(row);
    }
    return result;
}

void ScheduleImporter::resolveReferences(QList<ImportRow> &rows) {
    auto &db = DatabaseManager::instance();

    NameLookup::References known;
    known.load();

    QSet<int> knownPairs;
    for (const auto &b : db.getBellSchedule()) knownPairs.insert(b.pairNumber);

    for (auto &row : rows) {
        row.missing.clear();
        if (!row.error.isEmpty()) continue;
        if (!knownPairs.contains(row.record.pairNumber)) {
            row.error = Lang::tr("пари %1 немає в розкладі дзвінків").arg(row.record.pairNumber);
            continue;
        }

        auto lookup = [&row](const NameIndex &names, const QString &name, const QString &label, int &target) {
            target = names.find(name);
            if (target == 0) row.missing << Lang::tr("%1 «%2»").arg(label, name);
        };

        lookup(known.groups, row.groupName, Lang::tr("група"), row.record.groupId);
        lookup(known.teachers, row.teacherName, Lang::tr("викладач"), row.record.teacherId);
        lookup(known.subjects, row.subjectName, Lang::tr("предмет"), row.record.subjectId);
        lookup(known.rooms, row.roomName, Lang::tr("аудиторія"), row.record.classroomId);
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
        fail(Lang::tr("Не вдалося прочитати довідники (") + db.readError() + Lang::tr("); зміни не збережено."));
        return report;
    }
    if (!db.beginTransaction()) {
        fail(Lang::tr("Не вдалося почати транзакцію в базі даних."));
        return report;
    }

    auto transactionLost = [&db, &fail](const QString &cause) {
        if (db.transactionActive()) return false;
        fail(Lang::tr("Збій запису в базу даних (%1); зміни не збережено.").arg(cause));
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
            report.errors << Lang::tr("Не вдалося створити %1 «%2»: %3").arg(label, name, error);
            lost = transactionLost(error);
        };
        QString error;
        for (const auto &row : rows) {
            if (!row.error.isEmpty()) continue;
            if (row.record.groupId == 0 && once("g:" + normalize(row.groupName)))
                note(db.saveGroup(0, row.groupName, 0, error), Lang::tr("групу"), row.groupName, error);
            if (!lost && row.record.teacherId == 0 && once("t:" + normalize(row.teacherName)))
                note(db.saveTeacher(0, row.teacherName, QString(), error), Lang::tr("викладача"), row.teacherName, error);
            if (!lost && row.record.subjectId == 0 && once("s:" + normalize(row.subjectName)))
                note(db.saveSubject(0, row.subjectName, "#4CAF50", error), Lang::tr("предмет"), row.subjectName, error);
            if (!lost && row.record.classroomId == 0 && once("c:" + normalize(row.roomName)))
                note(db.saveClassroom(0, row.roomName, 30, error), Lang::tr("аудиторію"), row.roomName, error);
            if (lost) return report;
        }
        resolveReferences(rows);
        if (!db.readError().isEmpty()) {
            db.rollbackTransaction();
            fail(Lang::tr("Не вдалося прочитати довідники (") + db.readError() + Lang::tr("); зміни не збережено."));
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
                fail(Lang::tr("Не вдалося очистити старий розклад групи; зміни не збережено."));
                return report;
            }
        }
    }

    for (const auto &row : rows) {
        ++report.total;

        if (!row.error.isEmpty()) {
            report.errors << Lang::tr("Рядок %1: %2").arg(row.sourceRow).arg(row.error);
            continue;
        }
        if (!row.missing.isEmpty()) {
            report.errors << Lang::tr("Рядок %1: не знайдено — %2").arg(row.sourceRow).arg(row.missing.join(", "));
            continue;
        }

        QString error;
        if (db.addScheduleRecord(row.record, error)) {
            ++report.imported;
        } else {
            report.errors << Lang::tr("Рядок %1: %2").arg(row.sourceRow).arg(error);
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
        fail(Lang::tr("Не вдалося зберегти зміни в базі даних."));
    }
    return report;
}
