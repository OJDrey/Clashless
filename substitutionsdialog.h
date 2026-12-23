#ifndef SUBSTITUTIONSDIALOG_H
#define SUBSTITUTIONSDIALOG_H

#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include "namecombo.h"
#include "studycalendar.h"

// Хто проведе пари викладача певного дня. Зміни за різні дати й викладачів зберігаються разом.
class SubstitutionEditor : public QDialog {
    Q_OBJECT

public:
    // teacherId 0 - перший, у кого цього дня є пари.
    SubstitutionEditor(const QDate &date, int teacherId, QWidget *parent = nullptr);

    // Повертає true, якщо заміни змінено.
    static bool showFor(const QDate &date, int teacherId, QWidget *parent);

private slots:
    void showLessons();
    void onSaveClicked();

private:
    struct Changes {
        QList<Substitution> saved;
        QList<Substitution> removed;
        qsizetype size() const { return saved.size() + removed.size(); }
    };

    int teacherId() const { return m_teacherCombo->currentData().toInt(); }
    NameCombo *substituteCombo(const DatedLesson &lesson, QWidget *parent);
    void choose(const DatedLesson &lesson, int substituteId, const QString &name);
    Changes changes() const;
    void updateState();

    StudyCalendar m_calendar;  // разом зі змінами в цьому вікні
    QList<Substitution> m_saved;
    QList<TeacherItem> m_teachers;
    QHash<int, QSet<int>> m_subjectTeachers;  // за предметом: хто його веде за розкладом або планом
    QHash<int, TeacherWishes> m_wishes;
    QList<BellItem> m_bells;
    QDateEdit *m_dateEdit;
    QLabel *m_dayLabel;
    NameCombo *m_teacherCombo;
    QTableWidget *m_table;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

// Усі заміни викладачів, від найближчої.
class SubstitutionsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SubstitutionsDialog(QWidget *parent = nullptr);

private slots:
    void reload();
    void showSubstitutions();
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onPrintClicked();

private:
    QList<Substitution> selected() const;

    StudyCalendar m_calendar;
    QList<Substitution> m_shown;
    QTableWidget *m_table;
    QCheckBox *m_pastCheck;
    QLabel *m_summaryLabel;
    QPushButton *m_editBtn;
    QPushButton *m_deleteBtn;
    QPushButton *m_printBtn;
};

#endif // SUBSTITUTIONSDIALOG_H
