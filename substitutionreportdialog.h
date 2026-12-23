#ifndef SUBSTITUTIONREPORTDIALOG_H
#define SUBSTITUTIONREPORTDIALOG_H

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include "reportoutput.h"

// Що надрукувати: аркуш замін на один день або весь список, який видно у вікні замін.
class SubstitutionReportDialog : public QDialog {
    Q_OBJECT

public:
    SubstitutionReportDialog(const StudyCalendar &calendar, const QList<Substitution> &shown, QWidget *parent = nullptr);

private slots:
    void updateState();

private:
    bool isDay() const { return m_kindCombo->currentIndex() == 0; }
    Report report() const;

    StudyCalendar m_calendar;
    QList<Substitution> m_shown;
    QList<BellItem> m_bells;
    QComboBox *m_kindCombo;
    QDateEdit *m_dateEdit;
    QLabel *m_infoLabel;
    ReportButtons *m_buttons;
};

#endif // SUBSTITUTIONREPORTDIALOG_H
