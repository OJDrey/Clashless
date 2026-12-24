#ifndef REPORTOUTPUT_H
#define REPORTOUTPUT_H

#include <QWidget>
#include <functional>
#include "report.h"
#include "schedulehtml.h"

namespace ReportOutput {
void preview(QWidget *parent, const QStringList &pages, qreal minScale = ScheduleHtml::MinScale, qreal maxScale = ScheduleHtml::MaxScale);
void print(QWidget *parent, const Report &report);
void save(QWidget *parent, const Report &report);  // PDF, Excel або CSV
}

// Кнопки «Друк...» і «Зберегти...». Звіт складається під час натискання, з того, що тоді видно у вікні.
class ReportButtons : public QWidget {
public:
    ReportButtons(const std::function<Report()> &report, QWidget *parent);
};

#endif // REPORTOUTPUT_H
