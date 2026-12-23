#ifndef WEEKDIALOG_H
#define WEEKDIALOG_H

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include "namecombo.h"
#include "schedulegrid.h"
#include "studycalendar.h"

// Розклад певного тижня за датами: із замінами, разовими змінами, святами й навчальними суботами.
// Постійного розкладу це вікно не змінює: лише заміни та зміни на один день.
class WeekDialog : public QDialog {
    Q_OBJECT

public:
    WeekDialog(ViewMode mode, int entityId, QWidget *parent = nullptr);

private slots:
    void fillEntities();
    void reload();
    void showWeek();
    void showMenu(const QPoint &pos);
    void onPrint();
    void onSavePdf();

private:
    ViewMode mode() const { return static_cast<ViewMode>(m_modeCombo->currentData().toInt()); }
    QDate monday() const;
    QString periodText() const;
    QString html() const;
    // Картка під мишею; nullptr, якщо там порожньо. Номер картки - це місце пари в m_shown, а не запис у базі.
    const ShownLesson *lessonById(int id) const;
    void substitute(const DatedLesson &lesson);
    void change(const DatedLesson &lesson);

    StudyCalendar m_calendar;
    QList<ShownLesson> m_shown;
    QList<BellItem> m_bells;
    int m_days = WeekDays;
    int m_preferredId = 0;
    int m_lastIds[3] = {0, 0, 0};
    int m_previousMode = 0;
    QComboBox *m_modeCombo;
    NameCombo *m_entityCombo;
    QDateEdit *m_dateEdit;
    QLabel *m_weekLabel;
    QLabel *m_infoLabel;
    ScheduleGrid *m_grid;
    QPushButton *m_printBtn;
    QPushButton *m_pdfBtn;
};

#endif // WEEKDIALOG_H
