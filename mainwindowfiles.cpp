// Файл головного вікна з усім, що є в меню «Файл»: експорт, імпорт, друк і копії бази.
#include "mainwindow.h"
#include "language.h"
#include "autobackupdialog.h"
#include "setupwizard.h"
#include "calendarexportdialog.h"
#include "filedialogs.h"
#include "tablefile.h"
#include "reportoutput.h"
#include "schedulehtml.h"
#include "schedulexlsx.h"
#include "schedulesitedialog.h"
#include "scheduleimporter.h"
#include "importscheduledialog.h"
#include <QDir>
#include <QStatusBar>

QString MainWindow::weekFilterTitle() const {
    const int week = m_weekFilterCombo->currentData().toInt();
    return week == 0 ? Lang::tr("Усі тижні (повний розклад)") : weekTypeName(week);
}

QString MainWindow::currentHtml() const {
    return ScheduleHtml::page(viewModeTitle(currentMode()) + " " + m_entityCombo->currentText(),
                              weekFilterTitle(), m_bells, m_records, currentMode(), m_days, m_saturdays);
}

QStringList MainWindow::allGroupsHtml() const {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const int week = m_weekFilterCombo->currentData().toInt();
    const auto bells = db.getBellSchedule();
    const int days = db.studyDays();
    const auto saturdays = db.saturdayPeriod();

    QStringList pages;
    for (const auto &g : db.getGroups()) {
        pages << ScheduleHtml::page(viewModeTitle(ViewMode::Group) + " " + g.name, weekFilterTitle(), bells,
                                    db.getScheduleForGroup(g.id, week), ViewMode::Group, days, saturdays);
    }
    return pages;
}

void MainWindow::onExportPdf() {
    if (!ensureEntitySelected()) return;

    const QString path = FileDialogs::saveFile(this, Lang::tr("Експорт розкладу"), TableFile::safeFileName(m_entityCombo->currentText()) + ".pdf", "PDF (*.pdf)");
    if (path.isEmpty()) return;

    if (ScheduleHtml::savePdf({currentHtml()}, path)) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Розклад успішно збережено у PDF."));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося створити PDF-файл."));
    }
}

void MainWindow::onExportAllGroupsPdf() {
    const QStringList schedules = allGroupsHtml();
    if (!readSucceeded()) return;
    if (schedules.isEmpty()) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Немає жодної групи для експорту."));
        return;
    }

    const QString path = FileDialogs::saveFile(this, Lang::tr("Експорт розкладів усіх груп"), Lang::tr("Розклади_всіх_груп.pdf"), "PDF (*.pdf)");
    if (path.isEmpty()) return;

    if (ScheduleHtml::savePdf(schedules, path)) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Розклади всіх груп збережено в один PDF-файл."));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося створити PDF-файл."));
    }
}

void MainWindow::onExportCalendar() {
    DatabaseManager::instance().clearReadError();
    CalendarExportDialog dlg(currentMode(), currentEntityId(), this);
    if (!readSucceeded()) return;
    dlg.exec();
}

void MainWindow::onExportSite() {
    DatabaseManager::instance().clearReadError();
    ScheduleSiteDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
}

void MainWindow::onPrint() {
    if (!ensureEntitySelected()) return;
    ReportOutput::preview(this, {currentHtml()});
}

void MainWindow::onPrintAllGroups() {
    const QStringList schedules = allGroupsHtml();
    if (!readSucceeded()) return;
    if (schedules.isEmpty()) {
        Messages::information(this, Lang::tr("Друк"), Lang::tr("Немає жодної групи для друку."));
        return;
    }
    ReportOutput::preview(this, schedules);
}

// Імпорт із заміною видаляє всі пари групи, тому для групи зберігаємо повний розклад, а не лише обраний тиждень.
QList<ScheduleRecord> MainWindow::recordsForImport() const {
    return currentMode() == ViewMode::Group ? DatabaseManager::instance().getScheduleForGroup(currentEntityId()) : m_records;
}

bool MainWindow::saveScheduleXlsx(const QString &path, const QList<QStringList> &dataRows, QString &error) const {
    ScheduleXlsx::Book book;
    book.sheets = {{Lang::tr("Розклад"), viewModeTitle(currentMode()) + " " + m_entityCombo->currentText(), weekFilterTitle(), m_records}};
    book.bells = m_bells;
    book.days = m_days;
    book.saturdays = m_saturdays;
    book.mode = currentMode();
    book.filter = m_filterBar->filter();
    book.data = dataRows;
    return ScheduleXlsx::save(book, path, error);
}

void MainWindow::onExportTable() {
    if (!ensureEntitySelected()) return;
    const auto dataRows = ScheduleImporter::toRows(recordsForImport());
    if (!readSucceeded()) return;

    QString selectedFilter;
    QString path = FileDialogs::saveFile(this, Lang::tr("Експорт розкладу"), TableFile::safeFileName(m_entityCombo->currentText()) + ".xlsx", "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QString error;
    bool ok = false;
    if (TableFile::isXlsx(path)) {
        ok = saveScheduleXlsx(path, dataRows, error);
    } else {
        ok = Csv::write(path, dataRows, error);
    }

    if (ok) {
        Messages::information(this, Lang::tr("Експорт"), currentMode() == ViewMode::Group
            ? Lang::tr("Розклад успішно збережено. Файл містить повний розклад групи для зворотного імпорту.")
            : Lang::tr("Розклад успішно збережено. Файл містить лише частину розкладу груп, тому не імпортуйте його із заміною."));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
    }
}

void MainWindow::onExportAllData() {
    DatabaseManager::instance().clearReadError();
    auto &db = DatabaseManager::instance();
    const auto records = db.getAllScheduleRecords();
    ScheduleXlsx::Book book;
    book.bells = db.getBellSchedule();
    book.days = db.studyDays();
    book.saturdays = db.saturdayPeriod();
    book.data = ScheduleImporter::toRows(records);
    for (const auto &g : db.getGroups()) {
        const auto lessons = db.getScheduleForGroup(g.id);
        if (!lessons.isEmpty()) book.sheets << ScheduleXlsx::Sheet{g.name, viewModeTitle(ViewMode::Group) + " " + g.name, Lang::tr("Усі тижні (повний розклад)"), lessons};
    }
    if (!readSucceeded()) return;
    if (records.isEmpty()) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Розклад порожній, експортувати нічого."));
        return;
    }

    QString selectedFilter;
    QString path = FileDialogs::saveFile(this, Lang::tr("Експорт розкладів усіх груп"), Lang::tr("Розклади_всіх_груп.xlsx"), "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QString error;
    if (TableFile::isXlsx(path) ? ScheduleXlsx::save(book, path, error) : Csv::write(path, book.data, error)) {
        Messages::information(this, Lang::tr("Експорт"), Lang::tr("Збережено пар: %1.").arg(records.size()));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
    }
}

void MainWindow::onImportSchedule() {
    ImportScheduleDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        loadEntities(currentEntityId());
    }
}

void MainWindow::onBackupDatabase() {
    const QString defaultName = QString("schedule_backup_%1.db")
                                    .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmm"));
    const QString path = FileDialogs::saveFile(this, Lang::tr("Резервна копія бази даних"), defaultName, Lang::tr("База Clashless (*.db)"));
    if (path.isEmpty()) return;

    QString error;
    if (DatabaseManager::instance().backupTo(path, error)) {
        Messages::information(this, Lang::tr("Резервна копія"), Lang::tr("Копію бази даних успішно збережено."));
    } else {
        Messages::critical(this, Lang::tr("Помилка"), error);
    }
}

void MainWindow::onRestoreDatabase() {
    const QString path = FileDialogs::openFile(this, Lang::tr("Відновлення з копії"), Lang::tr("База Clashless (*.db *.sqlite)"));
    if (!path.isEmpty()) restoreDatabase(path);
}

void MainWindow::onOpenAutoBackups() {
    AutoBackupDialog dlg(m_copyError, this);
    dlg.exec();
    if (dlg.restorePath().isEmpty()) makeDailyCopy();  // копії могли щойно ввімкнути
    else restoreDatabase(dlg.restorePath());
}

void MainWindow::onStartOver() {
    DatabaseManager::instance().clearReadError();
    SetupWizard dlg(SetupWizard::Mode::StartOver, this);
    if (!readSucceeded() || dlg.exec() != QDialog::Accepted) return;
    std::fill(std::begin(m_lastIds), std::end(m_lastIds), 0);
    loadEntities();
}

void MainWindow::makeDailyCopy() {
    m_copyDay = QDate::currentDate();
    m_copyError.clear();
    const auto settings = AutoBackup::Settings::load(QSettings("SmartSchedule", "SmartSchedule"));
    if (!settings.enabled) return;
    if (AutoBackup::run(AutoBackup::folder(), settings.keep, m_copyDay, m_copyError) == AutoBackup::Result::Failed) {
        statusBar()->showMessage(Lang::tr("Автоматичну копію бази не створено. Причина: Файл → Автоматичні копії."));
    }
}

void MainWindow::restoreDatabase(const QString &path) {
    const QString warning = Lang::tr("Усі поточні дані буде замінено даними з копії.") + kNewLine
                            + Lang::tr("Поточну базу буде збережено поруч в окремому файлі.")
                            + kNewLine + kNewLine + Lang::tr("Продовжити?");
    if (Messages::warning(this, Lang::tr("Підтвердження відновлення"), warning,
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString error;
    QString previousPath;
    const bool ok = DatabaseManager::instance().restoreFrom(path, error, &previousPath);
    loadEntities(currentEntityId());

    if (ok) {
        QString text = Lang::tr("Базу даних успішно відновлено.");
        if (!previousPath.isEmpty()) text += QString(kNewLine) + Lang::tr("Попередню базу збережено у файлі: ") + QDir::toNativeSeparators(previousPath);
        Messages::information(this, Lang::tr("Відновлення"), text);
    } else {
        Messages::critical(this, Lang::tr("Помилка"), error);
    }
}
