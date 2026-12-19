#include "mainwindow.h"
#include "databasemanager.h"
#include "theme.h"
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

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);

    if (!DatabaseManager::instance().connectToDatabase(dataDir + "/schedule.db")) {
        Messages::critical(nullptr, "Помилка", "Не вдалося відкрити базу даних. Програма завершується.");
        return -1;
    }

    WeekCycle::rememberSemesterStart();

    MainWindow w;
    w.setWindowTitle(APP_NAME " - Автоматизація розкладу занять");
    w.resize(1080, 720);
    w.show();

    return a.exec();
}
