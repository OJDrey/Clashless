#include "schedulexlsx.h"
#include "language.h"
#include "exportstyle.h"
#include "scheduleanalysis.h"
#include "tablefile.h"
#include "xlsxrichstring.h"
#include <QMap>
#include <QPair>

using QXlsx::Format;

namespace {
// Аркуш, з якого розклад імпортують назад.
const char kDataSheet[] = QT_TRANSLATE_NOOP("Lang", "Дані");
constexpr int kFirstPairRow = 4;
constexpr int kLettersInLine = 25;  // стільки літер уміщається в стовпець дня завширшки kDayWidth
constexpr double kTimeWidth = 14;
constexpr double kDayWidth = 30;
constexpr double kLetterWidth = 5.5;  // одиниця ширини стовпця в пунктах
constexpr double kLineHeight = 15;  // у пунктах
constexpr double kMaxRowHeight = 409;

Format textFormat(const char *color, int size, bool bold = false) {
    Format format;
    format.setFontColor(QColor(color));
    format.setFontSize(size);
    format.setFontBold(bold);
    return format;
}

Format cellFormat(Format::HorizontalAlignment alignment, const QColor &fill = QColor()) {
    Format format;
    format.setTextWrap(true);
    format.setHorizontalAlignment(alignment);
    format.setVerticalAlignment(Format::AlignVCenter);
    format.setBorderStyle(Format::BorderThin);
    format.setBorderColor(QColor(ExportStyle::Line));
    if (fill.isValid()) {
        format.setFillPattern(Format::PatternSolid);
        format.setPatternBackgroundColor(fill);
    }
    return format;
}

// Скільки рядків займе текст: Excel переносить його за словами, а висоту рядка з об'єднаними клітинками сам не добирає.
int lineCount(const QString &text) {
    int lines = 1;
    qsizetype used = 0;
    for (const QString &word : text.split(' ', Qt::SkipEmptyParts)) {
        if (used > 0 && used + 1 + word.size() > kLettersInLine) {
            ++lines;
            used = 0;
        }
        used += (used > 0 ? 1 : 0) + word.size();
        lines += static_cast<int>((used - 1) / kLettersInLine);
        used = (used - 1) % kLettersInLine + 1;
    }
    return lines;
}

struct LessonCell {
    QXlsx::RichString text;
    Format format;
    double height = 0;
};

LessonCell lessonCell(const ScheduleRecord &r, ViewMode mode, bool faded) {
    const auto card = ExportStyle::card(r, mode);
    const QColor subject = faded ? QColor(ExportStyle::DroppedInk) : ThemePalette::subjectColor(r.colorHex);
    const char *ink = faded ? ExportStyle::DroppedInk : ExportStyle::Ink;

    LessonCell cell;
    int lines = 0;
    const auto add = [&cell, &lines](const QString &text, const Format &format, bool last = false) {
        cell.text.addFragment(last ? text : text + kNewLine, format);
        lines += lineCount(text);
    };

    if (!card.tag.isEmpty()) add(card.tag, textFormat(faded ? ExportStyle::DroppedInk : ExportStyle::Accent, 9, true));
    add(card.title, textFormat(ink, 11, true));
    add(card.person, textFormat(ink, 10));
    add(card.place, textFormat(ink, 10, true), card.extra.isEmpty());
    if (!card.extra.isEmpty()) add(card.extra, textFormat(ExportStyle::Muted, 9), true);

    cell.format = cellFormat(Format::AlignLeft, faded ? QColor(ExportStyle::DroppedFill) : ExportStyle::cardFill(subject));
    cell.format.setIndent(1);
    cell.format.setLeftBorderStyle(Format::BorderThick);
    cell.format.setLeftBorderColor(subject);
    cell.height = kLineHeight * lines + 6;
    return cell;
}

// Клітинка на кілька рядків: так кожна пара з клітинки розкладу має власне тло.
void merge(QXlsx::Document &doc, int row, int lastRow, int column, const Format &format) {
    if (lastRow > row) doc.mergeCells(QXlsx::CellRange(row, column, lastRow, column), format);
}

// Повертає, чи аркуш вищий, ніж ширший: тоді його краще друкувати на книжковій сторінці.
bool writeSchedule(QXlsx::Document &doc, const ScheduleXlsx::Sheet &sheet, const ScheduleXlsx::Book &book) {
    auto *page = doc.currentWorksheet();
    if (!page) return false;
    page->setGridLinesVisible(false);

    Format title = textFormat(ExportStyle::Ink, 18, true);
    title.setVerticalAlignment(Format::AlignVCenter);
    TableFile::writeText(doc, 1, 1, sheet.title, title);
    TableFile::writeText(doc, 2, 1, sheet.subtitle, textFormat(ExportStyle::Muted, 11));
    doc.setRowHeight(1, 28);

    Format header = cellFormat(Format::AlignHCenter, QColor(ExportStyle::HeaderFill));
    header.setFontBold(true);
    header.setFontColor(QColor(ExportStyle::Ink));
    TableFile::writeText(doc, 3, 1, Lang::tr("Пара"), header);
    for (int day = 1; day <= book.days; ++day) TableFile::writeText(doc, 3, day + 1, scheduleDayTitle(day, book.saturdays), header);
    doc.setRowHeight(3, 24);

    QMap<QPair<int, int>, QList<ScheduleRecord>> cells;
    for (const auto &r : sheet.records) cells[qMakePair(r.pairNumber, r.dayOfWeek)].append(r);

    const Format timeFormat = cellFormat(Format::AlignHCenter), emptyFormat = cellFormat(Format::AlignLeft);
    int row = kFirstPairRow;
    double totalHeight = 0;
    for (const auto &bell : book.bells) {
        QList<QList<LessonCell>> days;
        qsizetype most = 1;
        for (int day = 1; day <= book.days; ++day) {
            QList<LessonCell> list;
            for (const auto &r : ScheduleAnalyzer::mergeStreams(cells.value(qMakePair(bell.pairNumber, day)))) {
                list << lessonCell(r, book.mode, book.filter.isActive() && !book.filter.matches(r));
            }
            most = qMax(most, list.size());
            days << list;
        }
        const int lastRow = row + static_cast<int>(most) - 1;

        QXlsx::RichString time;
        time.addFragment(Lang::tr("%1 пара").arg(bell.pairNumber) + kNewLine, textFormat(ExportStyle::Ink, 12, true));
        time.addFragment(bell.startTime + " - " + bell.endTime, textFormat(ExportStyle::Muted, 9));
        page->writeString(row, 1, time, timeFormat);
        merge(doc, row, lastRow, 1, timeFormat);

        QList<double> heights(most, 0);
        for (int day = 0; day < days.size(); ++day) {
            const auto &list = days[day];
            if (list.isEmpty()) {
                page->writeBlank(row, day + 2, emptyFormat);
                merge(doc, row, lastRow, day + 2, emptyFormat);
                continue;
            }
            for (int i = 0; i < list.size(); ++i) {
                page->writeString(row + i, day + 2, list[i].text, list[i].format);
                heights[i] = qMax(heights[i], i + 1 < list.size() || list.size() == most ? list[i].height : 0);
            }
            merge(doc, row + static_cast<int>(list.size()) - 1, lastRow, day + 2, list.last().format);
        }
        // Остання пара клітинки займає всі рядки, що лишилися; якщо їй тісно, вищим стає останній.
        for (const auto &list : days) {
            if (list.isEmpty() || list.size() == most) continue;
            double room = 0;
            for (qsizetype i = list.size() - 1; i < most; ++i) room += heights[i];
            heights.last() += qMax(0.0, list.last().height - room);
        }
        for (int i = 0; i < heights.size(); ++i) {
            const double height = qBound(most > 1 ? 24.0 : 48.0, heights[i], kMaxRowHeight);
            doc.setRowHeight(row + i, height);
            totalHeight += height;
        }
        row = lastRow + 1;
    }

    TableFile::writeText(doc, row, 1, ExportStyle::weekLegend(sheet.records), textFormat(ExportStyle::Muted, 9));
    doc.setColumnWidth(1, kTimeWidth);
    doc.setColumnWidth(2, book.days + 1, kDayWidth);
    return totalHeight > (kTimeWidth + book.days * kDayWidth) * kLetterWidth;
}

// Excel не відкриває файл, якщо назва аркуша довша за 31 знак, має ці знаки або повторюється без огляду на регістр.
QString sheetName(QString name, QStringList &used) {
    for (QChar &ch : name) {
        if (ch < QChar(' ') || QString("\\/:*?[]'").contains(ch)) ch = QChar('_');
    }
    name = name.trimmed();
    if (name.isEmpty()) name = Lang::tr("Розклад");
    QString result = name.left(31);
    for (int copy = 2; used.contains(result.toLower()); ++copy) {
        const QString suffix = QString(" (%1)").arg(copy);
        result = name.left(31 - suffix.size()) + suffix;
    }
    used << result.toLower();
    return result;
}
}

bool ScheduleXlsx::save(const Book &book, const QString &path, QString &error) {
    QXlsx::Document doc;
    const QString defaultSheet = doc.sheetNames().value(0);
    const QString dataSheet = Lang::tr(kDataSheet);
    // Імпорт шукає аркуш обома мовами, тому група з такою назвою не має зайняти жодної.
    QStringList used = {defaultSheet.toLower()};
    for (const QString &name : Lang::everywhere(kDataSheet)) used << name.toLower();
    QList<TableFile::SheetLayout> layouts;
    QString first;
    for (const auto &sheet : book.sheets) {
        const QString name = sheetName(sheet.name, used);
        if (first.isEmpty()) first = name;
        doc.addSheet(name);
        TableFile::SheetLayout layout;
        layout.portrait = writeSchedule(doc, sheet, book);
        layout.frozenRows = kFirstPairRow - 1;
        layout.frozenColumns = 1;
        layout.onePage = true;
        layouts << layout;
    }

    doc.addSheet(dataSheet);
    TableFile::writeRows(doc, book.data);
    layouts << TableFile::listLayout(book.data);
    doc.deleteSheet(defaultSheet);
    doc.selectSheet(first.isEmpty() ? dataSheet : first);
    return TableFile::saveDocument(doc, path, error, layouts);
}
