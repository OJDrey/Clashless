#ifndef SCHEDULEHTML_H
#define SCHEDULEHTML_H

#include <QString>
#include <QList>
#include <QStringList>
#include "databasemanager.h"
#include "schedulefilter.h"

class QPagedPaintDevice;

class ScheduleHtml {
public:
    static QString page(const QString &title, const QString &subtitle, const QList<BellItem> &bells,
                        const QList<ScheduleRecord> &records, ViewMode mode, int days = WeekDays,
                        const SaturdayPeriod &saturdays = {}, const QStringList &dayTitles = {});
    // За меншого масштабу шрифт дрібніший за 5 пунктів, і на папері його вже важко прочитати.
    static constexpr qreal MinScale = 0.55;
    // Розклад із кількома парами збільшуємо, щоб його було видно здалеку.
    static constexpr qreal MaxScale = 1.2;
    // Кожен розклад починається з нової сторінки й займає одну, якщо для цього його досить зменшити до minScale; короткий збільшується до maxScale.
    static bool savePdf(const QStringList &schedules, const QString &path, qreal minScale = MinScale, qreal maxScale = MaxScale);
    static bool print(const QStringList &schedules, QPagedPaintDevice *device, qreal minScale = MinScale, qreal maxScale = MaxScale);
};

#endif // SCHEDULEHTML_H
