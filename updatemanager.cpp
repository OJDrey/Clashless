#include "updatemanager.h"
#include "language.h"
#include "databasemanager.h"
#include "messages.h"
#include "theme.h"
#include "updatedialog.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QStandardPaths>
#include <QTimer>

UpdateManager::UpdateManager(const Updater::Source &source, QWidget *window)
    : QObject(window),
      m_window(window),
      m_updater(source, QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/update"),
      m_settings(UpdateSettings::load(QSettings("SmartSchedule", "SmartSchedule"))),
      m_installDir(Updater::installDir()) {
    m_bar = new QFrame(window);
    ThemeManager::setRole(m_bar, "notice");
    m_barLabel = new QLabel(m_bar);
    auto *installBtn = new QPushButton(Lang::tr("Оновити зараз"), m_bar);
    auto *hideBtn = new QPushButton(Lang::tr("Сховати"), m_bar);
    auto *layout = new QHBoxLayout(m_bar);
    layout->setContentsMargins(12, 8, 8, 8);
    layout->addWidget(m_barLabel, 1);
    layout->addWidget(installBtn);
    layout->addWidget(hideBtn);
    m_bar->hide();

    connect(installBtn, &QPushButton::clicked, this, &UpdateManager::installNow);
    connect(hideBtn, &QPushButton::clicked, m_bar, &QWidget::hide);
    connect(&m_updater, &Updater::changed, this, &UpdateManager::onChanged);
    // Коли Windows вимикається, запускати інсталятор не можна: його обірвуть на півдорозі.
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { m_sessionEnding = true; }, Qt::DirectConnection);
}

void UpdateManager::saveSettings() const {
    QSettings store("SmartSchedule", "SmartSchedule");
    m_settings.save(store);
}

void UpdateManager::start() {
    const auto action = UpdatePolicy::startAction(m_settings, !m_installDir.isEmpty(), QDateTime::currentDateTime());
    if (action == UpdatePolicy::StartAction::Nothing) return;
    m_remindAtStart = action == UpdatePolicy::StartAction::Remind;
    m_updater.check();
}

void UpdateManager::onChanged() {
    switch (m_updater.state()) {
    case Updater::State::Latest:
        m_settings.latestAt = QDateTime::currentDateTime();
        saveSettings();
        break;
    case Updater::State::Available:
        // Після невдалого завантаження нову спробу робить користувач або наступний запуск програми.
        if (!m_updater.error().isEmpty()) break;
        if (isAutomatic()) m_updater.download();
        else if (m_remindAtStart) QTimer::singleShot(0, this, &UpdateManager::remind);
        break;
    default:
        break;
    }
    refreshBar();
}

void UpdateManager::remind() {
    if (!m_remindAtStart) return;
    // Користувач уже щось редагує: нагадаємо, коли він закриє своє вікно.
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) {
        QTimer::singleShot(3000, this, &UpdateManager::remind);
        return;
    }
    openDialog();
}

void UpdateManager::openDialog() {
    if (m_dialogOpen) return;
    m_dialogOpen = true;
    // Користувач уже бачить нову версію, тож нагадувати про неї ще раз не треба.
    m_remindAtStart = false;
    UpdateDialog dialog(m_updater, m_settings, !m_installDir.isEmpty(), m_window);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    m_dialogOpen = false;

    if (m_updater.release().isValid()) m_settings.postponedOn = QDate::currentDate();
    saveSettings();
    if (accepted) {
        installNow();
        return;
    }

    if (!isAutomatic()) m_updater.cancelDownload();
    else m_updater.download();
    refreshBar();
}

void UpdateManager::refreshBar() {
    const bool ready = m_updater.state() == Updater::State::Ready && isAutomatic() && !m_dialogOpen;
    if (ready) {
        const QString version = m_updater.release().version.toString();
        m_barLabel->setText(m_updater.wasAttempted()
            ? Lang::tr("Clashless %1 завантажено, але ще не встановлено.").arg(version)
            : Lang::tr("Clashless %1 завантажено й встановиться, коли ви закриєте програму. Windows попросить дозвіл.").arg(version));
    }
    m_bar->setVisible(ready);
}

bool UpdateManager::install(bool restart, QString &error) {
    const QString copy = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/schedule-before-update.db";
    if (!DatabaseManager::instance().backupTo(copy, error)) {
        error = Lang::tr("Оновлення не встановлено, бо не вдалося зберегти копію бази. ") + error;
        return false;
    }
    return m_updater.startInstaller(m_installDir, restart, error);
}

void UpdateManager::installNow() {
    QString error;
    if (!install(true, error)) {
        Messages::critical(m_window, Lang::tr("Помилка"), error);
        return;
    }
    m_installing = true;
    QApplication::quit();
}

void UpdateManager::installOnExit() {
    if (m_installing || m_sessionEnding || !isAutomatic()) return;
    if (m_updater.state() != Updater::State::Ready || m_updater.wasAttempted()) return;
    QString error;
    if (!install(false, error)) Messages::warning(nullptr, Lang::tr("Оновлення"), error);
}
