#ifndef PLANDIALOG_H
#define PLANDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include "databasemanager.h"
#include "namecombo.h"

// Навчальний план: скільки пар кожного предмета потрібно групам і скільки з них уже є в розкладі.
class PlanDialog : public QDialog {
    Q_OBJECT

public:
    explicit PlanDialog(QWidget *parent = nullptr);

private slots:
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onTakeClicked();
    void onImportClicked();
    void onExportClicked();
    void onGenerateClicked();
    void showPlan();

private:
    void reload();
    void selectItem(int id);
    const PlanItem *currentItem() const;
    int missingSubject(const QList<int> &groupIds) const;

    QList<PlanItem> m_plan;
    QList<SubjectItem> m_subjects;
    GroupSubjects m_missing;   // предмети груп, яких у плані ще немає
    QHash<int, int> m_placed;  // за рядком плану: скільки пар на чотири тижні вже є в розкладі
    NameCombo *m_groupCombo;
    QTableWidget *m_tableWidget;
    QLabel *m_summaryLabel;
    QLabel *m_missingLabel;
    QPushButton *m_generateBtn;
};

#endif // PLANDIALOG_H
