#include "language.h"
#include <QLibraryInfo>
#include <QSettings>
#include <QTranslator>

namespace {
QString currentCode = "uk";

const QTranslator &english() {
    static const QTranslator *translator = [] {
        auto *t = new QTranslator;
        if (!t->load(":/i18n/clashless_en.qm")) qWarning("English translation is missing");
        return t;
    }();
    return *translator;
}
}

QString Lang::current() {
    return currentCode;
}

QLocale Lang::locale() {
    // Британська англійська: тиждень починається з понеділка, як і в розкладі.
    return isEnglish() ? QLocale(QLocale::English, QLocale::UnitedKingdom) : QLocale(QLocale::Ukrainian, QLocale::Ukraine);
}

void Lang::use(const QString &code) {
    // Написи на стандартних кнопках і у вікнах самої Qt; англійські в ній уже є.
    static QTranslator qtUkrainian;
    static const bool hasUkrainian = qtUkrainian.load("qt_uk", QLibraryInfo::path(QLibraryInfo::TranslationsPath));

    currentCode = codes().contains(code) ? code : codes().first();
    auto *own = const_cast<QTranslator *>(&english());
    QCoreApplication::removeTranslator(own);
    QCoreApplication::removeTranslator(&qtUkrainian);
    if (isEnglish()) QCoreApplication::installTranslator(own);
    else if (hasUkrainian) QCoreApplication::installTranslator(&qtUkrainian);
    QLocale::setDefault(locale());
}

QString Lang::initial(const QString &saved, bool hasDatabase, const QLocale &system) {
    if (codes().contains(saved)) return saved;
    const bool ukrainian = system.language() == QLocale::Ukrainian || system.territory() == QLocale::Ukraine;
    return hasDatabase || ukrainian ? "uk" : "en";
}

QString Lang::saved() {
    return QSettings("SmartSchedule", "SmartSchedule").value("language").toString();
}

void Lang::save(const QString &code) {
    QSettings("SmartSchedule", "SmartSchedule").setValue("language", code);
}

QStringList Lang::everywhere(const char *source) {
    const QString translated = english().translate("Lang", source);
    return translated.isEmpty() ? QStringList{QString::fromUtf8(source)} : QStringList{QString::fromUtf8(source), translated};
}
