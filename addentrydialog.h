#ifndef ADDENTRYDIALOG_H
#define ADDENTRYDIALOG_H

#include <QDialog>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include "messages.h"
#include <QInputDialog>
#include "databasemanager.h"

struct EntryPreset {
    int day = 0;
    int pair = 0;
    int weekType = 0;
    int subgroup = 0;
    int teacherId = 0;
    int classroomId = 0;
};

class AddEntryDialog : public QDialog {
    Q_OBJECT

public:
    explicit AddEntryDialog(int groupId, QWidget *parent = nullptr, int editRecordId = 0,
                            const EntryPreset &preset = EntryPreset());

private slots:
    void onSaveClicked();
    void onFindRoomClicked();
    void updateGroupsHint();

private:
    QList<int> checkedGroups() const;
    QList<ScheduleRecord> plannedRecords(const ScheduleRecord &lesson) const;
    int plannedStudents(bool *allKnown = nullptr) const;

    QList<ScheduleRecord> m_records;  // наявні записи пари, по одному на групу; порожньо для нової
    QListWidget *m_groupList;
    QLabel *m_groupsHint;
    bool m_rowPressed = false;
    QComboBox *m_subgroupCombo;
    QComboBox *m_dayCombo;
    QComboBox *m_pairCombo;
    QComboBox *m_weekTypeCombo;
    QComboBox *m_subjectCombo;
    QComboBox *m_teacherCombo;
    QComboBox *m_roomCombo;
    QPushButton *m_saveBtn;
    QPushButton *m_cancelBtn;
    QPushButton *m_findRoomBtn;
};

#endif // ADDENTRYDIALOG_H
