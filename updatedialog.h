#ifndef UPDATEDIALOG_H
#define UPDATEDIALOG_H

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include "updater.h"

// Вікно оновлення: налаштування, перевірка вручну й нагадування під час запуску програми.
// Закривається з Accepted, коли інсталятор завантажено й користувач погодився його запустити.
class UpdateDialog : public QDialog {
    Q_OBJECT

public:
    UpdateDialog(Updater &updater, UpdateSettings &settings, bool canInstall, QWidget *parent = nullptr);

private:
    void refresh();
    void onActionClicked();
    void showProgress(qint64 received, qint64 total);

    Updater &m_updater;
    UpdateSettings &m_settings;
    const bool m_canInstall;
    bool m_installWhenReady = false;

    QLabel *m_titleLabel;
    QLabel *m_statusLabel;
    QLabel *m_errorLabel;
    QProgressBar *m_progressBar;
    QCheckBox *m_automaticCheck;
    QLabel *m_remindLabel;
    QComboBox *m_remindCombo;
    QPushButton *m_actionBtn;
    QPushButton *m_closeBtn;
};

#endif // UPDATEDIALOG_H
