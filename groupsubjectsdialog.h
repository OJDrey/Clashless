#ifndef GROUPSUBJECTSDIALOG_H
#define GROUPSUBJECTSDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include "databasemanager.h"
#include "namecombo.h"

// Які предмети має вивчати кожна група. Предмети з навчального плану позначено завжди.
class GroupSubjectsDialog : public QDialog {
    Q_OBJECT

public:
    explicit GroupSubjectsDialog(int groupId, QWidget *parent = nullptr);

    // Повертає true, якщо списки змінено.
    static bool showFor(int groupId, QWidget *parent);

private slots:
    void showGroup();
    void onSaveClicked();

private:
    using Pairs = QHash<int, QHash<int, int>>;  // група, предмет: скільки пар на чотири тижні

    int currentGroup() const { return m_groupCombo->currentData().toInt(); }
    void updateSummary();

    QList<SubjectItem> m_subjects;
    GroupSubjects m_saved;
    GroupSubjects m_marked;  // разом зі змінами в цьому вікні
    Pairs m_planned;
    Pairs m_placed;
    NameCombo *m_groupCombo;
    QTableWidget *m_table;
    QLabel *m_summaryLabel;
    QPushButton *m_saveBtn;
    bool m_rowPressed = false;
};

#endif // GROUPSUBJECTSDIALOG_H
