#ifndef EXPORTSTYLE_H
#define EXPORTSTYLE_H

#include <QColor>
#include "language.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <algorithm>
#include "schedulefilter.h"
#include "themepalette.h"

// Спільний вигляд розкладу у файлах: друк, PDF, Excel. Кольори сталі, бо файл не повинен залежати від теми програми.
namespace ExportStyle {

inline constexpr char Ink[] = "#1B2330";
inline constexpr char Muted[] = "#5B6470";
inline constexpr char Accent[] = "#1565C0";
inline constexpr char Line[] = "#C3CCD8";
inline constexpr char HeaderFill[] = "#E6ECF5";
inline constexpr char DroppedFill[] = "#EEEEEE";
inline constexpr char DroppedInk[] = "#6B7280";

// Блідий відтінок: темний текст на ньому читається за будь-якого кольору предмета, а друк бере менше фарби.
inline QColor cardFill(const QColor &subject) {
    return ThemePalette::mix(Qt::white, subject, 0.18);
}

// Текст картки. На папері немає підказки, тому потік названо повністю.
struct Card {
    QString tag;     // тип заняття, тиждень, підгрупа, разова зміна
    QString title;
    QString person;
    QString place;   // що шукають найперше: аудиторія, а в розкладі аудиторії групи
    QString extra;
};

// Щоб «ауд. 204» чи «Геник М. С.» не розривалися між рядками.
inline QString unbroken(QString text) {
    return text.replace(QChar(' '), QChar(QChar::Nbsp));
}

inline Card card(const ScheduleRecord &r, ViewMode mode) {
    Card card{cardTag(r), r.subjectName, unbroken(r.teacherName), unbroken(Lang::tr("ауд. ") + r.roomNumber), QString()};
    QStringList extra;
    if (mode == ViewMode::Teacher) card.person = lessonGroups(r);
    if (mode == ViewMode::Classroom) card.place = lessonGroups(r);
    if (mode == ViewMode::Group && isStream(r)) extra << Lang::tr("Потік: ") + lessonGroups(r);
    if (r.noteDetails != r.note) extra << r.noteDetails;
    card.extra = extra.join("; ");
    return card;
}

// Пояснення позначок під розкладом; порожнє, якщо всі пари щотижневі.
inline QString weekLegend(const QList<ScheduleRecord> &records) {
    const bool marked = std::any_of(records.cbegin(), records.cend(), [](const ScheduleRecord &r) { return r.weekType > 0; });
    return marked ? Lang::tr("Пари без позначки тижня відбуваються щотижня. Чис. - 1-й тиждень циклу, знам. - 2-й.") : QString();
}

}

#endif // EXPORTSTYLE_H
