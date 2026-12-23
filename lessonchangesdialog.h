#ifndef LESSONCHANGESDIALOG_H
#define LESSONCHANGESDIALOG_H

#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QTableWidget>
#include "namecombo.h"
#include "studycalendar.h"

// Скасування пари, перенесення або інша аудиторія на один день. Постійний розклад не змінюється.
class LessonChangeEditor : public QDialog {
    Q_OBJECT

public:
    // Дата, пара й викладач - за розкладом. teacherId 0 - перший, у кого цього дня є пари; pair 0 - перша його пара.
    LessonChangeEditor(const QDate &date, int teacherId, int pair, QWidget *parent = nullptr);

    // Повертає true, якщо зміну записано.
    static bool showFor(const QDate &date, int teacherId, int pair, QWidget *parent);

private slots:
    void showLessons();
    void showChange();
    void fillPairs();
    void fillRooms();
    void updateState();
    void onSaveClicked();

private:
    int teacherId() const { return m_teacherCombo->currentData().toInt(); }
    const DatedLesson *lesson() const;  // вибрана пара за розкладом; nullptr, якщо пар немає
    LessonChange saved() const;         // зміна цієї пари в базі; без дати, якщо її немає
    LessonChange chosen() const;        // те, що вибрано у вікні; без дати, якщо пара відбудеться за розкладом
    StudyCalendar calendarWith(const LessonChange &change) const;

    StudyCalendar m_calendar;
    QList<TeacherItem> m_teachers;
    QList<ClassroomItem> m_rooms;
    QList<BellItem> m_bells;
    QHash<int, TeacherWishes> m_wishes;
    QList<DatedLesson> m_lessons;
    int m_preferredPair = 0;
    QDateEdit *m_dateEdit;
    QLabel *m_dayLabel;
    NameCombo *m_teacherCombo;
    NameCombo *m_lessonCombo;
    QRadioButton *m_keepRadio;
    QRadioButton *m_cancelRadio;
    QRadioButton *m_moveRadio;
    QWidget *m_movePanel;
    QDateEdit *m_newDateEdit;
    QLabel *m_newDayLabel;
    NameCombo *m_pairCombo;
    NameCombo *m_roomCombo;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

// Усі разові зміни, від найближчої.
class LessonChangesDialog : public QDialog {
    Q_OBJECT

public:
    explicit LessonChangesDialog(QWidget *parent = nullptr);

private slots:
    void reload();
    void showChanges();
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onPrintClicked();

private:
    QList<LessonChange> selected() const;

    StudyCalendar m_calendar;
    QList<LessonChange> m_shown;
    QTableWidget *m_table;
    QCheckBox *m_pastCheck;
    QLabel *m_summaryLabel;
    QPushButton *m_editBtn;
    QPushButton *m_deleteBtn;
    QPushButton *m_printBtn;
};

#endif // LESSONCHANGESDIALOG_H
