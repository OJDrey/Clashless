#ifndef LESSONTYPES_H
#define LESSONTYPES_H

#include <QString>
#include "language.h"

// Типи занять і аудиторій. Їхні номери записано в базі, тому новий тип додають лише в кінець. None - тип не вказано.
enum class LessonType { None, Lecture, Practice, Lab, Seminar };
enum class RoomType { None, Lecture, General, Computer, Lab, Gym };

inline constexpr LessonType LessonTypes[] = {LessonType::Lecture, LessonType::Practice, LessonType::Lab, LessonType::Seminar};
inline constexpr RoomType RoomTypes[] = {RoomType::Lecture, RoomType::General, RoomType::Computer, RoomType::Lab, RoomType::Gym};

// Назва українською: за нею шукають і переклад, і написи у файлах, збережених іншою мовою.
inline const char *typeSource(LessonType type)
{
    switch (type) {
    case LessonType::Lecture: return QT_TRANSLATE_NOOP("Lang", "Лекція");
    case LessonType::Practice: return QT_TRANSLATE_NOOP("Lang", "Практична");
    case LessonType::Lab: return QT_TRANSLATE_NOOP("Lang", "Лабораторна");
    case LessonType::Seminar: return QT_TRANSLATE_NOOP("Lang", "Семінар");
    default: return "";
    }
}

inline const char *typeSource(RoomType type)
{
    switch (type) {
    case RoomType::Lecture: return QT_TRANSLATE_NOOP("Lang", "Лекційна");
    case RoomType::General: return QT_TRANSLATE_NOOP("Lang", "Звичайна");
    case RoomType::Computer: return QT_TRANSLATE_NOOP("Lang", "Комп'ютерна");
    case RoomType::Lab: return QT_TRANSLATE_NOOP("Lang", "Лабораторія");
    case RoomType::Gym: return QT_TRANSLATE_NOOP("Lang", "Спортзал");
    default: return "";
    }
}

// Початок назви українською: у файлах пишуть і «лабораторна робота», і «комп'ютерний клас».
inline const char *typeStem(LessonType type)
{
    switch (type) {
    case LessonType::Lecture: return "лек";
    case LessonType::Practice: return "практ";
    case LessonType::Lab: return "лаб";
    default: return "семін";
    }
}

inline const char *typeStem(RoomType type)
{
    switch (type) {
    case RoomType::Lecture: return "лек";
    case RoomType::General: return "звич";
    case RoomType::Computer: return "комп";
    case RoomType::Lab: return "лаб";
    default: return "спорт";
    }
}

// Порожньо, якщо тип не вказано або його додала новіша версія програми.
template <typename Type>
QString typeName(Type type)
{
    const char *source = typeSource(type);
    return *source ? Lang::tr(source) : QString();
}

// Скорочення для картки пари, де місця обмаль.
inline const char *typeTagSource(LessonType type)
{
    switch (type) {
    case LessonType::Lecture: return QT_TRANSLATE_NOOP("Lang", "лек.");
    case LessonType::Practice: return QT_TRANSLATE_NOOP("Lang", "практ.");
    case LessonType::Lab: return QT_TRANSLATE_NOOP("Lang", "лаб.");
    case LessonType::Seminar: return QT_TRANSLATE_NOOP("Lang", "сем.");
    default: return "";
    }
}

// Аудиторій на картках не скорочуємо.
inline const char *typeTagSource(RoomType) { return ""; }

inline QString typeTag(LessonType type)
{
    const char *source = typeTagSource(type);
    return *source ? Lang::tr(source) : QString();
}

// «Бази даних (лекція)».
inline QString subjectWithType(const QString &subject, LessonType type)
{
    const QString name = typeName(type);
    return name.isEmpty() ? subject : QString("%1 (%2)").arg(subject, name.toLower());
}

#endif // LESSONTYPES_H
