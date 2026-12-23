#ifndef SCHEDULESITEDIALOG_H
#define SCHEDULESITEDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include "groupchecklist.h"
#include "schedulesite.h"

// Які групи потраплять на сторінку для сайту і як вона називатиметься.
class ScheduleSiteDialog : public QDialog {
    Q_OBJECT

public:
    explicit ScheduleSiteDialog(QWidget *parent = nullptr);

private slots:
    void updateState();
    void onSaveClicked();

private:
    void checkAll(bool checked);

    StudyCalendar m_calendar;
    ScheduleSite::Page m_page;
    QList<ScheduleRecord> m_records;
    QLineEdit *m_titleEdit;
    QCheckBox *m_allCheck;
    GroupChecklist *m_groupList;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

#endif // SCHEDULESITEDIALOG_H
