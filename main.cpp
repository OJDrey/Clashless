#include "mainwindow.h"
#include "language.h"
#include "autobackupdialog.h"
#include "databasemanager.h"
#include "setupwizard.h"
#include "theme.h"
#include "updateshared.h"
#include "version.h"
#include "weekcycle.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <memory>
#include "messages.h"

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    // Стара назва програми визначає теку з базою; зміна назви тут відкрила б порожню базу.
    a.setApplicationName("SmartSchedule");
    a.setApplicationVersion(APP_VERSION);

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString language = Lang::initial(Lang::saved(), QFile::exists(dataDir + "/schedule.db"), QLocale::system());
    // Записуємо й перший вибір: під час наступного запуску база вже існуватиме.
    if (Lang::saved() != language) Lang::save(language);
    Lang::use(language);

    ThemeManager::apply(ThemeManager::saved());

#ifdef Q_OS_WIN
    if (isMutexHeld(kUpdatingMutex)) {
        Messages::information(nullptr, Lang::tr("Оновлення"), Lang::tr("Зараз встановлюється нова версія Clashless. Відкрийте програму за хвилину."));
        return 0;
    }
    // Існує, доки працює хоч одне вікно програми: за ним інсталятор бачить, що її файли зайняті.
    CreateMutexW(nullptr, FALSE, kRunningMutex);
#endif

    QDir().mkpath(dataDir);

    if (!DatabaseManager::instance().connectToDatabase(dataDir + "/schedule.db") && !AutoBackupDialog::offerRestore()) {
        Messages::critical(nullptr, Lang::tr("Помилка"), Lang::tr("Не вдалося відкрити базу даних. Програма завершується."));
        return -1;
    }

    WeekCycle::rememberSemesterStart();
    SetupWizard::showOnFirstRun();  // до головного вікна: воно вже буде вибраною мовою і з даними

    std::unique_ptr<MainWindow> window;
    int result = 0;
    do {
        // Після зміни мови нове вікно стає на місце попереднього, яке зникає вже під ним.
        auto next = std::make_unique<MainWindow>();
        next->setWindowTitle(APP_NAME " - " + Lang::tr("Автоматизація розкладу занять"));
        next->resize(1080, 720);
        if (window) next->restoreGeometry(window->saveGeometry());
        next->show();
        window = std::move(next);
        window->makeDailyCopy();
        window->updates()->start();
        result = a.exec();
    } while (result == Lang::ChangedExitCode);
    window->updates()->installOnExit();
    return result;
}
