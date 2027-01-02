#include "schedulegenerator.h"
#include "language.h"
#include "curriculum.h"
#include "scheduleanalysis.h"
#include <QMap>
#include <QtAlgorithms>
#include <algorithm>
#include <cmath>
#include <deque>

namespace {
constexpr int Free = -1;
constexpr int Fixed = -2;  // пара, що вже є в розкладі й лишається на місці

// Ціна незручностей розкладу за один тиждень.
constexpr int GroupWindowCost = 10;
constexpr int TeacherWindowCost = 4;
constexpr int SinglePairCost = 3;    // приїхати заради однієї пари
constexpr int SaturdayCost = 4;
constexpr int SameSubjectCost = 6;   // дві пари одного рядка плану в один день
constexpr int UnwantedTimeCost = 20;
constexpr int LargeRoomCost = 4;     // мала група у великій аудиторії
constexpr int EjectionCost = 1000;   // витіснити пару гірше за будь-які незручності
}

ScheduleGenerator::ScheduleGenerator(const GeneratorInput &input) : m_input(input), m_random(input.seed) {}

GeneratorResult ScheduleGenerator::run() {
    prepare();
    placeAll();
    improve();
    m_progress = 100;
    return result();
}

void ScheduleGenerator::prepare() {
    const Curriculum::Coverage coverage = Curriculum::cover(m_input.plan, m_input.schedule, 0, m_input.rebuild);
    for (const auto &r : m_input.schedule) {
        if (m_input.rebuild && !r.pinned && coverage.recordIds.contains(r.id)) m_removedIds << r.id;
        else m_kept << r;
    }
    for (auto it = coverage.lessons.cbegin(); m_input.rebuild && it != coverage.lessons.cend(); ++it) {
        for (const auto &r : it.value()) {
            if (!r.pinned && r.lessonType != LessonType::None) m_oldTypes[it.key()] << r.lessonType;
        }
    }
    m_cycle = Curriculum::weekCycle(m_kept);
    // Під час складання заново в плані вже виконано лише закріплене. Його частку рахуємо за новим циклом: разом
    // із прибраними парами розклад міг перестати бути чотиритижневим.
    auto fixed = m_kept;
    fixed.removeIf([](const ScheduleRecord &r) { return !r.pinned; });
    const auto placed = m_input.rebuild ? Curriculum::cover(m_input.plan, fixed, m_cycle).placed : coverage.placed;
    // Пари в днях зберігаємо бітами 64-розрядного числа; більше пар на день не буває.
    m_pairs = qMin(static_cast<int>(m_input.pairs.size()), 60);
    m_times = m_input.days * m_pairs;

    QHash<int, int> teachers, rooms, subgroups;
    const auto indexOf = [](QHash<int, int> &indexes, int id) {
        if (!indexes.contains(id)) indexes.insert(id, static_cast<int>(indexes.size()));
        return indexes.value(id);
    };
    for (const auto &item : m_input.plan) {
        indexOf(teachers, item.teacherId);
        for (int id : item.groupIds) subgroups[id] = qMax(subgroups[id], item.subgroup);
    }
    for (const auto &r : m_kept) {
        indexOf(teachers, r.teacherId);
        subgroups[r.groupId] = qMax(subgroups[r.groupId], r.subgroup);
    }
    for (const auto &room : m_input.rooms) indexOf(rooms, room.id);
    m_teachers = static_cast<int>(teachers.size());
    m_firstStream = m_teachers + static_cast<int>(rooms.size());

    // Група, що ділиться, має щонайменше дві підгрупи, і кожна живе за власним розкладом.
    QHash<int, int> firstStream, students;
    int resources = m_firstStream;
    for (auto it = subgroups.begin(); it != subgroups.end(); ++it) {
        if (it.value() > 0) it.value() = qMax(2, it.value());
        firstStream.insert(it.key(), resources);
        resources += qMax(1, it.value());
    }
    for (const auto &g : m_input.groups) students.insert(g.id, g.students);
    const auto streamsOf = [&](int groupId, int subgroup) {
        std::vector<int> streams;
        const int first = firstStream.value(groupId);
        if (subgroup > 0) return std::vector<int>{first + subgroup - 1};
        for (int i = 0; i < qMax(1, subgroups.value(groupId)); ++i) streams.push_back(first + i);
        return streams;
    };

    m_busy.assign(static_cast<size_t>(resources) * m_times * m_cycle, Free);
    m_dayPairs.assign(static_cast<size_t>(resources) * m_input.days * m_cycle, 0);
    m_wishes.assign(static_cast<size_t>(m_teachers) * m_times, WishLevel::None);
    for (auto it = teachers.cbegin(); it != teachers.cend(); ++it) {
        const TeacherWishes wishes = m_input.wishes.value(it.key());
        for (int time = 0; time < m_times; ++time)
            m_wishes[it.value() * m_times + time] = wishes.at(time / m_pairs + 1, m_input.pairs[time % m_pairs]);
    }

    for (const auto &r : m_kept) {
        const int pair = static_cast<int>(m_input.pairs.indexOf(r.pairNumber));
        if (pair < 0 || pair >= m_pairs || r.dayOfWeek > m_input.days) continue;
        std::vector<int> busy = streamsOf(r.groupId, r.subgroup);
        busy.push_back(teachers.value(r.teacherId));
        if (rooms.contains(r.classroomId)) busy.push_back(m_teachers + rooms.value(r.classroomId));
        for (int week = 0; week < m_cycle; ++week) {
            if (r.weekType != 0 && r.weekType != week + 1) continue;
            for (int resource : busy) {
                m_busy[cell(resource, (r.dayOfWeek - 1) * m_pairs + pair, week)] = Fixed;
                m_dayPairs[dayCell(resource, r.dayOfWeek - 1, week)] |= quint64(1) << pair;
            }
        }
    }

    for (int i = 0; i < m_input.plan.size(); ++i) {
        const PlanItem &source = m_input.plan[i];
        Item item;
        item.plan = i;
        item.teacher = teachers.value(source.teacherId);
        for (int id : source.groupIds) {
            const auto streams = streamsOf(id, source.subgroup);
            item.streams.insert(item.streams.end(), streams.begin(), streams.end());
            item.students += studentsOnLesson(students.value(id), subgroups.value(id), source.subgroup);
        }
        QList<ClassroomItem> allowed = m_input.rooms;
        allowed.removeIf([&](const ClassroomItem &room) {
            if (source.classroomId > 0) return room.id != source.classroomId;
            return room.capacity < item.students || !suits(room, source);
        });
        std::stable_sort(allowed.begin(), allowed.end(), [](const auto &a, const auto &b) { return a.capacity < b.capacity; });
        for (const auto &room : allowed) {
            item.rooms.push_back(m_teachers + rooms.value(room.id));
            // Без кількості студентів невідомо, чи аудиторія завелика.
            const bool known = item.students > 0 && source.classroomId == 0;
            item.roomCosts.push_back(known ? LargeRoomCost * (room.capacity - item.students) / qMax(1, room.capacity) : 0);
        }
        m_items.push_back(item);

        int rest = Curriculum::neededPerFourWeeks(source) - placed.value(source.id);
        const int single = Curriculum::lessonsPerFourWeeks(1, m_cycle);
        for (; rest >= 4; rest -= 4) m_units.push_back(Unit{i, true});
        for (; rest > 0; rest -= single) m_units.push_back(Unit{i, false});
    }
    m_places.assign(m_units.size(), Place());
    m_itemDays.assign(m_items.size() * m_input.days * m_cycle, 0);
}

bool ScheduleGenerator::suits(const ClassroomItem &room, const PlanItem &item) {
    return item.neededRoomType() == RoomType::None || room.type == item.neededRoomType();
}

int ScheduleGenerator::dayCost(int resource, int day, quint64 pairs) const {
    if (pairs == 0) return 0;
    const int count = static_cast<int>(qPopulationCount(pairs));
    const int first = static_cast<int>(qCountTrailingZeroBits(pairs));
    const int windows = 64 - static_cast<int>(qCountLeadingZeroBits(pairs)) - first - count;
    if (resource < m_firstStream) return windows * TeacherWindowCost;
    // Квадрат кількості робить два дні по дві пари кращими за один день із чотирма.
    return windows * GroupWindowCost + count * count + (count == 1 ? SinglePairCost : 0) + first + (day == MaxWeekDays - 1 ? count * SaturdayCost : 0);
}

int ScheduleGenerator::dayLoad(int resource, int day, int week) const {
    return static_cast<int>(qPopulationCount(m_dayPairs[dayCell(resource, day, week)]));
}

// Ставить пару на місце (sign = 1) або прибирає з нього (sign = -1), відразу перераховуючи загальну ціну.
void ScheduleGenerator::put(int unit, const Place &place, int sign) {
    const Item &item = m_items[m_units[unit].item];
    const int day = place.time / m_pairs;
    const quint64 bit = quint64(1) << (place.time % m_pairs);
    const auto change = [&](int resource, int week) {
        quint64 &pairs = m_dayPairs[dayCell(resource, day, week)];
        m_cost -= dayCost(resource, day, pairs);
        pairs ^= bit;
        m_cost += dayCost(resource, day, pairs);
        m_busy[cell(resource, place.time, week)] = sign > 0 ? unit : Free;
    };
    for (int week = 0; week < m_cycle; ++week) {
        if (!covers(place, week)) continue;
        change(item.teacher, week);
        for (int stream : item.streams) change(stream, week);
        m_busy[cell(item.rooms[place.room], place.time, week)] = sign > 0 ? unit : Free;
        m_cost += sign * item.roomCosts[place.room];
        if (wish(item.teacher, place.time) == WishLevel::Unwanted) m_cost += sign * UnwantedTimeCost;
        int &sameDay = m_itemDays[(m_units[unit].item * m_input.days + day) * m_cycle + week];
        m_cost += sign * SameSubjectCost * (sign > 0 ? sameDay : sameDay - 1);
        sameDay += sign;
    }
    // Пара потоку стосується кількох груп, тому непосильний план жертвує нею в останню чергу.
    m_placed += sign * static_cast<int>(m_input.plan[item.plan].groupIds.size()) * (m_units[unit].weekly ? m_cycle : 1);
}

void ScheduleGenerator::place(int unit, const Place &place) {
    m_places[unit] = place;
    put(unit, place, 1);
}

ScheduleGenerator::Place ScheduleGenerator::remove(int unit) {
    const Place old = m_places[unit];
    put(unit, old, -1);
    m_places[unit] = Place();
    return old;
}

// Звільняє в дні групи чи викладача місце ще для однієї пари, додаючи зайві до ejected. Повертає false, якщо зрушити нічого.
bool ScheduleGenerator::freeDay(int resource, int day, int week, int limit, std::vector<int> &ejected) const {
    int load = dayLoad(resource, day, week) + 1;
    if (load <= limit) return true;
    std::vector<int> others;
    for (int pair = 0; pair < m_pairs; ++pair) {
        const int busy = m_busy[cell(resource, day * m_pairs + pair, week)];
        if (busy < 0) continue;
        if (std::find(ejected.begin(), ejected.end(), busy) != ejected.end()) --load;
        else others.push_back(busy);
    }
    std::sort(others.begin(), others.end(), [this](int a, int b) { return m_units[a].ejected < m_units[b].ejected; });
    for (int other : others) {
        if (load <= limit) break;
        ejected.push_back(other);
        --load;
    }
    return load <= limit;
}

// Які пари заважають викладачеві та групам; аудиторію перевіряємо окремо. Повертає false, якщо їх не можна зрушити.
bool ScheduleGenerator::conflicts(int unit, const Place &place, std::vector<int> &ejected) const {
    ejected.clear();
    const Item &item = m_items[m_units[unit].item];
    if (wish(item.teacher, place.time) == WishLevel::Busy) return false;

    const auto eject = [&ejected](int other) {
        if (std::find(ejected.begin(), ejected.end(), other) == ejected.end()) ejected.push_back(other);
    };
    const int day = place.time / m_pairs;
    for (int week = 0; week < m_cycle; ++week) {
        if (!covers(place, week)) continue;
        const int teacherBusy = m_busy[cell(item.teacher, place.time, week)];
        if (teacherBusy == Fixed) return false;
        if (teacherBusy != Free) eject(teacherBusy);
        for (int stream : item.streams) {
            const int busy = m_busy[cell(stream, place.time, week)];
            if (busy == Fixed) return false;
            if (busy != Free) eject(busy);
        }
    }
    // Якщо день уже повний, звільняємо в ньому місце.
    for (int week = 0; week < m_cycle; ++week) {
        if (!covers(place, week)) continue;
        for (int stream : item.streams) {
            if (!freeDay(stream, day, week, m_input.maxPairsPerDay, ejected)) return false;
        }
        if (m_input.maxTeacherPairsPerDay > 0 && !freeDay(item.teacher, day, week, m_input.maxTeacherPairsPerDay, ejected)) return false;
    }
    return true;
}

// Перша вільна аудиторія, починаючи з номера start у списку дозволених; -1, якщо таких немає.
int ScheduleGenerator::freeRoom(int unit, const Place &place, int start) const {
    const auto &rooms = m_items[m_units[unit].item].rooms;
    const int count = static_cast<int>(rooms.size());
    for (int i = 0; i < count; ++i) {
        const int room = (start + i) % count;
        bool free = true;
        for (int week = 0; free && week < m_cycle; ++week)
            free = !covers(place, week) || m_busy[cell(rooms[room], place.time, week)] == Free;
        if (free) return room;
    }
    return -1;
}

int ScheduleGenerator::addedCost(const Item &item, const Place &place) const {
    const int day = place.time / m_pairs;
    const quint64 bit = quint64(1) << (place.time % m_pairs);
    int cost = 0;
    const auto add = [&](int resource, int week) {
        const quint64 pairs = m_dayPairs[dayCell(resource, day, week)];
        cost += dayCost(resource, day, pairs | bit) - dayCost(resource, day, pairs);
    };
    for (int week = 0; week < m_cycle; ++week) {
        if (!covers(place, week)) continue;
        add(item.teacher, week);
        for (int stream : item.streams) add(stream, week);
        if (wish(item.teacher, place.time) == WishLevel::Unwanted) cost += UnwantedTimeCost;
    }
    return cost;
}

// Місце, де доведеться витіснити найменше інших пар, а серед таких - найзручніше.
bool ScheduleGenerator::choosePlace(int unit, Place &best, std::vector<int> &ejected) {
    const Item &item = m_items[m_units[unit].item];
    const auto weightOf = [this](const std::vector<int> &units) {
        int weight = 0;
        for (int other : units) weight += (1 + m_units[other].ejected) * EjectionCost;
        return weight;
    };

    std::vector<int> base, withRoom;
    int bestCost = 0;
    int equal = 0;
    for (int time = 0; time < m_times; ++time) {
        for (int week = m_units[unit].weekly ? 0 : 1; week <= (m_units[unit].weekly ? 0 : m_cycle); ++week) {
            Place place{time, week, -1};
            if (!conflicts(unit, place, base)) continue;
            const int timeCost = weightOf(base) + addedCost(item, place);
            if (equal > 0 && timeCost > bestCost) continue;

            for (int room = 0; room < static_cast<int>(item.rooms.size()); ++room) {
                withRoom = base;
                bool possible = true;
                for (int w = 0; possible && w < m_cycle; ++w) {
                    if (!covers(place, w)) continue;
                    const int busy = m_busy[cell(item.rooms[room], time, w)];
                    possible = busy != Fixed;
                    if (busy >= 0 && std::find(withRoom.begin(), withRoom.end(), busy) == withRoom.end()) withRoom.push_back(busy);
                }
                if (!possible) continue;
                const int cost = timeCost - weightOf(base) + weightOf(withRoom) + item.roomCosts[room];
                if (equal > 0 && cost > bestCost) continue;
                // Серед однаково добрих місць вибираємо випадкове: від цього залежить варіант розкладу.
                equal = equal > 0 && cost == bestCost ? equal + 1 : 1;
                if (equal > 1 && random(equal) != 0) continue;
                bestCost = cost;
                best = place;
                best.room = room;
                ejected = withRoom;
            }
        }
    }
    return equal > 0;
}

void ScheduleGenerator::placeAll() {
    const int count = static_cast<int>(m_units.size());
    // Спершу ті, для яких найменше можливостей: потоки, певні аудиторії, викладачі з багатьма побажаннями.
    std::vector<int> order, options(count, 0);
    std::vector<int> ejected;
    for (int unit = 0; unit < count; ++unit) {
        const Unit &u = m_units[unit];
        for (int time = 0; time < m_times; ++time) {
            for (int week = u.weekly ? 0 : 1; week <= (u.weekly ? 0 : m_cycle); ++week) {
                const Place place{time, week, -1};
                if (conflicts(unit, place, ejected) && freeRoom(unit, place, 0) >= 0) ++options[unit];
            }
        }
        if (options[unit] > 0) order.push_back(unit);  // решту не поставити, хоч би як рухати інші
        options[unit] = options[unit] * 4 / static_cast<int>(1 + m_items[u.item].streams.size());
    }
    std::shuffle(order.begin(), order.end(), m_random);
    std::stable_sort(order.begin(), order.end(), [&options](int a, int b) { return options[a] < options[b]; });

    std::deque<int> queue(order.begin(), order.end());
    std::vector<Place> best = m_places;
    int bestPlaced = 0;
    int total = 0;
    for (const Unit &u : m_units) total += static_cast<int>(m_input.plan[m_items[u.item].plan].groupIds.size()) * (u.weekly ? m_cycle : 1);
    int idle = 0;
    const int patience = 2000 + 20 * count;
    while (!queue.empty() && !m_stopped && idle < patience) {
        const int unit = queue.front();
        queue.pop_front();
        Place target;
        if (!choosePlace(unit, target, ejected)) continue;
        for (int other : ejected) {
            remove(other);
            ++m_units[other].ejected;
            queue.push_back(other);
        }
        place(unit, target);
        ++idle;
        if (m_placed > bestPlaced) {
            bestPlaced = m_placed;
            best = m_places;
            idle = 0;
            m_progress = 40 * bestPlaced / total;
        }
    }

    for (int unit = 0; unit < count; ++unit) {
        if (m_places[unit].time >= 0) remove(unit);
    }
    for (int unit = 0; unit < count; ++unit) {
        if (best[unit].time >= 0) place(unit, best[unit]);
    }
}

bool ScheduleGenerator::accept(int before, double temperature) {
    const int growth = m_cost - before;
    return growth <= 0 || (m_random() % 1000000) / 1e6 < std::exp(-growth / temperature);
}

// Імітація відпалу: випадково переносимо пари або міняємо дві місцями. Спершу часом приймаємо й гірші зміни,
// щоб вийти з невдалого розташування, а далі лише кращі.
void ScheduleGenerator::improve() {
    std::vector<int> placed;
    for (int unit = 0; unit < static_cast<int>(m_units.size()); ++unit) {
        if (m_places[unit].time >= 0) placed.push_back(unit);
    }
    if (placed.empty()) return;

    std::vector<Place> best = m_places;
    int bestCost = m_cost;
    std::vector<int> ejected;
    const int steps = qBound(30000, static_cast<int>(placed.size()) * 5000, 2000000);
    constexpr double StartTemperature = 12, EndTemperature = 0.4;
    double temperature = StartTemperature;
    for (int step = 0; step < steps && !m_stopped; ++step) {
        if (step % 256 == 0) {
            temperature = StartTemperature * std::pow(EndTemperature / StartTemperature, static_cast<double>(step) / steps);
            m_progress = 40 + 60 * step / steps;
        }

        const int unit = placed[random(static_cast<int>(placed.size()))];
        const Item &item = m_items[m_units[unit].item];
        const int before = m_cost;
        const Place old = remove(unit);
        const auto placeFor = [this](int moved, int time) { return Place{time, m_units[moved].weekly ? 0 : 1 + random(m_cycle), -1}; };
        Place target = placeFor(unit, random(m_times));

        if (!conflicts(unit, target, ejected) || ejected.size() > 1) {
            place(unit, old);
            continue;
        }
        const int other = ejected.empty() ? -1 : ejected.front();
        const Place otherOld = other >= 0 ? remove(other) : Place();
        target.room = freeRoom(unit, target, random(static_cast<int>(item.rooms.size())));
        bool ok = target.room >= 0;
        if (ok) place(unit, target);

        if (ok && other >= 0) {
            Place exchange = placeFor(other, old.time);
            ok = conflicts(other, exchange, ejected) && ejected.empty();
            if (ok) exchange.room = freeRoom(other, exchange, random(static_cast<int>(m_items[m_units[other].item].rooms.size())));
            ok = ok && exchange.room >= 0;
            if (ok) place(other, exchange);
        }
        if (ok && accept(before, temperature)) {
            if (m_cost < bestCost) {
                bestCost = m_cost;
                best = m_places;
            }
            continue;
        }
        if (m_places[unit].time >= 0) remove(unit);
        if (other >= 0) {
            if (m_places[other].time >= 0) remove(other);
            place(other, otherOld);
        }
        place(unit, old);
    }

    for (int unit : placed) remove(unit);
    for (int unit : placed) place(unit, best[unit]);

    // Після перестановок могло звільнитися місце для пар, які раніше не вмістилися.
    for (int unit = 0; unit < static_cast<int>(m_units.size()); ++unit) {
        Place target;
        if (m_places[unit].time < 0 && choosePlace(unit, target, ejected) && ejected.empty()) place(unit, target);
    }
}

// Чому пару не поставлено: шукаємо першу умову, після якої не лишається жодного місця.
QString ScheduleGenerator::reasonFor(const Unit &unit) const {
    const Item &item = m_items[unit.item];
    if (m_times == 0) return Lang::tr("розклад дзвінків порожній");
    const PlanItem &source = m_input.plan[item.plan];
    const QString roomType = typeName(source.neededRoomType()).toLower();
    if (item.rooms.empty()) {
        if (m_input.rooms.isEmpty()) return Lang::tr("у довіднику немає аудиторій");
        if (roomType.isEmpty()) return Lang::tr("немає аудиторії на стільки студентів: %1").arg(item.students);
        const bool exists = std::any_of(m_input.rooms.cbegin(), m_input.rooms.cend(), [&source](const ClassroomItem &room) { return suits(room, source); });
        return exists ? Lang::tr("немає аудиторії потрібного типу (%1) на стільки студентів: %2").arg(roomType).arg(item.students)
                      : Lang::tr("у довіднику немає аудиторії потрібного типу (%1)").arg(roomType);
    }

    const int teacherLimit = m_input.maxTeacherPairsPerDay;
    bool wanted = false, teacherFree = false, teacherDayFree = false, groupFree = false, dayFree = false, bothFree = false;
    for (int time = 0; time < m_times; ++time) {
        const bool allowed = wish(item.teacher, time) != WishLevel::Busy;
        wanted = wanted || allowed;
        for (int week = unit.weekly ? 0 : 1; week <= (unit.weekly ? 0 : m_cycle); ++week) {
            const Place place{time, week, -1};
            bool teacher = allowed, teacherDay = true, group = true, day = true;
            for (int w = 0; w < m_cycle; ++w) {
                if (!covers(place, w)) continue;
                teacher = teacher && m_busy[cell(item.teacher, time, w)] == Free;
                teacherDay = teacherDay && (teacherLimit == 0 || dayLoad(item.teacher, time / m_pairs, w) < teacherLimit);
                for (int stream : item.streams) {
                    group = group && m_busy[cell(stream, time, w)] == Free;
                    day = day && dayLoad(stream, time / m_pairs, w) < m_input.maxPairsPerDay;
                }
            }
            teacherFree = teacherFree || teacher;
            teacherDayFree = teacherDayFree || (teacher && teacherDay);
            groupFree = groupFree || group;
            dayFree = dayFree || (group && day);
            bothFree = bothFree || (teacher && teacherDay && group && day);
        }
    }
    const bool stream = source.groupIds.size() > 1;
    if (!wanted) return Lang::tr("за побажаннями викладач не може вести пари в жоден час");
    if (!teacherFree) return Lang::tr("у викладача не лишилося вільного часу");
    if (!teacherDayFree) return Lang::tr("у вільні дні викладача вже досягнуто найбільшої кількості пар на день (%1)").arg(teacherLimit);
    if (!groupFree) return stream ? Lang::tr("у груп потоку немає спільного вільного часу") : Lang::tr("у групи не лишилося вільного часу");
    if (!dayFree) return Lang::tr("у вільні дні групи вже досягнуто найбільшої кількості пар на день (%1)").arg(m_input.maxPairsPerDay);
    if (!bothFree) return stream ? Lang::tr("вільний час викладача й груп потоку не збігається") : Lang::tr("вільний час викладача й групи не збігається");
    return roomType.isEmpty() ? Lang::tr("у спільний вільний час немає вільної аудиторії")
                              : Lang::tr("у спільний вільний час немає вільної аудиторії потрібного типу (%1)").arg(roomType);
}

GeneratorResult ScheduleGenerator::result() const {
    GeneratorResult result;
    result.kept = m_kept;
    result.removedIds = m_removedIds;

    QHash<int, GroupItem> groups;
    for (const auto &g : m_input.groups) groups.insert(g.id, g);

    auto oldTypes = m_oldTypes;
    QMap<int, GeneratorResult::Unplaced> unplaced;
    for (int unit = 0; unit < static_cast<int>(m_units.size()); ++unit) {
        const Unit &u = m_units[unit];
        const Item &item = m_items[u.item];
        const PlanItem &source = m_input.plan[item.plan];
        const double size = u.weekly ? 1.0 : 1.0 / m_cycle;
        const Place &place = m_places[unit];
        if (place.time < 0) {
            auto &entry = unplaced[u.item];
            entry.planId = source.id;
            entry.pairsPerWeek += size;
            if (entry.reason.isEmpty()) entry.reason = reasonFor(u);
            continue;
        }
        result.placedPairs += size;

        const ClassroomItem room = m_input.rooms[item.rooms[place.room] - m_teachers];
        ScheduleRecord r;
        r.subjectId = source.subjectId;
        r.teacherId = source.teacherId;
        r.classroomId = room.id;
        r.dayOfWeek = place.time / m_pairs + 1;
        r.pairNumber = m_input.pairs[place.time % m_pairs];
        r.weekType = place.week;
        r.subgroup = source.subgroup;
        r.subjectName = source.subjectName;
        r.teacherName = source.teacherName;
        r.colorHex = source.colorHex;
        r.roomNumber = room.roomNumber;
        r.roomCapacity = room.capacity;
        r.roomType = room.type;
        // Рядок плану без типу не стирає того, що був у парах, складених заново.
        r.lessonType = source.lessonType;
        r.typeHidden = source.lessonTypeHidden;
        if (r.lessonType == LessonType::None && !oldTypes.value(source.id).isEmpty()) r.lessonType = oldTypes[source.id].takeFirst();
        r.groupNames = source.groupNames;
        r.wish = wish(item.teacher, place.time);
        for (int id : source.groupIds) {
            const GroupItem group = groups.value(id);
            r.groupId = id;
            r.groupName = group.name;
            r.students = studentsOnLesson(group.students, qMax(group.subgroups, source.subgroup), source.subgroup);
            result.lessons << r;
        }
    }
    result.unplaced = unplaced.values();
    return result;
}

ScheduleQuality scheduleQuality(const GeneratorResult &result) {
    const auto records = result.kept + result.lessons;
    QHash<int, QList<ScheduleRecord>> groups, teachers;
    for (const auto &r : records) {
        groups[r.groupId] << r;
        teachers[r.teacherId] << r;
    }
    const int cycle = Curriculum::weekCycle(records);
    ScheduleQuality quality;
    for (int week = 1; week <= cycle; ++week) {
        for (const auto &own : std::as_const(groups)) quality.groupWindows += ScheduleAnalyzer::findGroupWindows(own, week).size();
        for (const auto &own : std::as_const(teachers)) {
            quality.teacherWindows += ScheduleAnalyzer::findWindows(own, week).size();
            for (const auto &lesson : ScheduleAnalyzer::mergeStreams(own)) {
                if (lesson.wish == WishLevel::Unwanted && ScheduleAnalyzer::occupies(lesson, week)) ++quality.unwantedPairs;
            }
        }
    }
    quality.groupWindows /= cycle;
    quality.teacherWindows /= cycle;
    quality.unwantedPairs /= cycle;
    return quality;
}
