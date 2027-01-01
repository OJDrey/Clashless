#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <QCoreApplication>
#include <QLocale>
#include <QString>
#include <QStringList>

// Мова інтерфейсу. Тексти в коді українські, а Lang::tr() повертає їх мовою, яку вибрав користувач.
// Переклади лежать у translations/clashless_en.ts.
class Lang {
    Q_DECLARE_TR_FUNCTIONS(Lang)

public:
    // З цим кодом завершується цикл подій, коли мову змінено: main() створює головне вікно знову.
    static constexpr int ChangedExitCode = 1000;

    static QStringList codes() { return {"uk", "en"}; }
    static QString nativeName(const QString &code) { return code == "en" ? "English" : "Українська"; }

    static QString current();
    static bool isEnglish() { return current() == "en"; }
    static QLocale locale();
    static void use(const QString &code);

    // Мова для запуску. Хто вже працює з програмою, бачить її українською, доки сам не вибере іншу.
    static QString initial(const QString &saved, bool hasDatabase, const QLocale &system);
    static QString saved();
    static void save(const QString &code);

    // Текст обома мовами: файл, збережений однією, має імпортуватися й тоді, коли вибрано іншу.
    static QStringList everywhere(const char *source);
    // Назва дня всередині речення: англійською дні завжди пишуть з великої літери.
    static QString dayInSentence(const QString &day) { return isEnglish() ? day : day.toLower(); }
};

#endif // LANGUAGE_H
