#include "lessonactions.h"
#include "language.h"
#include "messages.h"
#include "scheduleanalysis.h"
#include <algorithm>

bool LessonActions::save(QWidget *parent, const QString &action, const ScheduleRecord &lesson, QList<ScheduleRecord> planned,
                         const QList<ScheduleRecord> &previous, const QList<int> &replacedIds) {
    auto &db = DatabaseManager::instance();
    QList<int> groupIds;
    for (const auto &r : planned) {
        if (!groupIds.contains(r.groupId)) groupIds << r.groupId;
    }

    QStringList joined;
    for (const auto &r : db.getLessonRecords(lesson)) {
        if (groupIds.contains(r.groupId) || replacedIds.contains(r.id)) continue;
        joined << r.groupName;
        planned << r;
    }
    QStringList groupNames;
    for (const auto &r : planned) groupNames << r.groupName;
    groupNames.removeDuplicates();
    sortNames(groupNames);
    planned.first().groupNames = groupNames;
    if (!db.readError().isEmpty()) {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return false;
    }
    if (!joined.isEmpty()
        && Messages::question(parent, Lang::tr("Потокова пара"), Lang::tr("Така сама пара в цей час уже є в розкладі: ") + joined.join(", ")
                                                           + Lang::tr(". Об'єднати групи в потік?")) != QMessageBox::Yes) {
        return false;
    }

    // Про зауваження, які ця пара вже мала, удруге не питаємо: про ту саму аудиторію ніколи, про час, якщо він той самий.
    const auto accepted = ScheduleAnalyzer::findRemarks(previous);
    const bool sameTime = !previous.isEmpty() && previous.first().dayOfWeek == lesson.dayOfWeek
                          && previous.first().pairNumber == lesson.pairNumber;
    QStringList remarks;
    for (const auto &remark : ScheduleAnalyzer::findRemarks(planned)) {
        const bool known = std::any_of(accepted.cbegin(), accepted.cend(), [&remark, sameTime](const ScheduleAnalyzer::Conflict &old) {
            return old.description == remark.description && (sameTime || old.type != Lang::tr("Побажання"));
        });
        if (!known) remarks << remark.description;
    }
    // Одна пара 3-го чи 4-го тижня змінює цикл усього розкладу, і без попередження цього не видно.
    const auto unusual = [](const ScheduleRecord &r) { return r.weekType > 2; };
    if (std::any_of(planned.cbegin(), planned.cend(), unusual) || std::any_of(previous.cbegin(), previous.cend(), unusual)) {
        const auto all = db.getAllScheduleRecords();
        auto changed = all;
        changed.removeIf([&replacedIds](const ScheduleRecord &r) { return replacedIds.contains(r.id); });
        const QString cycle = ScheduleAnalyzer::cycleChange(all, changed + planned);
        if (!db.readError().isEmpty()) {
            Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
            return false;
        }
        if (!cycle.isEmpty()) remarks << cycle;
    }
    if (!remarks.isEmpty()
        && Messages::choose(parent, Lang::tr("Зауваження"), remarks.join(kNewLine) + kNewLine + kNewLine + Lang::tr("Зберегти пару попри це?"),
                            {Lang::tr("Зберегти")}) != 0) {
        return false;
    }

    QString error;
    bool saved = false;
    {
        const UndoStep step(action + ": " + lessonSummary(planned.first()));
        saved = db.saveLesson(lesson, groupIds, replacedIds, error);
    }
    if (!saved) Messages::critical(parent, Lang::tr("Пару не збережено"), error);
    return saved;
}

bool LessonActions::move(QWidget *parent, int recordId, int day, int pair) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleRecord found;
    const auto previous = db.getScheduleRecord(recordId, found) ? db.getLessonRecords(found) : QList<ScheduleRecord>();
    if (!db.readError().isEmpty()) {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return false;
    }
    if (previous.isEmpty()) {
        Messages::information(parent, Lang::tr("Перенесення"), Lang::tr("Цієї пари вже немає в розкладі."));
        return false;
    }

    const WishLevel wish = db.getTeacherWishes(found.teacherId).at(day, pair);
    QList<ScheduleRecord> planned = previous;
    QList<int> ids;
    for (auto &r : planned) {
        ids << r.id;
        r.dayOfWeek = day;
        r.pairNumber = pair;
        r.wish = wish;
    }
    return save(parent, Lang::tr("перенесення пари"), planned.first(), planned, previous, ids);
}
