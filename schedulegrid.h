#ifndef SCHEDULEGRID_H
#define SCHEDULEGRID_H

#include <QHash>
#include <QMap>
#include <QPixmap>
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

    QHash<int, QString> windows;  // напис вікна за клітинкою; поруч із парою іншої підгрупи він займає окрему картку
    QHash<int, QString> wishes;   // порожні клітинки, у які викладач просив не ставити пар, з написом
    QHash<int, QString> blocked;  // куди не можна перенести пару, яку перетягують, і чому
    int todayColumn = -1;
    int currentRow = -1;
    int targetCell = -1;          // клітинка, над якою тримають узяту пару
    int draggedId = 0;            // узята пара: її картка на старому місці бліда

    static int key(int row, int column) { return row * 100 + column; }
    static int cellHeight(const QFontMetrics &metrics, int lessons);
    // Прямокутники карток клітинки, згори донизу; останньою може бути картка з написом вікна.
    QList<QRect> cardRects(const QRect &cell, const QModelIndex &index) const;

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

    void setBells(const QList<BellItem> &bells, int days, const SaturdayPeriod &saturdays = {}, const StudyBreaks &breaks = {});
    void showRecords(const QList<ScheduleRecord> &records, ViewMode mode, const ScheduleFilter &filter,
                     bool showWindows, int weekType, const TeacherWishes &wishes = {});
    // Показувати певний тиждень: дати й свята в заголовках днів. Недійсна дата повертає постійний розклад.
    void setWeek(const QDate &monday);
    static QStringList dayTitles(const QDate &monday, int days, const StudyBreaks &breaks);
    void refreshHighlight();
    // Стовпець сьогоднішнього дня або -1, якщо сьогодні немає занять.
    static int todayColumn(const QDate &today, int days, const SaturdayPeriod &saturdays, const StudyBreaks &breaks = {});

    int windowsCount() const { return m_windowsCount; }
    int pairNumberAt(int row) const;
    QString pairHeaderAt(int row) const { return m_pairHeaders.value(row); }
    QVariantList recordIdsAt(int row, int column) const;
    QStringList recordLabelsAt(int row, int column) const;
    int recordIdAt(const QPoint &pos) const { return cardAt(pos).recordId; }  // заняття під мишею; 0, якщо там порожньо
    CellColors exportColorsAt(int row, int column) const;

    // Дозволяє перетягувати пари мишею.
    void setMovable(bool movable) { m_movable = movable; }
    // Час (день і пара), у який узяту пару поставити не можна, з коротким поясненням.
    void setBlocked(const QMap<QPair<int, int>, QString> &times);

signals:
    void lessonPicked(int recordId);
    void lessonDropped(int recordId, int day, int pair);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    // Пара під мишею від натискання до відпускання кнопки.
    struct Drag {
        int recordId = 0;
        bool active = false;  // мишу вже посунули достатньо, щоб це не був звичайний клік
        QPoint start;
        QPoint position;
        QRect card;
        QPixmap picture;
    };
    struct Card {
        int recordId = 0;
        QRect rect;
    };
    Card cardAt(const QPoint &pos) const;
    void startDrag();
    void stopDrag();

    Drag m_drag;
    bool m_movable = false;
    LessonDelegate *m_delegate;
    QList<BellItem> m_bells;
    SaturdayPeriod m_saturdays;
    StudyBreaks m_breaks;
    QDate m_monday;
    QStringList m_pairHeaders;
    int m_windowsCount = 0;
};

#endif // SCHEDULEGRID_H
