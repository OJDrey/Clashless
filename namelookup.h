#ifndef NAMELOOKUP_H
#define NAMELOOKUP_H

#include <QHash>
#include "language.h"
#include <QString>
#include <algorithm>
#include "databasemanager.h"

// Розбір назв і номерів у файлах імпорту.
namespace NameLookup {

inline QString normalize(const QString &text) {
    QString t = text.trimmed();
    t.replace(QChar(0x2019), QChar(0x27));
    t.replace(QChar(0x02BC), QChar(0x27));
    return t.toLower();
}

// Номер на початку тексту («2-й тиждень», «1 підгрупа»), від 0 до 4. Порожній текст означає 0, хибний -1.
inline int parseNumber(const QString &text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) return 0;

    int digits = 0;
    while (digits < t.size() && t.at(digits).isDigit()) ++digits;
    // «1,3» чи «1-4» означає кілька тижнів, а запис зберігає лише один.
    for (const QChar ch : t.mid(digits)) {
        if (ch.isDigit()) return -1;
    }
    bool ok = false;
    const int number = t.left(digits).toInt(&ok);
    return ok && number <= 4 ? number : -1;
}

// Чи є комірка написом source: файл міг бути збережений іншою мовою інтерфейсу.
inline bool isLabel(const QString &cell, const char *source) {
    const QStringList labels = Lang::everywhere(source);
    return std::any_of(labels.cbegin(), labels.cend(), [&cell](const QString &label) { return normalize(label) == normalize(cell); });
}

inline int parseSubgroup(const QString &text) {
    static_assert(MaxSubgroup == 4, "parseNumber приймає номери до 4");
    return isLabel(text, "Уся група") ? 0 : parseNumber(text);
}

// База розрізняє регістр назв, тому точний збіг має перевагу над нормалізованим.
struct NameIndex {
    QHash<QString, int> exact;
    QHash<QString, int> normalized;

    void add(const QString &name, int id) {
        exact.insert(name, id);
        normalized.insert(normalize(name), id);
    }
    int find(const QString &name) const {
        const int id = exact.value(name, 0);
        return id > 0 ? id : normalized.value(normalize(name), 0);
    }
};

struct References {
    NameIndex groups, teachers, subjects, rooms;

    void load() {
        *this = References();
        auto &db = DatabaseManager::instance();
        for (const auto &g : db.getGroups()) groups.add(g.name, g.id);
        for (const auto &t : db.getTeachers()) teachers.add(t.name, t.id);
        for (const auto &s : db.getSubjects()) subjects.add(s.name, s.id);
        for (const auto &r : db.getClassrooms()) rooms.add(r.roomNumber, r.id);
    }
};

}

#endif // NAMELOOKUP_H
