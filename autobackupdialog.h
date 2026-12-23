#ifndef AUTOBACKUPDIALOG_H
#define AUTOBACKUPDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include "autobackup.h"

// Щоденні копії: чи створювати, скільки зберігати, і список для відновлення.
class AutoBackupDialog : public QDialog {
    Q_OBJECT

public:
    // lastError - чому сьогоднішньої копії немає; порожньо, якщо все гаразд.
    AutoBackupDialog(const QString &lastError, QWidget *parent = nullptr);

    QString restorePath() const { return m_restorePath; }  // копія, яку вибрано для відновлення

    // Коли робоча база не відкривається: пропонує найновішу справну копію. Повертає true, якщо базу відновлено й відкрито.
    static bool offerRestore();

private slots:
    void saveSettings();
    void onOpenFolderClicked();
    void onRestoreClicked();

private:
    QList<AutoBackup::Copy> m_copies;
    QString m_restorePath;

    QCheckBox *m_enabledCheck;
    QSpinBox *m_keepSpin;
    QTableWidget *m_table;
};

#endif // AUTOBACKUPDIALOG_H
