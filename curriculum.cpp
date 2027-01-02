#include "curriculum.h"
#include "language.h"
#include "namelookup.h"
#include "scheduleanalysis.h"
#include <QMap>
#include <algorithm>

namespace {
// Пара розкладу разом з усіма групами, які на ній присутні.
struct Lesson {
    ScheduleRecord record;
    bool pinned = false;
    QSet<int> groups;
    QMap<int, QList<int>> free;  // записи, ще не зараховані до плану, за групою
};

QList<Lesson> lessonsOf(const QList<ScheduleRecord> &records) {
    QMap<QList<int>, Lesson> lessons;
    for (const auto &r : records) {
        Lesson &lesson = lessons[{r.dayOfWeek, r.pairNumber, r.weekType, r.subgroup, r.subjectId, r.teacherId, r.classroomId}];
        lesson.record = r;
        lesson.groups.insert(r.groupId);
        lesson.free[r.groupId].append(r.id);
        lesson.pinned = lesson.pinned || r.pinned;
    }
    return lessons.values();
}

QSet<int> groupSet(const PlanItem &item) {
    return QSet<int>(item.groupIds.cbegin(), item.groupIds.cend());
}

QStringList splitGroups(const QString &text, const NameLookup::NameIndex &known) {
    if (known.find(text) > 0) return {text.trimmed()};
    QStringList names;
    for (const QString &part : text.split(text.contains(';') ? ';' : ',')) {
        const QString name = part.trimmed();
        if (!name.isEmpty() && !names.contains(name)) names << name;
    }
    return names;
}
}

int Curriculum::weekCycle(const QList<ScheduleRecord> &records) {
    return qMax(2, ScheduleAnalyzer::cycleLength(records));
}

Curriculum::Coverage Curriculum::cover(const QList<PlanItem> &plan, const QList<ScheduleRecord> &records, int cycle, bool pinnedFirst) {
    Coverage result;
    QList<Lesson> lessons = lessonsOf(records);
    if (cycle <= 0) cycle = weekCycle(records);

    // Рядок із довільною аудиторією обирає першим: рядкові з певною аудиторією чи її типом такі пари вже зараховано в перших проходах.
    QList<const PlanItem *> items;
    for (const auto &item : plan) items << &item;
    const auto strictness = [](const PlanItem *item) { return item->classroomId > 0 ? 2 : item->neededRoomType() != RoomType::None ? 1 : 0; };
    std::stable_sort(items.begin(), items.end(), [&](const PlanItem *a, const PlanItem *b) { return strictness(a) < strictness(b); });

    enum Pass { SameRoom, SameRoomType, SameGroups, WiderStream };
    const auto run = [&](Pass pass, bool onlyPinned, bool exactType) {
        for (const PlanItem *item : items) {
            const QSet<int> groups = groupSet(*item);
            int &placed = result.placed[item->id];
            while (placed < neededPerFourWeeks(*item)) {
                const int rest = neededPerFourWeeks(*item) - placed;
                Lesson *best = nullptr;
                int bestSize = 0;
                for (Lesson &lesson : lessons) {
                    const ScheduleRecord &r = lesson.record;
                    if (onlyPinned && !lesson.pinned) continue;
                    if (r.subjectId != item->subjectId || r.teacherId != item->teacherId || r.subgroup != item->subgroup) continue;
                    const LessonType type = r.shownType(), needed = item->shownType();
                    if (type != needed && (exactType || (type != LessonType::None && needed != LessonType::None))) continue;
                    if (pass == SameRoom && r.classroomId != item->classroomId) continue;
                    if (pass == SameRoomType && (item->neededRoomType() == RoomType::None || r.roomType != item->neededRoomType())) continue;
                    if (pass != WiderStream && lesson.groups != groups) continue;
                    const bool available = std::all_of(groups.cbegin(), groups.cend(), [&lesson](int id) { return lesson.free.contains(id); });
                    if (!available) continue;

                    // Найбільша з тих, що не перевищують потреби; інакше найменша.
                    const int size = lessonsPerFourWeeks(r.weekType, cycle);
                    const bool better = !best || (size <= rest ? bestSize > rest || size > bestSize : size < bestSize);
                    if (!better) continue;
                    best = &lesson;
                    bestSize = size;
                }
                if (!best) break;
                placed += bestSize;
                result.lessons[item->id] << best->record;
                for (int id : groups) {
                    for (int recordId : best->free.take(id)) result.recordIds.insert(recordId);
                }
            }
        }
    };
    for (const bool onlyPinned : {true, false}) {
        if (onlyPinned && !pinnedFirst) continue;
        for (const bool exactType : {true, false}) {
            for (const Pass pass : {SameRoom, SameRoomType, SameGroups, WiderStream}) run(pass, onlyPinned, exactType);
        }
    }
    return result;
}

GroupSubjects Curriculum::subjectsWithPlan(const GroupSubjects &marked, const QList<PlanItem> &plan) {
    GroupSubjects result = marked;
    for (const auto &item : plan) {
        for (int groupId : item.groupIds) result[groupId].insert(item.subjectId);
    }
    return result;
}

QSet<int> Curriculum::commonSubjects(const GroupSubjects &subjects, const QList<int> &groupIds) {
    QSet<int> common;
    bool first = true;
    for (int groupId : groupIds) {
        const QSet<int> own = subjects.value(groupId);
        if (own.isEmpty()) continue;
        common = first ? own : common & own;
        first = false;
    }
    return common;
}

GroupSubjects Curriculum::missingInPlan(const GroupSubjects &marked, const QList<PlanItem> &plan) {
    const GroupSubjects planned = subjectsWithPlan({}, plan);
    GroupSubjects result;
    for (auto it = marked.cbegin(); it != marked.cend(); ++it) {
        const QSet<int> missing = it.value() - planned.value(it.key());
        if (!missing.isEmpty()) result.insert(it.key(), missing);
    }
    return result;
}

QList<PlanItem> Curriculum::fromSchedule(const QList<PlanItem> &plan, const QList<ScheduleRecord> &records) {
    using Key = QPair<QList<int>, QList<int>>;
    const auto keyOf = [](int subject, int teacher, int subgroup, const QSet<int> &groups) {
        QList<int> ids = groups.values();
        std::sort(ids.begin(), ids.end());
        return Key({subject, teacher, subgroup}, ids);
    };
    QHash<Key, QList<LessonType>> known;
    for (const auto &item : plan) known[keyOf(item.subjectId, item.teacherId, item.subgroup, groupSet(item))] << item.shownType();

    // Лекції й лабораторні того самого предмета стають окремими рядками.
    using TypedKey = QPair<Key, LessonType>;
    const int cycle = weekCycle(records);
    QMap<TypedKey, PlanItem> items;
    QMap<TypedKey, int> sizes;
    for (const Lesson &lesson : lessonsOf(records)) {
        const ScheduleRecord &r = lesson.record;
        const LessonType type = r.shownType();
        const TypedKey key(keyOf(r.subjectId, r.teacherId, r.subgroup, lesson.groups), type);
        const auto planned = known.value(key.first);
        if (planned.contains(type) || planned.contains(LessonType::None) || (type == LessonType::None && !planned.isEmpty())) continue;

        const bool first = !items.contains(key);
        PlanItem &item = items[key];
        item.subjectId = r.subjectId;
        item.teacherId = r.teacherId;
        item.subgroup = r.subgroup;
        item.groupIds = key.first.second;
        item.lessonType = type;
        // Пари в різних аудиторіях означають, що певна аудиторія предметові не потрібна, хіба що певного типу.
        item.classroomId = first || item.classroomId == r.classroomId ? r.classroomId : 0;
        item.roomType = first || item.roomType == r.roomType ? r.roomType : RoomType::None;
        sizes[key] += lessonsPerFourWeeks(r.weekType, cycle);
        item.pairsPerTwoWeeks = qBound(1, (sizes[key] + 1) / 2, MaxPlanPairs);
    }
    return items.values();
}

QString Curriculum::pairsText(double pairsPerWeek) {
    return QString::number(pairsPerWeek, 'g', 4).replace('.', Lang::isEnglish() ? '.' : ',');
}

QStringList Curriculum::header() {
    auto &db = DatabaseManager::instance();
    QStringList titles = {Lang::tr("Групи"), Lang::tr("Підгрупа"), Lang::tr("Предмет"), Lang::tr("Викладач"), Lang::tr("Пар на тиждень"), Lang::tr("Аудиторія")};
    if (db.usesLessonTypes()) titles << Lang::tr("Тип заняття");
    if (db.usesRoomTypes()) titles << Lang::tr("Тип аудиторії");
    return titles;
}

QList<QStringList> Curriculum::toRows(const QList<PlanItem> &plan) {
    auto &db = DatabaseManager::instance();
    const bool lessonTypes = db.usesLessonTypes(), roomTypes = db.usesRoomTypes();
    QList<QStringList> rows = {header()};
    for (const auto &item : plan) {
        const bool commas = std::any_of(item.groupNames.cbegin(), item.groupNames.cend(), [](const QString &name) { return name.contains(','); });
        rows.append(QStringList{item.groupNames.join(commas ? "; " : ", "), item.subgroup > 0 ? QString::number(item.subgroup) : QString(),
                                item.subjectName, item.teacherName, QString::number(item.pairsPerTwoWeeks / 2.0).replace('.', ','), item.roomNumber});
        if (lessonTypes) rows.last() << typeName(item.shownType());
        if (roomTypes) rows.last() << typeName(item.neededRoomType());
    }
    return rows;
}

QList<Curriculum::FileRow> Curriculum::parse(const QList<QStringList> &rows) {
    auto &db = DatabaseManager::instance();
    QList<FileRow> result;
    bool first = true;
    int lessonTypeColumn = -1, roomTypeColumn = -1;
    for (int i = 0; i < rows.size(); ++i) {
        const QStringList &cells = rows[i];
        if (cells.isEmpty()) continue;
        const bool isHeader = first && NameLookup::isLabel(cells.value(0), "Групи");
        first = false;
        if (isHeader) {
            if (db.usesLessonTypes()) lessonTypeColumn = NameLookup::columnOf(cells, "Тип заняття", 6);
            if (db.usesRoomTypes()) roomTypeColumn = NameLookup::columnOf(cells, "Тип аудиторії", 6);
            continue;
        }

        FileRow row;
        row.sourceRow = i + 1;
        row.groups = cells.value(0).trimmed();
        row.subgroup = NameLookup::parseSubgroup(cells.value(1));
        row.subject = cells.value(2).trimmed();
        row.teacher = cells.value(3).trimmed();
        row.room = cells.value(5).trimmed();

        bool isNumber = false;
        const double pairs = cells.value(4).trimmed().replace(',', '.').toDouble(&isNumber) * 2;
        const bool validPairs = isNumber && pairs >= 1 && pairs <= MaxPlanPairs && pairs == qRound(pairs);
        row.pairsPerTwoWeeks = validPairs ? qRound(pairs) : 0;
        if (lessonTypeColumn >= 0) row.lessonType = NameLookup::parseType(cells.value(lessonTypeColumn), LessonTypes);
        if (roomTypeColumn >= 0) row.roomType = NameLookup::parseType(cells.value(roomTypeColumn), RoomTypes);

        if (row.groups.isEmpty() || row.subject.isEmpty() || row.teacher.isEmpty()) {
            row.error = Lang::tr("порожнє поле (групи, предмет або викладач)");
        } else if (row.subgroup < 0) {
            row.error = Lang::tr("невірна підгрупа «%1»").arg(cells.value(1));
        } else if (!validPairs) {
            row.error = Lang::tr("невірна кількість пар на тиждень «%1»: потрібне число від 0,5 до %2 з кроком 0,5").arg(cells.value(4)).arg(MaxPlanPairs / 2);
        } else if (lessonTypeColumn >= 0 && !row.lessonType) {
            row.error = NameLookup::unknownLessonType(cells.value(lessonTypeColumn));
        } else if (roomTypeColumn >= 0 && !row.roomType) {
            row.error = NameLookup::unknownRoomType(cells.value(roomTypeColumn));
        }
        result.append(row);
    }
    return result;
}

QStringList Curriculum::missingNames(const QList<FileRow> &rows) {
    NameLookup::References known;
    known.load();
    QStringList missing;
    const auto check = [&missing](const NameLookup::NameIndex &names, const QString &name, const QString &label) {
        const QString text = Lang::tr("%1 «%2»").arg(label, name);
        if (names.find(name) == 0 && !missing.contains(text, Qt::CaseInsensitive)) missing << text;
    };
    for (const auto &row : rows) {
        if (!row.error.isEmpty()) continue;
        for (const QString &name : splitGroups(row.groups, known.groups)) check(known.groups, name, Lang::tr("група"));
        check(known.subjects, row.subject, Lang::tr("предмет"));
        check(known.teachers, row.teacher, Lang::tr("викладач"));
        if (!row.room.isEmpty()) check(known.rooms, row.room, Lang::tr("аудиторія"));
    }
    return missing;
}

Curriculum::ImportReport Curriculum::import(const QList<FileRow> &rows) {
    auto &db = DatabaseManager::instance();
    ImportReport report;
    db.clearReadError();
    if (!db.beginTransaction()) {
        report.failure = Lang::tr("Не вдалося почати запис у базу даних.");
        return report;
    }
    const auto fail = [&](const QString &reason) {
        db.rollbackTransaction();
        report.saved = 0;
        report.failure = reason;
        return report;
    };

    NameLookup::References known;
    known.load();
    QString error;
    for (const auto &row : rows) {
        if (!row.error.isEmpty()) continue;
        bool created = false, ok = true;
        const auto ensure = [&](const NameLookup::NameIndex &names, const QString &name, auto save) {
            if (!ok || name.isEmpty() || names.find(name) > 0) return;
            ok = save(name);
            created = true;
        };
        for (const QString &name : splitGroups(row.groups, known.groups))
            ensure(known.groups, name, [&](const QString &n) { return db.saveGroup(0, n, 0, error); });
        ensure(known.subjects, row.subject, [&](const QString &n) { return db.saveSubject(0, n, "#4CAF50", error); });
        ensure(known.teachers, row.teacher, [&](const QString &n) { return db.saveTeacher(0, n, QString(), error); });
        ensure(known.rooms, row.room, [&](const QString &n) { return db.saveClassroom(0, n, 30, error); });
        if (!ok) return fail(Lang::tr("Рядок %1: %2").arg(row.sourceRow).arg(error));
        if (created) known.load();
    }

    const auto sameRow = [](const PlanItem &a, const PlanItem &b) {
        return a.subjectId == b.subjectId && a.teacherId == b.teacherId && a.classroomId == b.classroomId
               && a.subgroup == b.subgroup && groupSet(a) == groupSet(b);
    };
    // Тип порівнюємо, лише коли його вказує файл.
    const auto sameType = [](const PlanItem &old, const FileRow &row) {
        return (!row.lessonType || *row.lessonType == old.shownType())
               && (!row.roomType || old.classroomId > 0 || *row.roomType == old.neededRoomType());
    };
    const auto existing = db.getPlanItems();
    if (!db.readError().isEmpty()) return fail(Lang::tr("Не вдалося прочитати базу даних: ") + db.readError());

    QSet<int> updated;
    for (const auto &row : rows) {
        const QString place = Lang::tr("Рядок %1: ").arg(row.sourceRow);
        if (!row.error.isEmpty()) {
            report.errors << place + row.error;
            continue;
        }
        PlanItem item;
        for (const QString &name : splitGroups(row.groups, known.groups)) {
            const int id = known.groups.find(name);
            if (!item.groupIds.contains(id)) item.groupIds << id;
        }
        item.subjectId = known.subjects.find(row.subject);
        item.teacherId = known.teachers.find(row.teacher);
        item.classroomId = row.room.isEmpty() ? 0 : known.rooms.find(row.room);
        item.subgroup = row.subgroup;
        item.pairsPerTwoWeeks = row.pairsPerTwoWeeks;
        item.lessonType = row.lessonType.value_or(LessonType::None);
        item.roomType = row.roomType.value_or(RoomType::None);
        // Без типів рядки лекцій і лабораторних у файлі однакові, тому кожному рядкові плану дістається свій.
        const PlanItem *match = nullptr;
        for (const auto &old : existing) {
            if (!sameRow(old, item) || !sameType(old, row)) continue;
            if (!match || (updated.contains(match->id) && !updated.contains(old.id))) match = &old;
        }
        if (match) {
            item.id = match->id;
            item.lessonType = row.lessonType.value_or(match->lessonType);
            item.roomType = row.roomType.value_or(match->roomType);
            updated.insert(match->id);
        }
        if (db.savePlanItem(item, error)) {
            ++report.saved;
        } else if (db.transactionActive()) {
            report.errors << place + error;
        } else {
            return fail(error);
        }
    }
    if (!db.commitTransaction()) return fail(Lang::tr("Не вдалося зберегти зміни в базі даних."));
    return report;
}
