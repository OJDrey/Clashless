#ifndef NAMELOOKUP_H
#define NAMELOOKUP_H

#include <QHash>
#include "language.h"
#include <QString>
#include <algorithm>
#include <optional>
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

// Номер стовпця за заголовком, починаючи зі стовпця from; -1, якщо у файлі його немає.
inline int columnOf(const QStringList &header, const char *source, int from) {
    for (int i = from; i < header.size(); ++i) {
        if (isLabel(header[i], source)) return i;
    }
    return -1;
}

// Тип заняття чи аудиторії будь-якою з мов. Порожня комірка означає, що його не вказано, а nullopt - що такого типу немає.
template <typename Type, size_t Count>
std::optional<Type> parseType(const QString &text, const Type (&types)[Count]) {
    const QString key = normalize(text);
    if (key.isEmpty() || isLabel(text, "Не вказано")) return Type::None;
    for (const Type type : types) {
        if (key.startsWith(typeStem(type)) || isLabel(text, typeSource(type)) || isLabel(text, typeTagSource(type))) return type;
    }
    return std::nullopt;
}

template <typename Type, size_t Count>
QString typeNames(const Type (&types)[Count]) {
    QStringList names;
    for (const Type type : types) names << typeName(type).toLower();
    return names.join(", ");
}

inline QString unknownLessonType(const QString &cell) {
    return Lang::tr("невідомий тип заняття «%1»: потрібно %2 або порожньо").arg(cell, typeNames(LessonTypes));
}

inline QString unknownRoomType(const QString &cell) {
    return Lang::tr("невідомий тип аудиторії «%1»: потрібно %2 або порожньо").arg(cell, typeNames(RoomTypes));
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
