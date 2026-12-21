#include "schedulehtml.h"
#include "scheduleanalysis.h"
#include <QSaveFile>
#include <QMap>
#include <QPair>
#include <QPdfWriter>
#include <QPageSize>
#include <QPageLayout>
#include <QPrinter>
#include <QTextDocument>

namespace {
QString escape(const QString &text) {
    return text.toHtmlEscaped().replace(kNewLine, "<br>");
}
}

// Чорний колір задано явно: інакше темна тема програми робить текст на папері майже білим.
QString ScheduleHtml::page(const QString &title, const QString &subtitle, const QList<BellItem> &bells,
                           const QList<ScheduleRecord> &records, ViewMode mode, bool breakBefore) {
    QString html = QString("<h2 align='center' style='color: #000000;%1'>%2</h2>")
                       .arg(breakBefore ? QString(" page-break-before: always;") : QString(), escape(title));
    if (!subtitle.isEmpty()) {
        html += QString("<p align='center' style='color: #000000;'>%1</p>").arg(escape(subtitle));
    }

    QMap<QPair<int, int>, QList<ScheduleRecord>> cells;
    for (const auto &r : records) {
        cells[qMakePair(r.pairNumber, r.dayOfWeek)].append(r);
    }

    html += "<table style='color: #000000;' border='1' cellspacing='0' cellpadding='4' width='100%'><tr><th></th>";
    for (const auto &day : scheduleDayNames()) {
        html += "<th>" + escape(day) + "</th>";
    }
    html += "</tr>";

    for (const auto &bell : bells) {
        html += QString("<tr><td><b>%1 пара</b><br>%2 - %3</td>").arg(bell.pairNumber).arg(bell.startTime, bell.endTime);

        for (int day = 1; day <= 5; ++day) {
            const auto list = ScheduleAnalyzer::mergeStreams(cells.value(qMakePair(bell.pairNumber, day)));
            if (list.isEmpty()) {
                html += "<td></td>";
                continue;
            }

            QColor background = list.size() > 1 ? QColor("#E3F2FD") : QColor(list.first().colorHex);
            if (!background.isValid()) background = QColor("#4CAF50");
            const QString textColor = background.lightness() < 128 ? "#FFFFFF" : "#000000";

            QStringList parts;
            for (const auto &r : list) {
                parts << QString("<b>%1</b><br>%2").arg(escape(recordTitle(r)), escape(recordDetails(r, mode)));
            }

            html += QString("<td align='center' bgcolor='%1'><font color='%2'>%3</font></td>")
                        .arg(background.name(), textColor, parts.join("<hr>"));
        }
        html += "</tr>";
    }

    html += "</table>";
    return html;
}

QString ScheduleHtml::document(const QStringList &pages) {
    return pages.join(QString());
}

bool ScheduleHtml::savePdf(const QString &html, const QString &path) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(QPageLayout::Landscape);
        writer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);

        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&writer);
    }
    return file.commit();
}

void ScheduleHtml::print(const QString &html, QPrinter *printer) {
    QTextDocument doc;
    doc.setHtml(html);
    doc.print(printer);
}
