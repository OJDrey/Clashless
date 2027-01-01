#include "updater.h"
#include "language.h"
#include "updateshared.h"
#include <QCoreApplication>
#include <QProcess>
#include <QSettings>

namespace {
const char *const kHelperName = "ClashlessUpdate.exe";

QString networkMessage(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 403 || status == 429) return Lang::tr("GitHub тимчасово обмежив кількість перевірок. Спробуйте за годину.");
    if (status >= 400) return Lang::tr("GitHub відповів помилкою %1. Спробуйте пізніше.").arg(status);
    return Lang::tr("Не вдалося отримати дані з GitHub. Перевірте інтернет і спробуйте ще раз.");
}

QByteArray fileHash(const QString &path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return QByteArray();
    return hash.result().toHex();
}
}

// Файл update.json додають до кожного випуску. На нього, на відміну від API, не діє обмеження в 60 запитів на годину.
// API лишається на випадок, коли файлу немає. Там номер репозиторію, а не назва: він не зміниться після перейменування.
Updater::Source Updater::gitHub() {
    return {QUrl(RELEASE_PAGE "/download/update.json"), "https://github.com/",
            QUrl("https://api.github.com/repositories/1426199042/releases/latest")};
}

Updater::Updater(const Source &source, const QString &cacheDir, QObject *parent)
    : QObject(parent), m_source(source), m_cacheDir(cacheDir) {}

void Updater::setState(State state, const QString &error) {
    m_state = state;
    m_error = error;
    emit changed();
}

QNetworkReply *Updater::get(const QUrl &url, int timeout) {
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Clashless/" + QCoreApplication::applicationVersion());
    request.setTransferTimeout(timeout);
    return m_network.get(request);
}

void Updater::check() {
    if (m_state == State::Checking || m_state == State::Downloading) return;
    requestRelease(m_source.latestRelease, m_source.fallback);
    setState(State::Checking);
}

void Updater::requestRelease(const QUrl &url, const QUrl &fallback) {
    QNetworkReply *reply = get(url, 15000);
    connect(reply, &QNetworkReply::finished, this, [this, reply, fallback] { onChecked(reply, fallback); });
}

void Updater::onChecked(QNetworkReply *reply, const QUrl &fallback) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        // Коли сервер не відповів зовсім, другий запит лише подовжив би чекання.
        const bool answered = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() >= 400;
        if (answered && !fallback.isEmpty()) requestRelease(fallback, QUrl());
        else setState(State::Idle, networkMessage(reply));
        return;
    }

    m_release = ReleaseInfo();
    switch (UpdatePolicy::parseRelease(reply->readAll(), QVersionNumber::fromString(QCoreApplication::applicationVersion()),
                                       m_source.downloadRoot, m_release)) {
    case UpdatePolicy::Answer::Invalid:
        if (!fallback.isEmpty()) requestRelease(fallback, QUrl());
        else setState(State::Idle, Lang::tr("GitHub надіслав неповні дані про нову версію. Спробуйте пізніше."));
        break;
    case UpdatePolicy::Answer::Latest:
        // Завантажене раніше вже встановлено.
        clearCache();
        setState(State::Latest);
        break;
    case UpdatePolicy::Answer::Newer:
        setState(State::Available);
        break;
    }
}

// Лише власні файли: версії 1.10-1.15 після оновлення самі пропонували цю теку для експорту й копій бази.
void Updater::clearCache() {
    QDir dir(m_cacheDir);
    const QStringList own = {"Clashless-*-Windows.exe", "Clashless-*-Windows.exe.part", "attempt-*", kHelperName};
    for (const auto &name : dir.entryList(own, QDir::Files)) dir.remove(name);
    // Непорожню теку Windows не видаляє.
    QDir().rmdir(m_cacheDir);
}

QString Updater::installerPath() const {
    return m_cacheDir + QString("/Clashless-%1-Windows.exe").arg(m_release.version.toString());
}

QString Updater::attemptPath() const {
    return m_cacheDir + "/attempt-" + m_release.version.toString();
}

bool Updater::wasAttempted() const {
    return QFile::exists(attemptPath());
}

void Updater::download() {
    if (m_state != State::Available) return;
    if (QFileInfo(installerPath()).size() == m_release.size && fileHash(installerPath()) == m_release.sha256) {
        setState(State::Ready);
        return;
    }

    QFile::remove(installerPath());
    m_file.setFileName(installerPath() + ".part");
    if (!QDir().mkpath(m_cacheDir) || !m_file.open(QIODevice::WriteOnly)) {
        setState(State::Available, Lang::tr("Не вдалося зберегти оновлення: ") + m_file.errorString());
        return;
    }
    m_hash.reset();

    QNetworkReply *reply = get(m_release.installer, 30000);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        const QByteArray data = reply->readAll();
        m_hash.addData(data);
        // Зайві байти або повний диск: далі завантажувати немає сенсу.
        if (m_file.write(data) != data.size() || m_file.size() > m_release.size) {
            reply->abort();
            return;
        }
        emit progress(m_file.size(), m_release.size);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { onDownloaded(reply); });
    m_download = reply;
    setState(State::Downloading);
}

void Updater::onDownloaded(QNetworkReply *reply) {
    reply->deleteLater();
    m_download = nullptr;

    const bool written = m_file.flush() && m_file.error() == QFileDevice::NoError;
    const QString fileError = m_file.errorString();
    const qint64 size = m_file.size();
    m_file.close();

    QString error;
    if (!written) error = Lang::tr("Не вдалося зберегти оновлення: ") + fileError;
    else if (reply->error() != QNetworkReply::NoError && size <= m_release.size) error = networkMessage(reply);
    else if (size != m_release.size || m_hash.result().toHex() != m_release.sha256)
        error = Lang::tr("Завантажений файл не збігається з опублікованим, тому його видалено. Спробуйте ще раз.");
    else if (!m_file.rename(installerPath())) error = Lang::tr("Не вдалося зберегти оновлення: ") + m_file.errorString();

    if (error.isEmpty()) {
        setState(State::Ready);
        return;
    }
    m_file.remove();
    setState(State::Available, error);
}

void Updater::cancelDownload() {
    if (!m_download) return;
    m_download->abort();
    setState(State::Available);
}

bool Updater::startInstaller(const QString &installDir, bool restart, QString &error) {
    // Помічник із теки програми заважав би інсталятору замінити файли, тому запускаємо його копію.
    const QString helper = m_cacheDir + "/" + kHelperName;
    QFile::remove(helper);
    if (m_state != State::Ready || !QFile::copy(QCoreApplication::applicationDirPath() + "/" + kHelperName, helper)) {
        error = Lang::tr("Не вдалося підготувати встановлення оновлення.");
        return false;
    }

    const QStringList arguments = {QString::number(QCoreApplication::applicationPid()),
                                   QDir::toNativeSeparators(installerPath()),
                                   QString::fromLatin1(m_release.sha256),
                                   QDir::toNativeSeparators(installDir),
                                   QDir::toNativeSeparators(attemptPath()),
                                   m_release.version.toString(),
                                   restart ? "restart" : "quiet",
                                   Lang::current()};
    if (!QProcess::startDetached(helper, arguments, m_cacheDir)) {
        error = Lang::tr("Не вдалося запустити встановлення оновлення.");
        return false;
    }
    return true;
}

QString Updater::installDir() {
#ifdef Q_OS_WIN
    // Інсталятор 32-розрядний, тому його запис лежить у 32-розрядній частині реєстру.
    for (const auto format : {QSettings::Registry32Format, QSettings::Registry64Format}) {
        const QSettings settings("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SmartSchedule", format);
        const QString dir = UpdatePolicy::installDir(settings.value("UninstallString").toString(), QCoreApplication::applicationDirPath());
        if (!dir.isEmpty()) return dir;
    }
#endif
    return QString();
}
