#include "databasemanager.h"
#include "language.h"
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QSqlRecord>

namespace {
// Наявний файл із таким ім'ям може бути єдиною копією даних після збою, тому його не чіпаємо.
QString freePath(const QString &base)
{
    QString path = base;
    for (int i = 1; QFileInfo::exists(path); ++i)
        path = base + "-" + QString::number(i);
    return path;
}
}

bool DatabaseManager::backupTo(const QString &path, QString &outErrorMessage) {
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(m_dbPath).canonicalFilePath() && QFileInfo::exists(path)) {
        outErrorMessage = Lang::tr("Не можна зберегти копію поверх робочої бази.");
        return false;
    }
    if (QFileInfo::exists(path) && !QFileInfo(path).isWritable()) {
        outErrorMessage = Lang::tr("Файл захищено від запису: ") + path;
        return false;
    }

    const QString tempPath = freePath(path + ".tmp");
    QString escaped = tempPath;
    escaped.replace("'", "''");
    QSqlQuery query(m_db);
    bool created = query.exec(QString("VACUUM INTO '%1';").arg(escaped));
    const QString vacuumError = query.lastError().text();
    if (!created) {
        QFile::remove(tempPath);
        created = QFile::copy(m_dbPath, tempPath);
    }

    if (!created) {
        QFile::remove(tempPath);
        outErrorMessage = Lang::tr("Не вдалося створити копію: ") + vacuumError;
        return false;
    }

    // Стару копію відкладаємо, а не видаляємо, щоб повернути її, якщо записати нову не вдасться.
    const QString previousPath = freePath(path + ".old.tmp");
    const bool hadPrevious = QFile::exists(path);
    const bool replaced = (!hadPrevious || QFile::rename(path, previousPath)) && QFile::rename(tempPath, path);
    if (replaced) {
        QFile::remove(previousPath);
    } else {
        if (QFile::exists(previousPath)) QFile::rename(previousPath, path);
        QFile::remove(tempPath);
        outErrorMessage = Lang::tr("Не вдалося записати файл копії: ") + path;
        return false;
    }
    return true;
}

bool DatabaseManager::isValidBackup(const QString &path) {
    if (!QFileInfo::exists(path)) return false;

    const QList<QPair<QString, QStringList>> required = {
        {"groups", {"id", "name"}},
        {"teachers", {"id", "full_name", "department"}},
        {"classrooms", {"id", "room_number", "capacity"}},
        {"subjects", {"id", "name", "color_hex"}},
        {"bells", {"pair_number", "start_time", "end_time"}},
        {"schedule", {"id", "group_id", "subject_id", "teacher_id", "classroom_id", "day_of_week", "pair_number", "week_type"}}
    };

    const QString connectionName = "smartschedule_backup_check";
    bool valid = false;
    {
        QSqlDatabase check = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        check.setDatabaseName(path);
        if (check.open()) {
            const QStringList tables = check.tables();
            valid = true;
            for (const auto &table : required) {
                const QSqlRecord columns = check.record(table.first);
                valid = valid && tables.contains(table.first);
                for (const QString &column : table.second) {
                    valid = valid && columns.contains(column);
                }
            }
            if (valid) {
                QSqlQuery query(check);
                valid = query.exec("PRAGMA integrity_check;") && query.next() && query.value(0).toString() == "ok";
            }
            check.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return valid;
}

bool DatabaseManager::restoreFrom(const QString &path, QString &outErrorMessage, QString *outPreviousPath) {
    if (outPreviousPath) outPreviousPath->clear();
    if (!QFileInfo::exists(path)) {
        outErrorMessage = Lang::tr("Файл копії не знайдено.");
        return false;
    }
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(m_dbPath).canonicalFilePath()) {
        outErrorMessage = Lang::tr("Оберіть файл, відмінний від поточної бази.");
        return false;
    }

    const QString currentPath = m_dbPath;
    const QString safetyPath = currentPath + ".before-restore";
    const QString incomingPath = freePath(currentPath + ".restore-new");
    const QString previousPath = freePath(currentPath + ".restore-old");

    // Копію готуємо поруч, доки робоча база ще ціла й відкрита.
    if (!QFile::copy(path, incomingPath)) {
        QFile::remove(incomingPath);
        outErrorMessage = Lang::tr("Не вдалося скопіювати файл копії. Поточну базу не змінено.");
        return false;
    }
    QFile::setPermissions(incomingPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    // Після збою поруч із базою лишається журнал; без нього SQLite не поверне дані до цілого стану.
    const QString journalPath = path + "-journal";
    const QString incomingJournal = incomingPath + "-journal";
    QFile::remove(incomingJournal);
    if (QFileInfo::exists(journalPath)) {
        if (!QFile::copy(journalPath, incomingJournal)) {
            QFile::remove(incomingPath);
            outErrorMessage = Lang::tr("Не вдалося скопіювати журнал копії. Поточну базу не змінено.");
            return false;
        }
        QFile::setPermissions(incomingJournal, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // Перевіряємо власну копію, щоб відновлення за журналом не змінило файл користувача.
    const bool valid = isValidBackup(incomingPath);
    QFile::remove(incomingJournal);
    if (!valid) {
        QFile::remove(incomingPath);
        outErrorMessage = Lang::tr("Файл не є коректною копією бази Clashless.");
        return false;
    }

    closeDatabase();

    // Після попередньої невдачі файла бази може не бути; тоді відкладати нічого.
    const bool hadCurrent = QFileInfo::exists(currentPath);
    if (hadCurrent && !QFile::rename(currentPath, previousPath)) {
        QFile::remove(incomingPath);
        outErrorMessage = connectToDatabase(currentPath)
                              ? Lang::tr("Не вдалося замінити файл бази даних. Поточну базу не змінено.")
                              : Lang::tr("Не вдалося замінити файл бази даних і знову відкрити поточну базу.");
        return false;
    }

    if (QFile::rename(incomingPath, currentPath) && connectToDatabase(currentPath)) {
        if (hadCurrent) {
            // Якщо .before-restore зайнятий, попередня база лишається під тимчасовим іменем, і про це треба сказати.
            QFile::remove(safetyPath);
            const bool moved = QFile::rename(previousPath, safetyPath);
            if (outPreviousPath) *outPreviousPath = moved ? safetyPath : previousPath;
        }
        return true;
    }

    closeDatabase();
    QFile::remove(incomingPath);
    QFile::remove(currentPath);
    if (!hadCurrent) {
        outErrorMessage = Lang::tr("Не вдалося відкрити базу з копії, а файла поточної бази немає: ") + currentPath;
    } else if (QFile::rename(previousPath, currentPath) && connectToDatabase(currentPath)) {
        outErrorMessage = Lang::tr("Не вдалося відкрити базу з копії. Повернуто попередню базу.");
    } else {
        outErrorMessage = Lang::tr("Не вдалося відновити базу. Попередні дані збережено у файлі: ")
                          + (QFileInfo::exists(previousPath) ? previousPath : currentPath);
    }
    return false;
}
