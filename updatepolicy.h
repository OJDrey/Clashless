#ifndef UPDATEPOLICY_H
#define UPDATEPOLICY_H

#include <QByteArray>
#include "language.h"
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSettings>
#include <QString>
#include <QUrl>
#include <QVersionNumber>

struct ReleaseInfo {
    QVersionNumber version;
    QUrl installer;
    qint64 size = 0;
    QByteArray sha256;  // шістнадцятковий рядок малими літерами

    bool isValid() const { return !version.isNull(); }
};

// Вибір користувача. Зберігається в налаштуваннях, а не в базі: базу відновлюють із копій і переносять.
struct UpdateSettings {
    bool automatic = true;
    int remindDays = 7;
    QDate postponedOn;   // коли користувач востаннє бачив нову версію й відклав її
    QDateTime latestAt;  // коли GitHub востаннє відповів, що новішої версії немає

    static UpdateSettings load(const QSettings &store) {
        UpdateSettings settings;
        settings.automatic = store.value("updates/automatic", settings.automatic).toBool();
        settings.remindDays = store.value("updates/remindDays", settings.remindDays).toInt();
        settings.postponedOn = QDate::fromString(store.value("updates/postponedOn").toString(), Qt::ISODate);
        settings.latestAt = QDateTime::fromString(store.value("updates/latestAt").toString(), Qt::ISODate);
        return settings;
    }

    void save(QSettings &store) const {
        store.setValue("updates/automatic", automatic);
        store.setValue("updates/remindDays", remindDays);
        store.setValue("updates/postponedOn", postponedOn.toString(Qt::ISODate));
        store.setValue("updates/latestAt", latestAt.toString(Qt::ISODate));
    }
};

// Правила оновлення без мережі та вікон, щоб їх можна було перевірити тестами.
namespace UpdatePolicy {

constexpr int kNeverRemind = -1;

inline QList<QPair<int, QString>> reminderChoices() {
    return {{0, Lang::tr("під час наступного запуску")}, {1, Lang::tr("через день")}, {3, Lang::tr("через 3 дні")},
            {7, Lang::tr("через тиждень", "нагадування")}, {30, Lang::tr("через місяць")}, {kNeverRemind, Lang::tr("ніколи")}};
}

// Дата в майбутньому означає, що годинник переводили назад: тоді краще нагадати, ніж мовчати.
inline bool reminderDue(int days, const QDate &postponedOn, const QDate &today) {
    if (days == kNeverRemind) return false;
    return !postponedOn.isValid() || postponedOn > today || postponedOn.addDays(days) <= today;
}

// GitHub дозволяє 60 запитів на годину з однієї адреси, а вона може бути спільною для всього закладу,
// тому після відповіді «версія остання» наступна перевірка буде не раніше ніж за 12 годин.
inline bool checkDue(const QDateTime &latestAt, const QDateTime &now) {
    return !latestAt.isValid() || latestAt > now || latestAt.addSecs(12 * 60 * 60) <= now;
}

enum class StartAction { Nothing, Download, Remind };

// Копію, поставлену не інсталятором, програма не оновить сама, тож про нову версію вона лише нагадує.
inline StartAction startAction(const UpdateSettings &settings, bool installed, const QDateTime &now) {
    if (!checkDue(settings.latestAt, now)) return StartAction::Nothing;
    if (settings.automatic && installed) return StartAction::Download;
    return reminderDue(settings.remindDays, settings.postponedOn, now.date()) ? StartAction::Remind : StartAction::Nothing;
}

enum class Answer { Invalid, Latest, Newer };

// Інсталятор беремо лише тоді, коли відомі його розмір і контрольна сума, а адреса веде на GitHub.
inline Answer parseRelease(const QByteArray &json, const QVersionNumber &current, const QString &downloadRoot, ReleaseInfo &release) {
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    QString tag = object["tag_name"].toString();
    if (tag.startsWith('v')) tag.remove(0, 1);

    qsizetype suffix = 0;
    const QVersionNumber version = QVersionNumber::fromString(tag, &suffix);
    if (version.isNull() || suffix != tag.size()) return Answer::Invalid;
    if (object["draft"].toBool() || object["prerelease"].toBool() || version <= current) return Answer::Latest;

    const QString fileName = QString("Clashless-%1-Windows.exe").arg(version.toString());
    for (const auto &value : object["assets"].toArray()) {
        const QJsonObject asset = value.toObject();
        if (asset["name"].toString() != fileName) continue;

        const QString url = asset["browser_download_url"].toString();
        const QString digest = asset["digest"].toString().toLower();
        const QByteArray sha256 = digest.mid(7).toLatin1();
        const qint64 size = asset["size"].toInteger();
        const bool hashValid = digest.startsWith("sha256:") && sha256.size() == 64 && QByteArray::fromHex(sha256).toHex() == sha256;
        if (!url.startsWith(downloadRoot) || !hashValid || size <= 0) return Answer::Invalid;

        release = {version, QUrl(url), size, sha256};
        return Answer::Newer;
    }
    return Answer::Invalid;
}

// Тека встановленої програми, якщо саме ця копія поставлена інсталятором. Портативну чи зібрану
// власноруч копію інсталятор не оновив би, а поставив би поруч іншу.
inline QString installDir(const QString &uninstallString, const QString &applicationDir) {
    QString path = uninstallString.trimmed();
    if (path.startsWith('"')) path = path.mid(1).section('"', 0, 0);
    if (path.isEmpty()) return QString();

    const QString dir = QFileInfo(QDir::fromNativeSeparators(path)).absolutePath();
    const QString installed = QFileInfo(dir + "/bin").canonicalFilePath();
    return !installed.isEmpty() && installed == QFileInfo(applicationDir).canonicalFilePath() ? dir : QString();
}

}

#endif // UPDATEPOLICY_H
