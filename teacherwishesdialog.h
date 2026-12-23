#ifndef TEACHERWISHESDIALOG_H
#define TEACHERWISHESDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QRadioButton>
#include <QTableWidget>
#include "databasemanager.h"

// Дні й пари, у які викладач не може вести занять або не хотів би.
class TeacherWishesDialog : public QDialog {
    Q_OBJECT

public:
    TeacherWishesDialog(int teacherId, const QString &name, QWidget *parent = nullptr);
    static void showFor(int teacherId, const QString &name, QWidget *parent);

private slots:
    void onSaveClicked();
    void updateSummary();

private:
    TeacherWishes markedTimes() const;
    void toggleCells(const QList<QTableWidgetItem *> &cells);
    void mark(QTableWidgetItem *item, WishLevel level);

    int m_teacherId;
    QList<BellItem> m_bells;
    TeacherWishes m_hiddenTimes;  // час, якого зараз немає в таблиці: субота або пара поза дзвінками
    QRadioButton *m_busyRadio;
    QRadioButton *m_unwantedRadio;
    QTableWidget *m_table;
    QLabel *m_summaryLabel;
};

#endif // TEACHERWISHESDIALOG_H
