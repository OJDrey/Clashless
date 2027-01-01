#ifndef FILEDIALOGS_H
#define FILEDIALOGS_H

#include <QDir>
#include "language.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include "messages.h"

// Вікна вибору файлу. Самі вони відкрилися б у робочій теці програми: у Program Files, куди зберегти не можна,
// або в теці завантажених оновлень. Тому пропонуємо останню вибрану теку, а спершу «Документи».
namespace FileDialogs {

inline constexpr const char *kFolderKey = "lastFolder";

inline QString startFolder(const QSettings &store) {
    const QString saved = store.value(kFolderKey).toString();
    if (!saved.isEmpty() && QFileInfo(saved).isDir()) return saved;
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(documents).isDir() ? documents : QDir::homePath();
}

// Порожній шлях означає, що вибір скасовано.
inline void rememberFolder(QSettings &store, const QString &path) {
    if (path.isEmpty()) return;
    const QFileInfo info(path);
    store.setValue(kFolderKey, info.isDir() ? info.absoluteFilePath() : info.absolutePath());
}

inline QString saveFile(QWidget *parent, const QString &title, const QString &name, const QString &filter, QString *selectedFilter = nullptr) {
    QSettings store("SmartSchedule", "SmartSchedule");
    const QString path = QFileDialog::getSaveFileName(parent, title, QDir(startFolder(store)).filePath(name), filter, selectedFilter);
    rememberFolder(store, path);
    return path;
}

// Розширення за вибраним форматом: вікно може лишити те, що було в запропонованій назві (suggested).
// Інше розширення з переліку filters користувач увів сам, тому воно важливіше за вибраний формат.
inline QString withChosenSuffix(const QString &path, const QString &suggested, const QString &filters, const QString &chosen) {
    static const QRegularExpression pattern("\\*(\\.\\w+)");
    const QString wanted = pattern.match(chosen).captured(1);
    if (wanted.isEmpty() || path.endsWith(wanted, Qt::CaseInsensitive)) return path;
    for (auto it = pattern.globalMatch(filters); it.hasNext();) {
        const QString known = it.next().captured(1);
        if (!path.endsWith(known, Qt::CaseInsensitive)) continue;
        return suggested.endsWith(known, Qt::CaseInsensitive) ? path.chopped(known.size()) + wanted : path;
    }
    return path + wanted;
}

// Файл в одному з кількох форматів: розширення відповідає вибраному.
inline QString saveFileAs(QWidget *parent, const QString &title, const QString &name, const QString &filters) {
    QString chosen;
    const QString picked = saveFile(parent, title, name, filters, &chosen);
    if (picked.isEmpty()) return picked;
    const QString path = withChosenSuffix(picked, name, filters, chosen);
    // Про заміну файлу з цією назвою вікно не питало: назву щойно змінила програма.
    if (path != picked && QFileInfo::exists(path)
        && Messages::question(parent, title, Lang::tr("Файл «%1» уже існує. Замінити його?").arg(QFileInfo(path).fileName())) != QMessageBox::Yes) return QString();
    return path;
}

inline QString openFile(QWidget *parent, const QString &title, const QString &filter) {
    QSettings store("SmartSchedule", "SmartSchedule");
    const QString path = QFileDialog::getOpenFileName(parent, title, startFolder(store), filter);
    rememberFolder(store, path);
    return path;
}

inline QString chooseFolder(QWidget *parent, const QString &title) {
    QSettings store("SmartSchedule", "SmartSchedule");
    const QString path = QFileDialog::getExistingDirectory(parent, title, startFolder(store));
    rememberFolder(store, path);
    return path;
}

} // namespace FileDialogs

#endif // FILEDIALOGS_H
