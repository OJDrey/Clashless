#ifndef SCHEDULEANALYSIS_H
#define SCHEDULEANALYSIS_H

#include <QList>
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
};

struct RoomLoad {
    double busyPairs = 0;
    double percent = 0;
};

inline bool weeksOverlap(const ScheduleRecord &a, const ScheduleRecord &b) {
    return a.weekType == 0 || b.weekType == 0 || a.weekType == b.weekType;
}

inline QList<Conflict> findConflicts(const QList<ScheduleRecord> &records, const QList<BellItem> &bells) {
    QList<Conflict> result;

    QSet<int> knownPairs;
    for (const auto &b : bells) {
        knownPairs.insert(b.pairNumber);
    }

    QMap<QPair<int, int>, QList<ScheduleRecord>> bySlot;
    for (const auto &r : records) {
        bySlot[qMakePair(r.dayOfWeek, r.pairNumber)].append(r);
        if (!knownPairs.contains(r.pairNumber)) {
            result.append(Conflict{"Дзвінки", r.dayOfWeek, r.pairNumber,
                                   QString("Група %1: «%2» призначено на пару, якої немає в розкладі дзвінків.")
                                       .arg(r.groupName, r.subjectName),
                                   r.groupId});
        }
    }

    const auto groupsText = [](const ScheduleRecord &r) {
        return (isStream(r) ? "потік " : "група ") + lessonGroups(r);
    };

    for (auto it = bySlot.constBegin(); it != bySlot.constEnd(); ++it) {
        const auto &list = it.value();
        const auto lessons = mergeStreams(list);
        const int day = it.key().first;
        const int pair = it.key().second;

        const auto weekNote = [](const ScheduleRecord &a, const ScheduleRecord &b) {
            const int week = a.weekType != 0 ? a.weekType : b.weekType;
            return week > 0 ? QString(" [%1 тиждень]").arg(week) : QString();
        };

        for (int i = 0; i < lessons.size(); ++i) {
            for (int j = i + 1; j < lessons.size(); ++j) {
                const auto &a = lessons[i];
                const auto &b = lessons[j];
                if (!weeksOverlap(a, b)) continue;

                if (a.teacherId == b.teacherId) {
                    result.append(Conflict{"Викладач", day, pair,
                                           QString("%1 веде пари одночасно: %2 та %3.%4")
                                               .arg(a.teacherName, groupsText(a), groupsText(b), weekNote(a, b)),
                                           a.groupId});
                }
                if (a.classroomId == b.classroomId) {
                    result.append(Conflict{"Аудиторія", day, pair,
                                           QString("Аудиторія %1 зайнята одночасно: %2 та %3.%4")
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
                if (a.groupId == b.groupId) {
                    result.append(Conflict{"Група", day, pair,
                                           QString("Група %1 має дві пари одночасно: «%2» та «%3».%4")
                                               .arg(a.groupName, a.subjectName, b.subjectName, weekNote(a, b)),
                                           a.groupId});
                }
            }
        }
    }
    return result;
}

inline RoomLoad computeRoomLoad(const QList<ScheduleRecord> &records, int pairsPerDay, int weekType, int cycle) {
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
    const double capacity = 5.0 * qMax(1, pairsPerDay);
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
