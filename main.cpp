#include "mainwindow.h"
#include "autobackupdialog.h"
#include "databasemanager.h"
#include "theme.h"
#include "updateshared.h"
#include "version.h"
#include "weekcycle.h"
#include <QApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QStandardPaths>
#include <QTranslator>
#include "messages.h"

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    // Стара назва програми визначає теку з базою; зміна назви тут відкрила б порожню базу.
    a.setApplicationName("SmartSchedule");
    a.setApplicationVersion(APP_VERSION);
    // Українські написи на стандартних кнопках і вікнах Qt.
    QTranslator translator;
    if (translator.load("qt_uk", QLibraryInfo::path(QLibraryInfo::TranslationsPath))) a.installTranslator(&translator);

    ThemeManager::apply(ThemeManager::saved());

#ifdef Q_OS_WIN
    if (isMutexHeld(kUpdatingMutex)) {
        Messages::information(nullptr, "Оновлення", "Зараз встановлюється нова версія Clashless. Відкрийте програму за хвилину.");
        return 0;
    }
    // Існує, доки працює хоч одне вікно програми: за ним інсталятор бачить, що її файли зайняті.
    CreateMutexW(nullptr, FALSE, kRunningMutex);
#endif

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);

    if (!DatabaseManager::instance().connectToDatabase(dataDir + "/schedule.db") && !AutoBackupDialog::offerRestore()) {
        Messages::critical(nullptr, "Помилка", "Не вдалося відкрити базу даних. Програма завершується.");
        return -1;
    }

    WeekCycle::rememberSemesterStart();

    MainWindow w;
    w.setWindowTitle(APP_NAME " - Автоматизація розкладу занять");
    w.resize(1080, 720);
    w.show();
    w.makeDailyCopy();
    w.updates()->start();

    const int result = a.exec();
    w.updates()->installOnExit();
    return result;
}
