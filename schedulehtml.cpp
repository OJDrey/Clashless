#include "schedulehtml.h"
#include "scheduleanalysis.h"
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

// Розкладає документ на сторінки, зменшуючи його лише настільки, щоб він умістився на одній.
// Якщо для цього шрифт став би надто дрібним, решта переходить на наступну сторінку.
qreal fitToPage(QTextDocument &doc, const QSizeF &page, qreal minScale) {
    const auto fits = [&](qreal scale) {
        doc.setPageSize(page / scale);
        return doc.pageCount() == 1;
    };
    if (fits(1)) return 1;
    if (!fits(minScale)) return minScale;

    qreal low = minScale, high = 1;
    while (high - low > 0.01) {
        const qreal middle = (low + high) / 2;
        (fits(middle) ? low : high) = middle;
    }
    fits(low);
    return low;
}
}

// Чорний колір задано явно: інакше темна тема програми робить текст на папері майже білим.
QString ScheduleHtml::page(const QString &title, const QString &subtitle, const QList<BellItem> &bells,
                           const QList<ScheduleRecord> &records, ViewMode mode, int days,
                           const SaturdayPeriod &saturdays, const QStringList &dayTitles) {
    QString html = QString("<h2 align='center' style='color: #000000;'>%1</h2>").arg(escape(title));
    if (!subtitle.isEmpty()) {
        html += QString("<p align='center' style='color: #000000;'>%1</p>").arg(escape(subtitle));
    }

    QMap<QPair<int, int>, QList<ScheduleRecord>> cells;
    for (const auto &r : records) {
        cells[qMakePair(r.pairNumber, r.dayOfWeek)].append(r);
    }

    html += "<table style='color: #000000;' border='1' cellspacing='0' cellpadding='4' width='100%'><tr><th></th>";
    for (int day = 1; day <= days; ++day) {
        html += "<th>" + escape(dayTitles.isEmpty() ? scheduleDayTitle(day, saturdays) : dayTitles.value(day - 1)) + "</th>";
    }
    html += "</tr>";

    for (const auto &bell : bells) {
        html += QString("<tr><td><b>%1 пара</b><br>%2 - %3</td>").arg(bell.pairNumber).arg(bell.startTime, bell.endTime);

        for (int day = 1; day <= days; ++day) {
            const auto list = ScheduleAnalyzer::mergeStreams(cells.value(qMakePair(bell.pairNumber, day)));
            if (list.isEmpty()) {
                html += "<td></td>";
                continue;
            }

            // Пара, якої цього дня немає, на папері сіра й перекреслена.
            const bool dropped = std::all_of(list.cbegin(), list.cend(), [](const ScheduleRecord &r) { return r.dropped; });
            QColor background = dropped ? QColor("#EEEEEE") : list.size() > 1 ? QColor("#E3F2FD") : QColor(list.first().colorHex);
            if (!background.isValid()) background = QColor("#4CAF50");
            const QString textColor = background.lightness() < 128 ? "#FFFFFF" : "#000000";

            QStringList parts;
            for (const auto &r : list) {
                parts << QString(r.dropped ? "<s>%1</s><br>%2" : "<b>%1</b><br>%2").arg(escape(recordTitle(r)), escape(recordDetails(r, mode)));
            }

            html += QString("<td align='center' bgcolor='%1'><font color='%2'>%3</font></td>")
                        .arg(background.name(), textColor, parts.join("<hr>"));
        }
        html += "</tr>";
    }

    html += "</table>";
    return html;
}

bool ScheduleHtml::savePdf(const QStringList &schedules, const QString &path, qreal minScale) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(QPageLayout::Landscape);
        writer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
        if (!print(schedules, &writer, minScale)) return false;
    }
    return file.commit();
}

// QTextDocument::print() додає до полів сторінки ще 2 см з кожного боку й не вміє зменшувати,
// через це щільний розклад переходив на другу сторінку. Тому малюємо сторінки самі.
bool ScheduleHtml::print(const QStringList &schedules, QPagedPaintDevice *device, qreal minScale) {
    QPainter painter;
    if (!painter.begin(device)) return false;

    const qreal numberHeight = painter.fontMetrics().height() * 1.5;
    const QSizeF area(device->width(), device->height() - numberHeight);
    const QPageRanges ranges = device->pageRanges();
    int number = 0;
    bool started = false;

    for (const QString &html : schedules) {
        QTextDocument doc;
        doc.setDocumentMargin(0);
        doc.setHtml(html);
        doc.documentLayout()->setPaintDevice(device);
        const qreal scale = fitToPage(doc, area, minScale);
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

            painter.setPen(Qt::black);
            painter.drawText(QRectF(0, area.height(), area.width(), numberHeight), Qt::AlignRight | Qt::AlignBottom, QString::number(number));
        }
    }
    return painter.end();
}
