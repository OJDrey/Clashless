#ifndef ADDENTRYDIALOG_H
#define ADDENTRYDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include "messages.h"
#include <QInputDialog>
#include "databasemanager.h"
#include "groupchecklist.h"
#include "subjectcombo.h"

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
    void updateGroups();
    void updateWeekHint();

private:
    QList<ScheduleRecord> plannedRecords(const ScheduleRecord &lesson) const;
    int plannedStudents(bool *allKnown = nullptr) const;

    QList<ScheduleRecord> m_records;  // наявні записи пари, по одному на групу; порожньо для нової
    GroupChecklist *m_groupList;
    QLabel *m_groupsHint;
    QComboBox *m_subgroupCombo;
    QComboBox *m_dayCombo;
    QComboBox *m_pairCombo;
    QComboBox *m_weekTypeCombo;
    QLabel *m_weekHint;
    int m_otherWeeks = 0;  // найбільший тип тижня серед решти пар розкладу
    SubjectCombo *m_subjectCombo;
    QComboBox *m_typeCombo;
    QComboBox *m_teacherCombo;
    QComboBox *m_roomCombo;
    QCheckBox *m_pinCheck;
    QPushButton *m_saveBtn;
    QPushButton *m_cancelBtn;
    QPushButton *m_findRoomBtn;
};

#endif // ADDENTRYDIALOG_H
