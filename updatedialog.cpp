#include "updatedialog.h"
#include "language.h"
#include "theme.h"
#include "updateshared.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QVBoxLayout>

UpdateDialog::UpdateDialog(Updater &updater, UpdateSettings &settings, bool canInstall, QWidget *parent)
    : QDialog(parent), m_updater(updater), m_settings(settings), m_canInstall(canInstall) {
    setWindowTitle(Lang::tr("Оновлення"));
    setMinimumWidth(460);

    m_titleLabel = new QLabel(this);
    ThemeManager::setRole(m_titleLabel, "title");
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setOpenExternalLinks(true);
    m_errorLabel = new QLabel(this);
    m_errorLabel->setTextFormat(Qt::PlainText);
    m_errorLabel->setWordWrap(true);
    ThemeManager::setRole(m_errorLabel, "error");
    m_progressBar = new QProgressBar(this);
    m_progressBar->setTextVisible(false);

    m_automaticCheck = new QCheckBox(Lang::tr("Оновлювати програму автоматично"), this);
    m_automaticCheck->setChecked(m_canInstall && m_settings.automatic);
    m_automaticCheck->setEnabled(m_canInstall);
    if (!m_canInstall) m_automaticCheck->setToolTip(Lang::tr("Працює лише для програми, встановленої інсталятором."));

    m_remindLabel = new QLabel(Lang::tr("Нагадати про нову версію:"), this);
    m_remindCombo = new QComboBox(this);
    for (const auto &choice : UpdatePolicy::reminderChoices()) m_remindCombo->addItem(choice.second, choice.first);
    m_remindCombo->setCurrentIndex(m_remindCombo->findData(m_settings.remindDays));

    m_actionBtn = new QPushButton(this);
    ThemeManager::setRole(m_actionBtn, "primary");
    m_actionBtn->setDefault(true);
    m_closeBtn = new QPushButton(this);

    auto *remindLayout = new QHBoxLayout();
    remindLayout->addWidget(m_remindLabel);
    remindLayout->addWidget(m_remindCombo, 1);

    auto *buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(m_actionBtn);
    buttonLayout->addWidget(m_closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(m_titleLabel);
    mainLayout->addWidget(m_statusLabel);
    mainLayout->addWidget(m_errorLabel);
    mainLayout->addWidget(m_progressBar);
    mainLayout->addSpacing(8);
    mainLayout->addWidget(m_automaticCheck);
    mainLayout->addLayout(remindLayout);
    mainLayout->addSpacing(8);
    mainLayout->addLayout(buttonLayout);

    connect(m_actionBtn, &QPushButton::clicked, this, &UpdateDialog::onActionClicked);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_automaticCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.automatic = on;
        refresh();
    });
    connect(m_remindCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_settings.remindDays = m_remindCombo->currentData().toInt();
    });
    connect(&m_updater, &Updater::changed, this, [this] {
        if (m_installWhenReady && m_updater.state() == Updater::State::Ready) accept();
        else refresh();
    });
    connect(&m_updater, &Updater::progress, this, &UpdateDialog::showProgress);

    refresh();
}

void UpdateDialog::refresh() {
    const Updater::State state = m_updater.state();
    const bool found = m_updater.release().isValid();
    const QString current = QCoreApplication::applicationVersion();

    m_titleLabel->setText(found ? Lang::tr("Вийшла нова версія ") + m_updater.release().version.toString() : "Clashless " + current);

    QString status;
    if (found) {
        status = Lang::tr("У вас версія %1. <a href=\"%2\">Що нового</a>").arg(current, RELEASE_PAGE);
        if (m_canInstall) status += Lang::tr("<br>Програма закриється, встановить оновлення й відкриється знову. Windows попросить дозвіл.");
        else status += Lang::tr("<br>Цю копію встановлено без інсталятора, тому нову версію потрібно завантажити з GitHub.");
    } else if (state == Updater::State::Checking) {
        status = Lang::tr("Шукаю нову версію...");
    } else if (state == Updater::State::Latest) {
        status = Lang::tr("У вас найновіша версія.");
    } else {
        status = Lang::tr("Нові версії публікуються на GitHub.");
    }
    m_statusLabel->setText(status);
    m_errorLabel->setText(m_updater.error());
    m_errorLabel->setVisible(!m_updater.error().isEmpty());

    const bool downloading = state == Updater::State::Downloading;
    m_progressBar->setVisible(downloading);
    if (!downloading) m_progressBar->setValue(0);

    m_remindLabel->setEnabled(!m_automaticCheck->isChecked());
    m_remindCombo->setEnabled(!m_automaticCheck->isChecked());

    const bool waiting = downloading && m_installWhenReady;
    if (waiting) m_actionBtn->setText(Lang::tr("Завантажую..."));
    else if (!found) m_actionBtn->setText(Lang::tr("Перевірити зараз"));
    else m_actionBtn->setText(m_canInstall ? Lang::tr("Оновити зараз") : Lang::tr("Завантажити з GitHub"));
    m_actionBtn->setEnabled(state != Updater::State::Checking && !waiting);
    m_closeBtn->setText(found ? Lang::tr("Не зараз") : Lang::tr("Закрити"));
}

void UpdateDialog::showProgress(qint64 received, qint64 total) {
    m_progressBar->setValue(static_cast<int>(received * 100 / total));
}

void UpdateDialog::onActionClicked() {
    if (!m_updater.release().isValid()) {
        m_updater.check();
        return;
    }
    if (!m_canInstall) {
        QDesktopServices::openUrl(QUrl(RELEASE_PAGE));
        reject();
        return;
    }
    if (m_updater.state() == Updater::State::Ready) {
        accept();
        return;
    }
    m_installWhenReady = true;
    m_updater.download();
    refresh();
}
