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
                        const SaturdayPeriod &saturdays = {});
    // Кожен розклад починається з нової сторінки й займає одну, якщо його можна прочитати після зменшення.
    static bool savePdf(const QStringList &schedules, const QString &path);
    static bool print(const QStringList &schedules, QPagedPaintDevice *device);
};

#endif // SCHEDULEHTML_H
