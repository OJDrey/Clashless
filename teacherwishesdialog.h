#ifndef TEACHERWISHESDIALOG_H
#define TEACHERWISHESDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QTableWidget>
#include "databasemanager.h"

// Дні й пари, у які викладач просить не ставити занять.
class TeacherWishesDialog : public QDialog {
    Q_OBJECT

public:
    TeacherWishesDialog(int teacherId, const QString &name, QWidget *parent = nullptr);
    static void showFor(int teacherId, const QString &name, QWidget *parent);

private slots:
    void onSaveClicked();
    void updateSummary();

private:
    BusyTimes checkedTimes() const;
    void toggleCells(const QList<QTableWidgetItem *> &cells);

    int m_teacherId;
    QList<BellItem> m_bells;
    BusyTimes m_hiddenTimes;  // час, якого зараз немає в таблиці: субота або пара поза дзвінками
    QTableWidget *m_table;
    QLabel *m_summaryLabel;
    bool m_cellPressed = false;
};

#endif // TEACHERWISHESDIALOG_H
