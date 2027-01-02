#include "report.h"
#include "language.h"
#include "exportstyle.h"
#include "schedulefilter.h"
#include "schedulehtml.h"
#include "tablefile.h"
#include <algorithm>

namespace {
const QString kDateFormat = "dd.MM.yyyy";

QString escape(const QString &text) {
    return text.toHtmlEscaped().replace(kNewLine, "<br>");
}

QString pairText(int pair, const QList<BellItem> &bells) {
    const auto bell = std::find_if(bells.cbegin(), bells.cend(), [pair](const BellItem &b) { return b.pairNumber == pair; });
    return QString::number(pair) + (bell == bells.cend() ? QString() : QString(" (%1 - %2)").arg(bell->startTime, bell->endTime));
}
}

// Колір тексту задано явно, як і в розкладі: інакше темна тема робить текст на папері майже білим.
QString Report::html() const {
    // Не h2: його розмір QTextDocument рахує від шрифту програми, а не з font-size.
    const QString paragraph = "<p align='center' style='color: " + QString(ExportStyle::Ink) + "; font-size: %1pt; margin-top: 0px; margin-bottom: 8px;'>%2</p>";
    QString html = paragraph.arg(fontSize * 3 / 2).arg("<b>" + escape(title) + "</b>");
    if (!subtitle.isEmpty()) html += paragraph.arg(fontSize).arg(escape(subtitle));

    // Рядок у thead повторюється на кожній сторінці.
    html += QString("<table style='color: %2; font-size: %1pt; border-collapse: collapse; border-color: %3; border-style: solid; margin-top: 8px;' border='1' cellspacing='0' cellpadding='4' width='100%'><thead><tr>").arg(fontSize).arg(ExportStyle::Ink, ExportStyle::Line);
    for (const QString &header : headers) html += "<th bgcolor='" + QString(ExportStyle::HeaderFill) + "'>" + escape(header) + "</th>";
    html += "</tr></thead><tbody>";
    for (const auto &row : rows) {
        html += "<tr>";
        for (int column = 0; column < row.size(); ++column) {
            html += (centered.contains(column) ? "<td align='center'>" : "<td>") + escape(row[column]) + "</td>";
        }
        html += "</tr>";
    }
    html += "</tbody></table>";
    if (!note.isEmpty()) html += QString("<p style='color: %2; font-size: %1pt;'>%3</p>").arg(fontSize).arg(ExportStyle::Muted, escape(note));
    return html;
}

bool Report::save(const QString &path, QString &error) const {
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        if (ScheduleHtml::savePdf({html()}, path, minScale(), 1)) return true;
        error = Lang::tr("не вдалося створити PDF-файл.");
        return false;
    }
    return TableFile::writeSheets(path, {{TableFile::safeFileName(title).left(31), QList<QStringList>{headers} + rows, decimals}}, error);
}

Report SubstitutionReport::forDay(const StudyCalendar &calendar, const QList<BellItem> &bells, const QDate &date) {
    Report report;
    report.subtitle = dateDayName(date) + ", " + weekTypeName(calendar.week(date));
    report.centered = {0, 3};
    report.fontSize = 14;  // аркуш читають із дошки

    struct Row {
        int pair = 0;
        QStringList cells;
        QString change;
    };
    QList<Row> rows;
    const auto add = [&](const ScheduleRecord &r, const QString &room, const QString &substitute, const QString &change) {
        rows.append({r.pairNumber, {pairText(r.pairNumber, bells), lessonGroupsLabel(r), typedSubject(r), room, r.teacherName, substitute}, change});
    };
    for (const auto &lesson : calendar.lessonsOn(date)) {
        if (lesson.substituteId <= 0 && !lesson.isChanged()) continue;
        QStringList change;
        if (lesson.isMoved()) change << Lang::tr("перенесено з ") + (lesson.plannedDate() == date ? QString() : lesson.plannedDate().toString(kDateFormat) + ", ")
                                            + (lesson.plannedDate() == date ? Lang::tr("%1 пари") : Lang::tr("%1 пара", "у реченні")).arg(lesson.plannedPair());
        if (lesson.hasOtherRoom()) change << Lang::tr("замість ауд. ") + lesson.plannedRoom;
        add(lesson.record, lesson.record.roomNumber, lesson.substituteName, change.join(", "));
    }
    // Пари, які студенти чекали б за розкладом саме тут.
    if (calendar.closedReason(date).isEmpty()) {
        for (const auto &change : calendar.changes()) {
            if (change.date != date || (!change.isCancelled() && !change.isMoved())) continue;
            for (const auto &lesson : calendar.scheduledLessons(change)) add(lesson.record, lesson.plannedRoom, QString(), changeText(change, lesson.plannedRoom));
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.pair < b.pair; });

    const bool changed = std::any_of(rows.cbegin(), rows.cend(), [](const Row &row) { return !row.change.isEmpty(); });
    report.title = report.fileName = (changed ? Lang::tr("Зміни в розкладі на ") : Lang::tr("Заміни на ")) + date.toString(kDateFormat);
    report.headers = QStringList{Lang::tr("Пара"), Lang::tr("Групи"), Lang::tr("Предмет"), Lang::tr("Аудиторія"), Lang::tr("За розкладом"), Lang::tr("Замінює")};
    if (changed) report.headers << Lang::tr("Зміна");
    for (const auto &row : rows) report.rows << (changed ? row.cells + QStringList{row.change} : row.cells);
    return report;
}

Report SubstitutionReport::forList(const StudyCalendar &calendar, const QList<BellItem> &bells, const QList<Substitution> &list) {
    Report report;
    report.title = report.fileName = Lang::tr("Заміни викладачів");
    report.headers = QStringList{Lang::tr("Дата"), Lang::tr("Пара"), Lang::tr("Групи"), Lang::tr("Предмет"), Lang::tr("Аудиторія"), Lang::tr("За розкладом"), Lang::tr("Замінює")};
    report.centered = {0, 1, 4};
    if (list.isEmpty()) return report;

    const auto [first, last] = std::minmax_element(list.cbegin(), list.cend(), [](const Substitution &a, const Substitution &b) { return a.date < b.date; });
    report.subtitle = first->date == last->date ? first->date.toString(kDateFormat)
                                                : first->date.toString(kDateFormat) + " - " + last->date.toString(kDateFormat);

    const bool remarks = std::any_of(list.cbegin(), list.cend(), [&calendar](const Substitution &s) { return !calendar.problem(s).isEmpty(); });
    if (remarks) report.headers << Lang::tr("Зауваження");
    for (const auto &s : list) {
        const auto lessons = calendar.lessonsOf(s);
        const ScheduleRecord r = lessons.isEmpty() ? ScheduleRecord() : lessons.first().record;
        QStringList row = {QString("%1, %2").arg(s.date.toString(kDateFormat), Lang::dayInSentence(dateDayName(s.date))), pairText(s.pairNumber, bells),
                           lessons.isEmpty() ? QString() : lessonGroupsLabel(r), typedSubject(r), r.roomNumber, s.teacherName, s.substituteName};
        if (remarks) row << calendar.problem(s);
        report.rows << row;
    }
    return report;
}

Report SubstitutionReport::forChanges(const StudyCalendar &calendar, const QList<BellItem> &bells, const QList<LessonChange> &list) {
    Report report;
    report.title = report.fileName = Lang::tr("Разові зміни пар");
    report.headers = QStringList{Lang::tr("За розкладом"), Lang::tr("Пара"), Lang::tr("Групи"), Lang::tr("Предмет"), Lang::tr("Викладач"), Lang::tr("Зміна")};
    report.centered = {0, 1};
    if (list.isEmpty()) return report;

    const auto [first, last] = std::minmax_element(list.cbegin(), list.cend(), [](const LessonChange &a, const LessonChange &b) { return a.date < b.date; });
    report.subtitle = first->date == last->date ? first->date.toString(kDateFormat)
                                                : first->date.toString(kDateFormat) + " - " + last->date.toString(kDateFormat);
    const bool remarks = std::any_of(list.cbegin(), list.cend(), [&calendar](const LessonChange &c) { return !calendar.problem(c).isEmpty(); });
    if (remarks) report.headers << Lang::tr("Зауваження");
    for (const auto &c : list) {
        const auto lessons = calendar.scheduledLessons(c);
        const DatedLesson lesson = lessons.isEmpty() ? DatedLesson() : lessons.first();
        QStringList row = {QString("%1, %2").arg(c.date.toString(kDateFormat), Lang::dayInSentence(dateDayName(c.date))), pairText(c.pairNumber, bells),
                           lessonGroupsLabel(lesson.record), typedSubject(lesson.record), c.teacherName, changeText(c, lesson.plannedRoom)};
        if (remarks) row << calendar.problem(c);
        report.rows << row;
    }
    return report;
}

QDate SubstitutionReport::suggestedDay(const StudyCalendar &calendar, const QDate &today) {
    QDate nearest;
    for (const auto &s : calendar.substitutions()) {
        if (s.date > today && (!nearest.isValid() || s.date < nearest) && !calendar.lessonsOf(s).isEmpty()) nearest = s.date;
    }
    for (const auto &c : calendar.changes()) {
        if (calendar.scheduledLessons(c).isEmpty()) continue;
        for (const QDate &date : {c.date, c.newDate}) {
            if (date > today && (!nearest.isValid() || date < nearest) && calendar.closedReason(date).isEmpty()) nearest = date;
        }
    }
    return nearest.isValid() ? nearest : today.addDays(1);
}
