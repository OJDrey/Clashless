#include "autobackupdialog.h"
#include "language.h"
#include "databasemanager.h"
#include "lineicon.h"
#include "messages.h"
#include "theme.h"
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const QString kDateFormat = "dd.MM.yyyy";
}

AutoBackupDialog::AutoBackupDialog(const QString &lastError, QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Автоматичні копії"));
    resize(560, 440);

    const auto settings = AutoBackup::Settings::load(QSettings("SmartSchedule", "SmartSchedule"));
    m_copies = AutoBackup::copies(AutoBackup::folder());

    m_enabledCheck = new QCheckBox(Lang::tr("Щодня зберігати копію бази"), this);
    m_enabledCheck->setChecked(settings.enabled);
    m_keepSpin = new QSpinBox(this);
    m_keepSpin->setRange(1, AutoBackup::kMaxKeep);
    m_keepSpin->setValue(settings.keep);
    m_keepSpin->setEnabled(settings.enabled);
    auto *keepLayout = new QHBoxLayout();
    keepLayout->addWidget(new QLabel(Lang::tr("Скільки останніх копій зберігати:"), this));
    keepLayout->addWidget(m_keepSpin);
    keepLayout->addStretch(1);

    auto *hint = new QLabel(Lang::tr("Копія створюється під час першого запуску за день, якщо дані змінилися. Копії лежать на цьому ж комп'ютері, "
                            "тому на випадок поломки диска зберігайте ще й резервну копію в іншому місці."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    auto *errorLabel = new QLabel(Lang::tr("Сьогоднішню копію не створено. ") + lastError, this);
    errorLabel->setTextFormat(Qt::PlainText);
    errorLabel->setWordWrap(true);
    errorLabel->setVisible(!lastError.isEmpty());
    ThemeManager::setRole(errorLabel, "error");

    m_table = new QTableWidget(static_cast<int>(m_copies.size()), 2, this);
    m_table->setHorizontalHeaderLabels({Lang::tr("Дата копії"), Lang::tr("Розмір")});
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    const QLocale locale = Lang::locale();
    for (int row = 0; row < m_copies.size(); ++row) {
        m_table->setItem(row, 0, new QTableWidgetItem(locale.toString(m_copies[row].date, "dd.MM.yyyy, dddd")));
        m_table->setItem(row, 1, new QTableWidgetItem(locale.formattedDataSize(m_copies[row].size, m_copies[row].size < 1024 * 1024 ? 0 : 1, QLocale::DataSizeTraditionalFormat)));
    }
    auto *emptyLabel = new QLabel(Lang::tr("Копій ще немає."), this);
    emptyLabel->setVisible(m_copies.isEmpty());

    auto *folderBtn = new QPushButton(LineIcon::get("folder"), Lang::tr("Відкрити теку"), this);
    folderBtn->setEnabled(QDir(AutoBackup::folder()).exists());
    folderBtn->setAutoDefault(false);
    auto *restoreBtn = new QPushButton(LineIcon::get("restore"), Lang::tr("Відновити вибрану..."), this);
    restoreBtn->setEnabled(!m_copies.isEmpty());
    restoreBtn->setAutoDefault(false);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    closeBtn->setDefault(true);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(restoreBtn);
    bottomLayout->addWidget(folderBtn);
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(closeBtn);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_enabledCheck);
    layout->addLayout(keepLayout);
    layout->addWidget(hint);
    layout->addWidget(errorLabel);
    layout->addWidget(emptyLabel);
    layout->addWidget(m_table, 1);
    layout->addLayout(bottomLayout);
    if (!m_copies.isEmpty()) m_table->selectRow(0);

    connect(m_enabledCheck, &QCheckBox::toggled, this, &AutoBackupDialog::saveSettings);
    connect(m_keepSpin, &QSpinBox::valueChanged, this, &AutoBackupDialog::saveSettings);
    connect(folderBtn, &QPushButton::clicked, this, &AutoBackupDialog::onOpenFolderClicked);
    connect(restoreBtn, &QPushButton::clicked, this, &AutoBackupDialog::onRestoreClicked);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &AutoBackupDialog::onRestoreClicked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void AutoBackupDialog::saveSettings() {
    m_keepSpin->setEnabled(m_enabledCheck->isChecked());
    QSettings store("SmartSchedule", "SmartSchedule");
    AutoBackup::Settings{m_enabledCheck->isChecked(), m_keepSpin->value()}.save(store);
}

void AutoBackupDialog::onOpenFolderClicked() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(AutoBackup::folder()));
}

void AutoBackupDialog::onRestoreClicked() {
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_copies.size()) {
        Messages::information(this, Lang::tr("Відновлення"), Lang::tr("Оберіть копію у списку."));
        return;
    }
    m_restorePath = m_copies[row].path;
    accept();
}

bool AutoBackupDialog::offerRestore() {
    auto &db = DatabaseManager::instance();
    const auto copies = AutoBackup::copies(AutoBackup::folder());
    // Той самий збій диска міг зіпсувати й останні копії, тому шукаємо найновішу справну.
    const auto copy = std::find_if(copies.cbegin(), copies.cend(), [&db](const AutoBackup::Copy &c) { return db.isValidBackup(c.path); });
    if (copy == copies.cend()) return false;

    const QString question = Lang::tr("Не вдалося відкрити базу даних. Можливо, файл пошкоджено або його зайняла інша програма.") + kNewLine + kNewLine
                             + Lang::tr("Є автоматична копія за %1. Відновити дані з неї? Теперішній файл бази залишиться поруч.")
                                   .arg(copy->date.toString(kDateFormat));
    if (Messages::warning(nullptr, Lang::tr("Помилка"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return false;

    QString error;
    if (db.restoreFrom(copy->path, error)) return true;
    Messages::critical(nullptr, Lang::tr("Помилка"), error);
    return false;
}
