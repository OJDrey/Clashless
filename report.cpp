#include "report.h"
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

// Чорний колір задано явно, як і в розкладі: інакше темна тема робить текст на папері майже білим.
QString Report::html() const {
    // Не h2: його розмір QTextDocument рахує від шрифту програми, а не з font-size.
    const QString paragraph = "<p align='center' style='color: #000000; font-size: %1pt; margin-top: 0px; margin-bottom: 8px;'>%2</p>";
    QString html = paragraph.arg(fontSize * 3 / 2).arg("<b>" + escape(title) + "</b>");
    if (!subtitle.isEmpty()) html += paragraph.arg(fontSize).arg(escape(subtitle));

    // Рядок у thead повторюється на кожній сторінці.
    html += QString("<table style='color: #000000; font-size: %1pt; border-collapse: collapse; margin-top: 8px;' border='1' cellspacing='0' cellpadding='4' width='100%'><thead><tr>").arg(fontSize);
    for (const QString &header : headers) html += "<th bgcolor='#E0E0E0'>" + escape(header) + "</th>";
    html += "</tr></thead><tbody>";
    for (const auto &row : rows) {
        html += "<tr>";
        for (int column = 0; column < row.size(); ++column) {
            html += (centered.contains(column) ? "<td align='center'>" : "<td>") + escape(row[column]) + "</td>";
        }
        html += "</tr>";
    }
    html += "</tbody></table>";
    if (!note.isEmpty()) html += QString("<p style='color: #000000; font-size: %1pt;'>%2</p>").arg(fontSize).arg(escape(note));
    return html;
}

bool Report::save(const QString &path, QString &error) const {
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        if (ScheduleHtml::savePdf({html()}, path, minScale())) return true;
        error = "не вдалося створити PDF-файл.";
        return false;
    }
    return TableFile::writeSheets(path, {{TableFile::safeFileName(title).left(31), QList<QStringList>{headers} + rows, decimals}}, error);
}

Report SubstitutionReport::forDay(const StudyCalendar &calendar, const QList<BellItem> &bells, const QDate &date) {
    Report report;
    report.title = "Заміни на " + date.toString(kDateFormat);
    report.subtitle = dateDayName(date) + ", " + weekTypeName(calendar.week(date));
    report.headers = QStringList{"Пара", "Групи", "Предмет", "Аудиторія", "За розкладом", "Замінює"};
    report.centered = {0, 3};
    report.fileName = report.title;
    report.fontSize = 14;  // аркуш читають із дошки
    for (const auto &lesson : calendar.lessonsOn(date)) {
        if (lesson.substituteId <= 0) continue;
        const auto &r = lesson.record;
        report.rows << QStringList{pairText(r.pairNumber, bells), groupLabel(lessonGroups(r), r.subgroup), r.subjectName, r.roomNumber, r.teacherName, lesson.substituteName};
    }
    return report;
}

Report SubstitutionReport::forList(const StudyCalendar &calendar, const QList<BellItem> &bells, const QList<Substitution> &list) {
    Report report;
    report.title = report.fileName = "Заміни викладачів";
    report.headers = QStringList{"Дата", "Пара", "Групи", "Предмет", "Аудиторія", "За розкладом", "Замінює"};
    report.centered = {0, 1, 4};
    if (list.isEmpty()) return report;

    const auto [first, last] = std::minmax_element(list.cbegin(), list.cend(), [](const Substitution &a, const Substitution &b) { return a.date < b.date; });
    report.subtitle = first->date == last->date ? first->date.toString(kDateFormat)
                                                : first->date.toString(kDateFormat) + " - " + last->date.toString(kDateFormat);

    const bool remarks = std::any_of(list.cbegin(), list.cend(), [&calendar](const Substitution &s) { return !calendar.problem(s).isEmpty(); });
    if (remarks) report.headers << "Зауваження";
    for (const auto &s : list) {
        const auto lessons = calendar.lessonsOf(s);
        const ScheduleRecord r = lessons.isEmpty() ? ScheduleRecord() : lessons.first().record;
        QStringList row = {QString("%1, %2").arg(s.date.toString(kDateFormat), dateDayName(s.date).toLower()), pairText(s.pairNumber, bells),
                           lessons.isEmpty() ? QString() : groupLabel(lessonGroups(r), r.subgroup), r.subjectName, r.roomNumber, s.teacherName, s.substituteName};
        if (remarks) row << calendar.problem(s);
        report.rows << row;
    }
    return report;
}

QDate SubstitutionReport::suggestedDay(const StudyCalendar &calendar, const QDate &today) {
    QDate nearest;
    for (const auto &s : calendar.substitutions()) {
        if (s.date > today && (!nearest.isValid() || s.date < nearest) && !calendar.lessonsOf(s).isEmpty()) nearest = s.date;
    }
    return nearest.isValid() ? nearest : today.addDays(1);
}
