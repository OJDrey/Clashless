#ifndef SUBSTITUTIONREPORTDIALOG_H
#define SUBSTITUTIONREPORTDIALOG_H

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include "reportoutput.h"

// Що надрукувати: аркуш замін і змін на один день або весь список, який видно у вікні замін чи разових змін.
class SubstitutionReportDialog : public QDialog {
    Q_OBJECT

public:
    SubstitutionReportDialog(const StudyCalendar &calendar, const QList<Substitution> &shown, QWidget *parent = nullptr);
    SubstitutionReportDialog(const StudyCalendar &calendar, const QList<LessonChange> &shown, QWidget *parent = nullptr);

private slots:
    void updateState();

private:
    void setupUi(const QString &title, const QString &listName);
    bool isDay() const { return m_kindCombo->currentIndex() == 0; }
    Report report() const;

    StudyCalendar m_calendar;
    Report m_list;
    QList<BellItem> m_bells;
    QComboBox *m_kindCombo;
    QDateEdit *m_dateEdit;
    QLabel *m_infoLabel;
    ReportButtons *m_buttons;
};

#endif // SUBSTITUTIONREPORTDIALOG_H
