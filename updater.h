#ifndef UPDATER_H
#define UPDATER_H

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include "updatepolicy.h"

// Шукає нову версію серед випусків на GitHub, завантажує інсталятор і перевіряє його.
class Updater : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Checking, Latest, Available, Downloading, Ready };

    struct Source {
        QUrl latestRelease;
        QString downloadRoot;
        QUrl fallback = QUrl();  // куди звернутися, якщо за першою адресою даних немає
    };
    static Source gitHub();

    // Джерело задає лише код: інсталятор працює з правами адміністратора, тож налаштування не повинні його підміняти.
    Updater(const Source &source, const QString &cacheDir, QObject *parent = nullptr);

    void check();
    void download();
    void cancelDownload();

    State state() const { return m_state; }
    // Чому не вдалася остання перевірка або завантаження.
    QString error() const { return m_error; }
    const ReleaseInfo &release() const { return m_release; }

    // Чи вже запускали інсталятор цієї версії: удруге без прохання користувача його не запускаємо.
    bool wasAttempted() const;

    // Запускає помічника, який дочекається закриття програми й почне встановлення.
    bool startInstaller(const QString &installDir, bool restart, QString &error);

    // Тека, куди інсталятор поставив цю копію програми, або порожній рядок.
    static QString installDir();

signals:
    void changed();
    void progress(qint64 received, qint64 total);

private:
    QNetworkReply *get(const QUrl &url, int timeout);
    void setState(State state, const QString &error = QString());
    void requestRelease(const QUrl &url, const QUrl &fallback);
    void onChecked(QNetworkReply *reply, const QUrl &fallback);
    void onDownloaded(QNetworkReply *reply);
    QString installerPath() const;
    QString attemptPath() const;
    void clearCache();

    Source m_source;
    QString m_cacheDir;
    QNetworkAccessManager m_network;
    QNetworkReply *m_download = nullptr;
    State m_state = State::Idle;
    QString m_error;
    ReleaseInfo m_release;
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};

#endif // UPDATER_H
