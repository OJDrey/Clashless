#ifndef AUTOBACKUP_H
#define AUTOBACKUP_H

#include <QDate>
#include <QList>
#include <QSettings>
#include <QString>

// Щоденні копії бази. Лежать у теці backups поруч із базою; чужих файлів у ній програма не чіпає.
namespace AutoBackup {

inline constexpr int kMaxKeep = 100;

// Вибір користувача. Зберігається в налаштуваннях, а не в базі: відновлення з копії не повинно його змінювати.
struct Settings {
    bool enabled = true;
    int keep = 10;  // скільки останніх копій лишається

    static Settings load(const QSettings &store) {
        Settings settings;
        settings.enabled = store.value("autoBackup/enabled", settings.enabled).toBool();
        settings.keep = qBound(1, store.value("autoBackup/keep", settings.keep).toInt(), kMaxKeep);
        return settings;
    }

    void save(QSettings &store) const {
        store.setValue("autoBackup/enabled", enabled);
        store.setValue("autoBackup/keep", keep);
    }
};

struct Copy {
    QString path;
    QDate date;
    qint64 size = 0;
};

enum class Result { Created, NotNeeded, Failed };

QString folder();  // для відкритої бази
QList<Copy> copies(const QString &folder);  // від найновішої
// Одна копія на день, і лише якщо дані змінилися: однакові копії витіснили б ті, до яких варто повернутися.
Result run(const QString &folder, int keep, const QDate &today, QString &outErrorMessage);
// Окрема копія перед заміною всіх даних. Її назва інша, тому щоденні копії її не витісняють.
bool saveBeforeReset(const QString &folder, QString &outPath, QString &outErrorMessage);

}

#endif // AUTOBACKUP_H
