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

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    UpdateManager *updates() const { return m_updates; }

private slots:
    void onModeChanged();
    void onAddEntryClicked();
    void onDeleteEntryClicked();
    void onCellDoubleClicked(int row, int column);
    void onOpenBellsDialog();
    void onSetSemesterStart();
    void onOpenAboutDialog();
    void onExportPdf();
    void onExportAllGroupsPdf();
    void onExportTable();
    void onExportAllData();
    void onImportSchedule();
    void onPrint();
    void onPrintAllGroups();
    void onShowWorkload();
    void onShowRoomLoad();
    void onShowConflicts();
    void onBackupDatabase();
    void onRestoreDatabase();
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
    EntryPreset presetForCell(int row, int column) const;
    void showGroup(int groupId);
    QString weekFilterTitle() const;
    QString currentHtml() const;
    QStringList allGroupsHtml() const;
    void showPrintPreview(const QStringList &schedules);
    QList<ScheduleRecord> recordsForImport() const;
    bool saveScheduleXlsx(const QString &path, const QList<QStringList> &dataRows, QString &error) const;
    void addReferenceAction(QMenu *menu, const QString &icon, const QString &text, std::function<ReferenceConfig()> makeConfig);

    UpdateManager *m_updates;
    QLabel *m_dateLabel;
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
    QList<ScheduleRecord> m_records;
    int m_lastIds[3] = {0, 0, 0};
    int m_previousMode = 0;
};

#endif // MAINWINDOW_H
