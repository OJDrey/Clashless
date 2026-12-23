#ifndef FILEDIALOGS_H
#define FILEDIALOGS_H

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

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
