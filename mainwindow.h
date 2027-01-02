#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QComboBox>
#include <QPushButton>
#include <QCheckBox>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include "messages.h"
#include <QInputDialog>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QDate>
#include <QDateTime>
#include <QTimer>
#include <functional>
#include "databasemanager.h"
#include "addentrydialog.h"
#include "bellsdialog.h"
#include "referencedialog.h"
#include "schedulegrid.h"
#include "filterbar.h"
#include "updatemanager.h"
#include "userguide.h"
#include <QPointer>

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    UpdateManager *updates() const { return m_updates; }
    void makeDailyCopy();  // автоматична копія бази; далі програма повторює її щодня сама

private slots:
    void onModeChanged();
    void onAddEntryClicked();
    void onDeleteEntryClicked();
    void onCellDoubleClicked(int row, int column);
    void onLessonPicked(int recordId);
    void onLessonDropped(int recordId, int day, int pair);
    void onUndo();
    void onRedo();
    void onTogglePin();
    void showLessonMenu(const QPoint &pos);
    void onOpenBellsDialog();
    void onOpenGroupSubjects();
    void onOpenPlan();
    void onGenerateSchedule();
    void onOpenSubstitutions();
    void onOpenLessonChanges();
    void onOpenWeek();
    void onSetSemester();
    void onSetDaysOff();
    void onSetSaturdays();
    void onOpenUserGuide();
    void onOpenAboutDialog();
    void onExportPdf();
    void onExportAllGroupsPdf();
    void onExportTable();
    void onExportAllData();
    void onExportCalendar();
    void onExportSite();
    void onImportSchedule();
    void onPrint();
    void onPrintAllGroups();
    void onShowWorkload();
    void onShowRoomLoad();
    void onShowConflicts();
    void onBackupDatabase();
    void onRestoreDatabase();
    void onOpenAutoBackups();
    void onStartOver();
    void refreshScheduleTable();
    void updateCurrentWeekInfo();

private:
    void setupUi();
    void setupMenus();
    void loadEntities(int preferredId = 0);
    void showSchedule();
    bool ensureEntitySelected();
    bool readSucceeded();
    ViewMode currentMode() const;
    int currentEntityId() const;
    int pickRecordId(int row, int column, const QString &title, const QString &prompt);
    void openEntryDialog(int recordId, const EntryPreset &preset);
    void deleteLesson(int recordId);
    void togglePin(int recordId);
    void substituteTeacher(int recordId);
    void changeLessonOnce(int recordId);
    EntryPreset presetForCell(int row, int column) const;
    void showGroup(int groupId);
    void afterUndo(UndoLog::Result result, const QString &message, const QString &error);
    void updateUndoActions();
    void announceChange();
    void restoreDatabase(const QString &path);
    QString weekFilterTitle() const;
    QString currentHtml() const;
    QStringList allGroupsHtml() const;
    QList<ScheduleRecord> recordsForImport() const;
    bool saveScheduleXlsx(const QString &path, const QList<QStringList> &dataRows, QString &error) const;
    void addReferenceAction(QMenu *menu, const QString &icon, const QString &text, std::function<ReferenceConfig()> makeConfig);
    void addTypesAction(QMenu *menu, const QString &key, const QString &text, const QString &offMessage, bool (DatabaseManager::*enabled)());

    UpdateManager *m_updates;
    QPointer<UserGuideWindow> m_userGuide;
    QAction *m_undoAction;
    QAction *m_redoAction;
    QLabel *m_dateLabel;
    QLabel *m_breakLabel;  // чому сьогодні немає пар
    QLabel *m_weekCaption;
    QPushButton *m_datesBtn;
    QLabel *m_weekLabels[4];
    QLabel *m_readErrorLabel;
    QComboBox *m_modeCombo;
    QLabel *m_entityLabel;
    QComboBox *m_entityCombo;
    QComboBox *m_weekFilterCombo;
    QCheckBox *m_windowsCheck;
    QLabel *m_windowsLabel;
    QPushButton *m_addBtn;
    QPushButton *m_deleteBtn;
    FilterBar *m_filterBar;
    ScheduleGrid *m_grid;

    QList<BellItem> m_bells;
    int m_days = WeekDays;
    SaturdayPeriod m_saturdays;
    StudyBreaks m_breaks;
    QList<ScheduleRecord> m_records;
    int m_lastIds[3] = {0, 0, 0};
    int m_previousMode = 0;
    QDate m_copyDay;      // коли востаннє перевіряли, чи потрібна копія
    QString m_copyError;  // чому її не створено
};

#endif // MAINWINDOW_H
