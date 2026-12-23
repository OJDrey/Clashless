#ifndef CALENDAREXPORTDIALOG_H
#define CALENDAREXPORTDIALOG_H

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include "icalendar.h"
#include "namecombo.h"

// Чий розклад і за який період зберегти у файл .ics: однієї групи чи викладача або всіх, окремими файлами.
class CalendarExportDialog : public QDialog {
    Q_OBJECT

public:
    CalendarExportDialog(ViewMode mode, int entityId, QWidget *parent = nullptr);

private slots:
    void fillEntities();
    void fillSubgroups();
    void updateState();
    void onSaveClicked();

private:
    ViewMode mode() const { return static_cast<ViewMode>(m_modeCombo->currentData().toInt()); }
    QList<ICalendar::Owner> owners() const;
    ICalendar::Result build(const ICalendar::Owner &owner) const;
    bool saveAll(const QList<ICalendar::Owner> &list, const QString &folder);

    StudyCalendar m_calendar;
    QList<BellItem> m_bells;
    QList<GroupItem> m_groups;
    QList<TeacherItem> m_teachers;
    int m_preferredId;
    QComboBox *m_modeCombo;
    NameCombo *m_entityCombo;
    QComboBox *m_subgroupCombo;
    QDateEdit *m_fromEdit;
    QDateEdit *m_toEdit;
    QLabel *m_infoLabel;
    QPushButton *m_saveBtn;
};

#endif // CALENDAREXPORTDIALOG_H
