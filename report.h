#ifndef REPORT_H
#define REPORT_H

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include "studycalendar.h"

// Таблиця для друку й збереження у файл: заміни, навантаження, завантаженість аудиторій, конфлікти.
struct Report {
    QString title;
    QString subtitle;
    QStringList headers;
    QList<QStringList> rows;
    QSet<int> centered;  // стовпці, вирівняні посередині
    QSet<int> decimals;  // стовпці з дробовими числами: в Excel це числа, а не текст
    QString note;        // під таблицею
    QString fileName;    // без розширення
    int fontSize = 10;   // у пунктах

    QString html() const;
    qreal minScale() const { return 10.0 / fontSize; }  // текст на папері не дрібніший за 10 пунктів
    // Формат визначає розширення: .pdf, .xlsx або .csv.
    bool save(const QString &path, QString &error) const;
};

namespace SubstitutionReport {
// Аркуш на дошку: хто й кого замінює цього дня, які пари скасовано, перенесено чи проведуть в іншій аудиторії.
// Замін і змін, для яких у розкладі вже немає пари, на ньому немає.
Report forDay(const StudyCalendar &calendar, const QList<BellItem> &bells, const QDate &date);
// Список замін за датами разом із зауваженнями до тих, що розійшлися з розкладом.
Report forList(const StudyCalendar &calendar, const QList<BellItem> &bells, const QList<Substitution> &list);
// Список разових змін пар; зауваження так само в окремому стовпці.
Report forChanges(const StudyCalendar &calendar, const QList<BellItem> &bells, const QList<LessonChange> &list);
// День, для якого найпевніше потрібен аркуш: найближчий після today із замінами чи змінами, а якщо таких немає, то наступний.
QDate suggestedDay(const StudyCalendar &calendar, const QDate &today);
}

#endif // REPORT_H
