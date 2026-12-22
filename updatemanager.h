#ifndef UPDATEMANAGER_H
#define UPDATEMANAGER_H

#include <QFrame>
#include <QLabel>
#include "updater.h"

// Вирішує, коли шукати нову версію, завантажувати її, нагадувати про неї та встановлювати.
class UpdateManager : public QObject {
    Q_OBJECT

public:
    UpdateManager(const Updater::Source &source, QWidget *window);

    // Смуга над розкладом із повідомленням про завантажене оновлення.
    QWidget *bar() const { return m_bar; }

    // Викликається, коли головне вікно вже відкрите: нагадування не затримує запуск.
    void start();
    void openDialog();
    // Викликається після закриття головного вікна, доки база ще відкрита.
    void installOnExit();

private:
    void onChanged();
    void remind();
    void refreshBar();
    void installNow();
    bool install(bool restart, QString &error);
    bool isAutomatic() const { return m_settings.automatic && !m_installDir.isEmpty(); }
    void saveSettings() const;

    QWidget *m_window;
    Updater m_updater;
    UpdateSettings m_settings;
    QString m_installDir;
    bool m_remindAtStart = false;
    bool m_dialogOpen = false;
    bool m_installing = false;
    bool m_sessionEnding = false;

    QFrame *m_bar;
    QLabel *m_barLabel;
};

#endif // UPDATEMANAGER_H
