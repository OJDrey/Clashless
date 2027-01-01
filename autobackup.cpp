#include "autobackup.h"
#include "language.h"
#include "databasemanager.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

namespace {
const QString kPrefix = "schedule-auto-";
const QString kSuffix = ".db";

bool sameContent(const QString &first, const QString &second) {
    QFile a(first), b(second);
    return a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly) && a.size() == b.size() && a.readAll() == b.readAll();
}
}

QString AutoBackup::folder() {
    return QFileInfo(DatabaseManager::instance().path()).absoluteDir().filePath("backups");
}

QList<AutoBackup::Copy> AutoBackup::copies(const QString &folder) {
    QList<Copy> list;
    for (const QFileInfo &file : QDir(folder).entryInfoList({kPrefix + "*" + kSuffix}, QDir::Files)) {
        const QDate date = QDate::fromString(file.fileName().mid(kPrefix.size()).chopped(kSuffix.size()), Qt::ISODate);
        // Точна назва: файл «schedule-auto-2026-12-23 потрібна.db» користувач назвав сам.
        if (date.isValid() && file.fileName() == kPrefix + date.toString(Qt::ISODate) + kSuffix) list << Copy{file.absoluteFilePath(), date, file.size()};
    }
    std::sort(list.begin(), list.end(), [](const Copy &a, const Copy &b) { return a.date > b.date; });
    return list;
}

AutoBackup::Result AutoBackup::run(const QString &folder, int keep, const QDate &today, QString &outErrorMessage) {
    const auto previous = copies(folder);
    if (std::any_of(previous.cbegin(), previous.cend(), [&today](const Copy &copy) { return copy.date == today; })) return Result::NotNeeded;

    if (!QDir().mkpath(folder)) {
        outErrorMessage = Lang::tr("Не вдалося створити теку: ") + QDir::toNativeSeparators(folder);
        return Result::Failed;
    }
    auto &db = DatabaseManager::instance();
    const QString path = QDir(folder).filePath(kPrefix + today.toString(Qt::ISODate) + kSuffix);
    if (!db.backupTo(path, outErrorMessage)) return Result::Failed;
    // Копія пошкодженої бази не повинна витіснити справних.
    if (!db.isValidBackup(path)) {
        QFile::remove(path);
        outErrorMessage = Lang::tr("Копія не пройшла перевірку: можливо, базу пошкоджено. Попередні копії лишилися.");
        return Result::Failed;
    }
    if (!previous.isEmpty() && sameContent(path, previous.first().path)) {
        QFile::remove(path);
        return Result::NotNeeded;
    }
    for (qsizetype i = qMax(1, keep) - 1; i < previous.size(); ++i) QFile::remove(previous[i].path);
    return Result::Created;
}
