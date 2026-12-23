#ifndef DAYSOFFDIALOG_H
#define DAYSOFFDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include "databasemanager.h"

// Свята й канікули: дні, коли пар немає ні в кого.
class DaysOffDialog : public QDialog {
    Q_OBJECT

public:
    explicit DaysOffDialog(QWidget *parent = nullptr);

private slots:
    void onAddClicked();
    void onSaveClicked();
    void updateState();

private:
    void appendRow(const DayOff &dayOff);
    QList<DayOff> daysOff() const;
    static QString problem(const QList<DayOff> &list);  // чому список не можна зберегти

    QList<DayOff> m_saved;
    QList<Substitution> m_substitutions;
    bool m_saturdayStudied = false;
    SaturdayPeriod m_saturdays;

    QTableWidget *m_table;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

#endif // DAYSOFFDIALOG_H
