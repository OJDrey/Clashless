#ifndef SCHEDULEGRID_H
#define SCHEDULEGRID_H

#include <QTableWidget>
#include <QSet>
#include <QStyledItemDelegate>
#include <QVariantList>
#include "databasemanager.h"
#include "schedulefilter.h"
#include "scheduleanalysis.h"

// Малює заняття картками: тло в тон теми, зліва смужка кольору предмета.
class LessonDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSet<int> windows;
    int todayColumn = -1;
    int currentRow = -1;

    static int key(int row, int column) { return row * 100 + column; }
    static int cellHeight(const QFontMetrics &metrics, int lessons);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

struct CellColors {
    QColor background;
    QColor foreground;
};

class ScheduleGrid : public QTableWidget {
    Q_OBJECT

public:
    explicit ScheduleGrid(QWidget *parent = nullptr);

    void setBells(const QList<BellItem> &bells);
    void showRecords(const QList<ScheduleRecord> &records, ViewMode mode, const ScheduleFilter &filter,
                     bool showWindows, int weekType);
    void refreshHighlight();

    int windowsCount() const { return m_windowsCount; }
    int pairNumberAt(int row) const;
    QString pairHeaderAt(int row) const { return m_pairHeaders.value(row); }
    QVariantList recordIdsAt(int row, int column) const;
    QStringList recordLabelsAt(int row, int column) const;
    CellColors exportColorsAt(int row, int column) const;

private:
    LessonDelegate *m_delegate;
    QList<BellItem> m_bells;
    QStringList m_pairHeaders;
    int m_windowsCount = 0;
};

#endif // SCHEDULEGRID_H
