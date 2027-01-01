#include "schedulehtml.h"
#include "language.h"
#include "exportstyle.h"
#include "scheduleanalysis.h"
#include <QDate>
#include <QSaveFile>
#include <QMap>
#include <QPair>
#include <QPdfWriter>
#include <QPageSize>
#include <QPageLayout>
#include <QPainter>
#include <QPageRanges>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>
#include <algorithm>

namespace {
QString escape(const QString &text) {
    return text.toHtmlEscaped().replace(kNewLine, "<br>");
}

// Розкладає документ на сторінки в найбільшому масштабі, за якого він уміщається на одній.
// Якщо навіть у найменшому не вміщається, решта переходить на наступну сторінку.
qreal fitToPage(QTextDocument &doc, const QSizeF &page, qreal minScale, qreal maxScale) {
    const auto fits = [&](qreal scale) {
        doc.setPageSize(page / scale);
        return doc.pageCount() == 1;
    };
    if (fits(maxScale)) return maxScale;
    if (!fits(minScale)) return minScale;

    qreal low = minScale, high = maxScale;
    while (high - low > 0.01) {
        const qreal middle = (low + high) / 2;
        (fits(middle) ? low : high) = middle;
    }
    fits(low);
    return low;
}
}

namespace {
// Кольори тексту задано явно: інакше темна тема програми робить текст на папері майже білим.
// QTextDocument не вміє заокруглювати кути й малювати тінь, тому картка - це таблиця зі смужкою кольору предмета ліворуч.
QString styleSheet() {
    return QString("<style>"
                   "p, td, th { color: %1; }"
                   "p { margin-top: 0px; margin-bottom: 0px; }"
                   "th { background-color: %2; font-size: 10pt; }"
                   ".title { font-size: 17pt; font-weight: bold; }"
                   ".subtitle { font-size: 10pt; color: %3; }"
                   ".pair { font-size: 11pt; font-weight: bold; }"
                   ".time, .legend { font-size: 8pt; color: %3; }"
                   ".tag { font-size: 8pt; font-weight: bold; color: %4; }"
                   ".subject { font-size: 10pt; font-weight: bold; }"
                   ".details { font-size: 9pt; }"
                   ".extra { font-size: 8pt; color: %3; }"
                   ".dropped { color: %5; }"
                   "</style>").arg(ExportStyle::Ink, ExportStyle::HeaderFill, ExportStyle::Muted, ExportStyle::Accent, ExportStyle::DroppedInk);
}

// compact: позначка в одному рядку з назвою, щоб клітинка з кількома парами не розтягувала розклад на другу сторінку.
QString cardHtml(const ScheduleRecord &r, ViewMode mode, bool first, bool compact) {
    const auto card = ExportStyle::card(r, mode);
    const QColor subject = ThemePalette::subjectColor(r.colorHex);
    // Пара, якої цього дня немає, сіра й перекреслена.
    const QString fill = r.dropped ? QColor(ExportStyle::DroppedFill).name() : ExportStyle::cardFill(subject).name();

    QStringList lines;
    const QString tag = card.tag.isEmpty() ? QString() : "<span class='tag'>" + escape(card.tag) + "</span>" + (compact ? " " : "<br>");
    lines << tag + (r.dropped ? "<span class='subject dropped'><s>" + escape(card.title) + "</s></span>" : "<span class='subject'>" + escape(card.title) + "</span>");
    lines << QString("<span class='details%1'>%2 %3 <b>%4</b></span>").arg(r.dropped ? " dropped" : "", escape(card.person), QChar(0x00B7), escape(card.place));
    if (!card.extra.isEmpty()) lines << "<span class='extra'>" + escape(card.extra) + "</span>";
    return QString("<table width='100%' cellspacing='0' cellpadding='0' style='margin-top: %4px;'><tr><td width='4' bgcolor='%1'></td>"
                   "<td bgcolor='%2' style='padding: 3px 4px 3px 6px;'>%3</td></tr></table>")
        .arg(r.dropped ? QString(ExportStyle::DroppedInk) : subject.name(), fill, lines.join("<br>"), QString::number(first ? 0 : 3));
}
}

QString ScheduleHtml::page(const QString &title, const QString &subtitle, const QList<BellItem> &bells,
                           const QList<ScheduleRecord> &records, ViewMode mode, int days,
                           const SaturdayPeriod &saturdays, const QStringList &dayTitles) {
    QString html = styleSheet() + "<table width='100%' cellspacing='0' cellpadding='0'><tr><td class='title'>" + escape(title)
                   + "</td><td class='subtitle' align='right' style='vertical-align: bottom;'>" + escape(subtitle) + "</td></tr></table>";

    QMap<QPair<int, int>, QList<ScheduleRecord>> cells;
    for (const auto &r : records) {
        cells[qMakePair(r.pairNumber, r.dayOfWeek)].append(r);
    }

    // Рядок у thead повторюється на кожній сторінці.
    html += QString("<table border='1' cellspacing='0' cellpadding='3' width='100%' style='border-collapse: collapse; border-color: %1; "
                    "border-style: solid; margin-top: 8px;'><thead><tr><th></th>").arg(ExportStyle::Line);
    for (int day = 1; day <= days; ++day) {
        html += "<th>" + escape(dayTitles.isEmpty() ? scheduleDayTitle(day, saturdays) : dayTitles.value(day - 1)) + "</th>";
    }
    html += "</tr></thead><tbody>";

    const int dayWidth = 90 / qMax(1, days);  // однакові стовпці, хоч би якими довгими були назви
    for (const auto &bell : bells) {
        html += QString("<tr><td width='%4%' style='vertical-align: middle;' align='center'><span class='pair'>%1</span><br><span class='time'>%2 - %3</span></td>")
                    .arg(Lang::tr("%1 пара").arg(bell.pairNumber), bell.startTime, bell.endTime, QString::number(100 - dayWidth * days));
        for (int day = 1; day <= days; ++day) {
            const auto list = ScheduleAnalyzer::mergeStreams(cells.value(qMakePair(bell.pairNumber, day)));
            QStringList cards;
            for (const auto &r : list) cards << cardHtml(r, mode, cards.isEmpty(), list.size() > 2);
            html += QString("<td width='%1%'>").arg(dayWidth) + cards.join("") + "</td>";
        }
        html += "</tr>";
    }
    html += "</tbody></table>";

    // У тижні за датами видно самі пари, а не цикл, тому пояснювати його там не потрібно.
    const QString legend = dayTitles.isEmpty() ? ExportStyle::weekLegend(records) : QString();
    if (!legend.isEmpty()) html += "<p class='legend' style='margin-top: 6px;'>" + escape(legend) + "</p>";
    return html;
}

bool ScheduleHtml::savePdf(const QStringList &schedules, const QString &path, qreal minScale, qreal maxScale) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(QPageLayout::Landscape);
        writer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
        if (!print(schedules, &writer, minScale, maxScale)) return false;
    }
    return file.commit();
}

// QTextDocument::print() додає до полів сторінки ще 2 см з кожного боку й не вміє зменшувати,
// через це щільний розклад переходив на другу сторінку. Тому малюємо сторінки самі.
bool ScheduleHtml::print(const QStringList &schedules, QPagedPaintDevice *device, qreal minScale, qreal maxScale) {
    QPainter painter;
    if (!painter.begin(device)) return false;

    QFont font = painter.font();
    font.setPointSize(8);
    painter.setFont(font);
    const qreal numberHeight = painter.fontMetrics().height() * 1.5;
    const QSizeF area(device->width(), device->height() - numberHeight);
    const QPageRanges ranges = device->pageRanges();
    const QString created = Lang::tr("Станом на ") + QDate::currentDate().toString("dd.MM.yyyy");
    int number = 0;
    bool started = false;

    for (const QString &html : schedules) {
        QTextDocument doc;
        doc.setDocumentMargin(0);
        doc.setHtml(html);
        doc.documentLayout()->setPaintDevice(device);
        const qreal scale = fitToPage(doc, area, minScale, maxScale);
        const QSizeF size = doc.pageSize();

        for (int i = 0; i < doc.pageCount(); ++i) {
            ++number;
            if (!ranges.isEmpty() && !ranges.contains(number)) continue;
            if (started && !device->newPage()) return false;
            started = true;

            QAbstractTextDocumentLayout::PaintContext context;
            context.clip = QRectF(QPointF(0, i * size.height()), size);
            context.palette.setColor(QPalette::Text, Qt::black);
            context.palette.setColor(QPalette::WindowText, Qt::black);

            painter.save();
            painter.scale(scale, scale);
            painter.translate(0, -context.clip.top());
            painter.setClipRect(context.clip);
            doc.documentLayout()->draw(&painter, context);
            painter.restore();

            const QRectF footer(0, area.height(), area.width(), numberHeight);
            painter.setPen(QColor(ExportStyle::Muted));
            painter.drawText(footer, Qt::AlignLeft | Qt::AlignBottom, created);
            painter.drawText(footer, Qt::AlignRight | Qt::AlignBottom, QString::number(number));
        }
    }
    return painter.end();
}
