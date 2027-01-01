#ifndef SCHEDULEANALYSIS_H
#define SCHEDULEANALYSIS_H

#include <QList>
#include "language.h"
#include <QMap>
#include <QPair>
#include <QSet>
#include <QTime>
#include <algorithm>
#include "databasemanager.h"
#include "schedulefilter.h"

namespace ScheduleAnalyzer {

// Захист від зіпсованих даних: більших номерів пар у розкладі дзвінків не буває.
inline constexpr int MaxPairNumber = 100;

struct Slot {
    int day = 0;
    int pair = 0;
    int subgroup = 0;  // чиє це вікно; 0, якщо всієї групи або викладача
};

struct Load {
    double lessons = 0;
    double hours = 0;
    double windows = 0;
};

inline bool occupies(const ScheduleRecord &record, int weekType) {
    return weekType == 0 || record.weekType == 0 || record.weekType == weekType;
}

inline int cycleLength(int maxWeekType) {
    return maxWeekType >= 3 ? 4 : (maxWeekType >= 1 ? 2 : 1);
}

inline int cycleLength(const QList<ScheduleRecord> &records) {
    int maxType = 0;
    for (const auto &r : records) {
        maxType = qMax(maxType, r.weekType);
    }
    return cycleLength(maxType);
}

// Як часто буває пара. Цикл спільний для всього розкладу: щойно в ньому є пара 3-го чи 4-го тижня,
// чисельник означає лише 1-й тиждень із чотирьох, а не кожен непарний.
inline QString weekFrequency(int weekType, int cycle) {
    if (weekType == 0) return Lang::tr("щотижня");
    return cycle > 2 || weekType > 2 ? Lang::tr("раз на чотири тижні") : Lang::tr("через тиждень");
}

// Попередження, якщо зі зміною розкладу наявні пари чисельника й знаменника проходитимуть рідше або частіше.
// before і after - увесь розклад до зміни й після неї.
inline QString cycleChange(const QList<ScheduleRecord> &before, const QList<ScheduleRecord> &after) {
    const bool wasLong = cycleLength(before) > 2, isLong = cycleLength(after) > 2;
    if (wasLong == isLong) return QString();

    QSet<int> known;
    for (const auto &r : before) known.insert(r.id);
    QSet<QList<int>> lessons;  // потокову пару рахуємо один раз
    for (const auto &r : after) {
        if (!known.contains(r.id) || (r.weekType != 1 && r.weekType != 2)) continue;
        lessons.insert({r.dayOfWeek, r.pairNumber, r.weekType, r.subgroup, r.subjectId, r.teacherId, r.classroomId});
    }
    if (lessons.isEmpty()) return QString();
    return (isLong ? Lang::tr("З парою 3-го чи 4-го тижня цикл стане чотиритижневим для всього розкладу. "
                             "Пари чисельника й знаменника (їх %1) проходитимуть раз на чотири тижні, а не через тиждень.")
                   : Lang::tr("У розкладі не лишиться пар 3-го й 4-го тижня, і цикл знову стане двотижневим. "
                             "Пари чисельника й знаменника (їх %1) проходитимуть через тиждень, а не раз на чотири тижні.")).arg(lessons.size());
}

// Викладач і аудиторія зайняті потоковою парою один раз, скільки б груп на ній не було.
inline QList<ScheduleRecord> mergeStreams(const QList<ScheduleRecord> &records) {
    QList<ScheduleRecord> lessons;
    for (const auto &r : records) {
        const bool counted = std::any_of(lessons.cbegin(), lessons.cend(), [&r](const ScheduleRecord &lesson) {
            return lesson.groupId != r.groupId && sameLesson(lesson, r);
        });
        if (!counted) lessons.append(r);
    }
    return lessons;
}

// Тиждень для нової пари в клітинці: перший вільний поруч із наявними заняттями, інакше вибраний у фільтрі.
inline int suggestedWeek(const QList<ScheduleRecord> &inCell, int filterWeek, int cycle) {
    QSet<int> used;
    for (const auto &r : inCell) used.insert(r.weekType);
    if (used.isEmpty() || used.contains(0)) return filterWeek;
    for (int week = 1; week <= qMax(2, cycle); ++week) {
        if (!used.contains(week)) return week;
    }
    return filterWeek;
}

inline bool weeksOverlap(const ScheduleRecord &a, const ScheduleRecord &b) {
    return a.weekType == 0 || b.weekType == 0 || a.weekType == b.weekType;
}

inline bool subgroupsOverlap(const ScheduleRecord &a, const ScheduleRecord &b) {
    return a.subgroup == 0 || b.subgroup == 0 || a.subgroup == b.subgroup;
}

// Чому пару (lesson - її записи, по одному на групу) не можна поставити в цей час; порожньо, якщо можна.
// others - решта розкладу. Правила ті самі, що й у перевірці перед записом у базу.
inline QString busyReason(const QList<ScheduleRecord> &lesson, const QList<ScheduleRecord> &others, int day, int pair) {
    for (ScheduleRecord r : lesson) {
        r.dayOfWeek = day;
        r.pairNumber = pair;
        for (const auto &other : others) {
            if (other.dayOfWeek != day || other.pairNumber != pair || !weeksOverlap(r, other)) continue;
            if (other.groupId != r.groupId && sameLesson(other, r)) continue;  // групи об'єднаються в потік
            if (other.groupId == r.groupId && subgroupsOverlap(other, r)) return lesson.size() > 1 ? Lang::tr("зайнята ") + r.groupName : Lang::tr("група зайнята");
            if (other.teacherId == r.teacherId) return Lang::tr("викладач зайнятий");
            if (other.classroomId == r.classroomId) return Lang::tr("аудиторія зайнята");
        }
    }
    return QString();
}

struct ParallelLesson {
    int weekType = 0;
    int subgroup = 0;  // 0, якщо доповнювати нічого
};

// Пара іншої підгрупи поруч із наявною в клітинці групи: на той самий тиждень, для першої вільної підгрупи.
inline ParallelLesson suggestedParallel(const QList<ScheduleRecord> &inCell) {
    int parts = 2;
    for (const auto &r : inCell) parts = qMax(parts, r.subgroup);
    for (const auto &own : inCell) {
        if (own.subgroup == 0) continue;
        for (int subgroup = 1; subgroup <= parts; ++subgroup) {
            ScheduleRecord other = own;
            other.subgroup = subgroup;
            const bool free = std::none_of(inCell.cbegin(), inCell.cend(), [&other](const ScheduleRecord &r) {
                return weeksOverlap(r, other) && subgroupsOverlap(r, other);
            });
            if (free) return {own.weekType, subgroup};
        }
    }
    return {};
}

inline QList<Slot> findWindows(const QList<ScheduleRecord> &records, int weekType) {
    QMap<int, QSet<int>> pairsByDay;
    for (const auto &r : records) {
        if (occupies(r, weekType) && r.pairNumber <= MaxPairNumber) pairsByDay[r.dayOfWeek].insert(r.pairNumber);
    }

    QList<Slot> windows;
    for (auto it = pairsByDay.constBegin(); it != pairsByDay.constEnd(); ++it) {
        int first = 1000;
        int last = 0;
        for (int pair : it.value()) {
            first = qMin(first, pair);
            last = qMax(last, pair);
        }
        for (int pair = first + 1; pair < last; ++pair) {
            if (!it.value().contains(pair)) windows.append(Slot{it.key(), pair});
        }
    }
    return windows;
}

// Вікна групи. Кожна підгрупа має свій розклад: пари всієї групи та власні, тому шукаємо окремо для кожної.
// Підгруп щонайменше дві: друга може не мати своїх пар цього тижня, і тоді під час пари першої в неї вікно.
inline QList<Slot> findGroupWindows(const QList<ScheduleRecord> &records, int weekType) {
    int subgroups = 0;
    for (const auto &r : records) {
        if (r.subgroup > 0) subgroups = qMax(subgroups, qMax(2, r.subgroup));
    }
    if (subgroups == 0) return findWindows(records, weekType);

    QMap<QPair<int, int>, QList<int>> missing;
    for (int subgroup = 1; subgroup <= subgroups; ++subgroup) {
        QList<ScheduleRecord> own;
        for (const auto &r : records) {
            if (r.subgroup == 0 || r.subgroup == subgroup) own.append(r);
        }
        for (const Slot &w : findWindows(own, weekType)) missing[qMakePair(w.day, w.pair)].append(subgroup);
    }

    QList<Slot> windows;
    for (auto it = missing.constBegin(); it != missing.constEnd(); ++it) {
        if (it.value().size() == subgroups) {
            windows.append(Slot{it.key().first, it.key().second});
            continue;
        }
        for (int subgroup : it.value()) windows.append(Slot{it.key().first, it.key().second, subgroup});
    }
    return windows;
}

inline QMap<int, double> pairHours(const QList<BellItem> &bells) {
    QMap<int, double> hours;
    for (const auto &b : bells) {
        const QTime start = QTime::fromString(b.startTime, "hh:mm");
        const QTime end = QTime::fromString(b.endTime, "hh:mm");
        hours[b.pairNumber] = start.isValid() && end.isValid() ? start.secsTo(end) / 3600.0 : 0.0;
    }
    return hours;
}

struct Conflict {
    QString type;
    int day = 0;
    int pair = 0;
    QString description;
    int groupId = 0;
    bool remark = false;  // не помилка: замала аудиторія або незручний для викладача час
};

struct RoomLoad {
    double busyPairs = 0;
    double percent = 0;
};

inline QString groupsText(const ScheduleRecord &r) {
    const QString subgroup = r.subgroup > 0 ? Lang::tr(" (%1 підгр.)").arg(r.subgroup) : QString();
    return (isStream(r) ? Lang::tr("потік ") : Lang::tr("група ")) + lessonGroups(r) + subgroup;
}

// Зауваження до однієї пари; records - її записи, по одному на групу.
inline QList<Conflict> findRemarks(const QList<ScheduleRecord> &records) {
    QList<Conflict> remarks;
    if (records.isEmpty()) return remarks;
    const ScheduleRecord &lesson = records.first();

    int students = 0;
    bool allKnown = true;
    QSet<int> counted;
    for (const auto &r : records) {
        if (counted.contains(r.groupId)) continue;
        counted.insert(r.groupId);
        students += r.students;
        allKnown = allKnown && r.students > 0;
    }
    if (lesson.roomCapacity > 0 && students > lesson.roomCapacity) {
        remarks.append(Conflict{Lang::tr("Місткість"), lesson.dayOfWeek, lesson.pairNumber,
                                Lang::tr("Аудиторія %1 замала: місць %2, а студентів %3 (%4).")
                                    .arg(lesson.roomNumber, QString::number(lesson.roomCapacity),
                                         (allKnown ? "" : Lang::tr("щонайменше ")) + QString::number(students), groupsText(lesson)),
                                lesson.groupId, true});
    }
    if (lesson.wish != WishLevel::None) {
        remarks.append(Conflict{Lang::tr("Побажання"), lesson.dayOfWeek, lesson.pairNumber,
                                QString(lesson.wish == WishLevel::Busy ? Lang::tr("%1 не може вести пари в цей час (%2).") : Lang::tr("%1 просить, якщо можна, не ставити пари в цей час (%2)."))
                                    .arg(lesson.teacherName, groupsText(lesson)),
                                lesson.groupId, true});
    }
    return remarks;
}

inline QList<Conflict> findConflicts(const QList<ScheduleRecord> &records, const QList<BellItem> &bells) {
    QList<Conflict> result, remarks;

    QSet<int> knownPairs;
    for (const auto &b : bells) {
        knownPairs.insert(b.pairNumber);
    }

    QMap<QPair<int, int>, QList<ScheduleRecord>> bySlot;
    for (const auto &r : records) {
        bySlot[qMakePair(r.dayOfWeek, r.pairNumber)].append(r);
        if (!knownPairs.contains(r.pairNumber)) {
            result.append(Conflict{Lang::tr("Дзвінки"), r.dayOfWeek, r.pairNumber,
                                   Lang::tr("Група %1: «%2» призначено на пару, якої немає в розкладі дзвінків.")
                                       .arg(r.groupName, r.subjectName),
                                   r.groupId});
        }
    }

    for (auto it = bySlot.constBegin(); it != bySlot.constEnd(); ++it) {
        const auto &list = it.value();
        const auto lessons = mergeStreams(list);
        const int day = it.key().first;
        const int pair = it.key().second;

        const auto weekNote = [](const ScheduleRecord &a, const ScheduleRecord &b) {
            const int week = a.weekType != 0 ? a.weekType : b.weekType;
            return week > 0 ? Lang::tr(" [%1 тиждень]").arg(week) : QString();
        };

        for (int i = 0; i < lessons.size(); ++i) {
            for (int j = i + 1; j < lessons.size(); ++j) {
                const auto &a = lessons[i];
                const auto &b = lessons[j];
                if (!weeksOverlap(a, b)) continue;

                if (a.teacherId == b.teacherId) {
                    result.append(Conflict{Lang::tr("Викладач"), day, pair,
                                           Lang::tr("%1 веде пари одночасно: %2 та %3.%4")
                                               .arg(a.teacherName, groupsText(a), groupsText(b), weekNote(a, b)),
                                           a.groupId});
                }
                if (a.classroomId == b.classroomId) {
                    result.append(Conflict{Lang::tr("Аудиторія"), day, pair,
                                           Lang::tr("Аудиторія %1 зайнята одночасно: %2 та %3.%4")
                                               .arg(a.roomNumber, groupsText(a), groupsText(b), weekNote(a, b)),
                                           a.groupId});
                }
            }
        }

        for (int i = 0; i < list.size(); ++i) {
            for (int j = i + 1; j < list.size(); ++j) {
                const auto &a = list[i];
                const auto &b = list[j];
                if (!weeksOverlap(a, b)) continue;
                if (a.groupId == b.groupId && subgroupsOverlap(a, b)) {
                    result.append(Conflict{Lang::tr("Група"), day, pair,
                                           Lang::tr("Група %1 має дві пари одночасно: «%2» та «%3».%4")
                                               .arg(groupLabel(a.groupName, qMax(a.subgroup, b.subgroup)), a.subjectName, b.subjectName, weekNote(a, b)),
                                           a.groupId});
                }
            }
        }

        for (const auto &lesson : lessons) {
            QList<ScheduleRecord> parts;
            for (const auto &r : list) {
                if (sameLesson(r, lesson)) parts.append(r);
            }
            remarks += findRemarks(parts);
        }
    }
    return result + remarks;
}

inline RoomLoad computeRoomLoad(const QList<ScheduleRecord> &records, int pairsPerDay, int weekType, int cycle, int days = WeekDays) {
    QList<int> weeks;
    if (weekType == 0) {
        for (int w = 1; w <= cycle; ++w) weeks << w;
    } else {
        weeks << weekType;
    }

    double totalSlots = 0;
    for (int w : weeks) {
        QSet<QPair<int, int>> usedSlots;
        for (const auto &r : records) {
            if (occupies(r, w)) usedSlots.insert(qMakePair(r.dayOfWeek, r.pairNumber));
        }
        totalSlots += usedSlots.size();
    }

    RoomLoad load;
    load.busyPairs = totalSlots / weeks.size();
    const double capacity = static_cast<double>(days) * qMax(1, pairsPerDay);
    load.percent = load.busyPairs / capacity * 100.0;
    return load;
}

inline Load computeLoad(const QList<ScheduleRecord> &records, const QMap<int, double> &hoursByPair, int weekType, int cycle) {
    QList<int> weeks;
    if (weekType == 0) {
        for (int w = 1; w <= cycle; ++w) weeks << w;
    } else {
        weeks << weekType;
    }

    const auto lessons = mergeStreams(records);
    Load load;
    for (int w : weeks) {
        for (const auto &r : lessons) {
            if (!occupies(r, w)) continue;
            load.lessons += 1;
            load.hours += hoursByPair.value(r.pairNumber);
        }
        load.windows += findWindows(records, w).size();
    }

    const double count = weeks.size();
    load.lessons /= count;
    load.hours /= count;
    load.windows /= count;
    return load;
}

}

#endif // SCHEDULEANALYSIS_H
