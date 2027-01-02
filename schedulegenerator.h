#ifndef SCHEDULEGENERATOR_H
#define SCHEDULEGENERATOR_H

#include <QHash>
#include <QList>
#include <QSet>
#include <atomic>
#include <random>
#include <vector>
#include "databasemanager.h"

// Вимкнених типів у цих даних немає: їх прибирає або позначає прихованими DatabaseManager.
struct GeneratorInput {
    QList<PlanItem> plan;
    QList<ScheduleRecord> schedule;  // увесь наявний розклад
    QList<GroupItem> groups;
    QList<ClassroomItem> rooms;
    QList<int> pairs;                // номери пар із розкладу дзвінків
    QHash<int, TeacherWishes> wishes;  // за викладачем; «не може» не порушується ніколи, «небажано» - лише коли інакше гірше
    int days = WeekDays;
    int maxPairsPerDay = 4;          // для групи, разом із наявними парами
    int maxTeacherPairsPerDay = 0;   // так само для викладача; 0 - без обмеження
    bool rebuild = false;            // скласти заново й ті пари плану, що вже є в розкладі
    quint32 seed = 1;                // інше число дає інший варіант
};

struct GeneratorResult {
    struct Unplaced {
        int planId = 0;
        double pairsPerWeek = 0;
        QString reason;
    };
    QList<ScheduleRecord> lessons;  // нові записи, по одному на групу
    QList<ScheduleRecord> kept;     // наявні записи, які лишаються
    QList<int> removedIds;          // наявні записи, замість яких складено нові
    QList<Unplaced> unplaced;
    double placedPairs = 0;         // на тиждень
};

// Те, за чим порівнюють варіанти. Усе на тиждень у середньому, для всього розкладу разом із наявними парами.
struct ScheduleQuality {
    double groupWindows = 0;
    double teacherWindows = 0;
    double unwantedPairs = 0;  // у час, позначений викладачем як небажаний
};
ScheduleQuality scheduleQuality(const GeneratorResult &result);

// Складає розклад за навчальним планом. Не звертається ні до бази, ні до вікон, тому працює в окремому потоці.
// Спершу розставляє всі пари, за потреби витісняючи вже поставлені, а потім переставляє їх, зменшуючи кількість
// вікон, одиноких пар і нерівних днів. За однакових даних і числа seed результат той самий.
class ScheduleGenerator {
public:
    explicit ScheduleGenerator(const GeneratorInput &input);

    GeneratorResult run();
    void stop() { m_stopped = true; }  // run() завершиться з найкращим знайденим
    int progress() const { return m_progress; }

private:
    struct Item {
        int plan = 0;
        int teacher = 0;
        std::vector<int> streams;  // групи, а якщо вони діляться, то їхні підгрупи
        std::vector<int> rooms;    // дозволені, від найменшої
        std::vector<int> roomCosts;
        int students = 0;
    };
    struct Unit {
        int item = 0;
        bool weekly = true;
        int ejected = 0;  // скільки разів цю пару витісняли; такі пари щоразу важче зрушити
    };
    struct Place {
        int time = -1;
        int week = 0;  // тип тижня, як у розкладі: 0 - щотижня
        int room = -1;
    };

    void prepare();
    void placeAll();
    void improve();
    GeneratorResult result() const;
    QString reasonFor(const Unit &unit) const;
    static bool suits(const ClassroomItem &room, const PlanItem &item);  // чи аудиторія того типу, який потрібен рядкові плану

    int cell(int resource, int time, int week) const { return (resource * m_times + time) * m_cycle + week; }
    int dayCell(int resource, int day, int week) const { return (resource * m_input.days + day) * m_cycle + week; }
    bool covers(const Place &place, int week) const { return place.week == 0 || place.week == week + 1; }
    WishLevel wish(int teacher, int time) const { return m_wishes[teacher * m_times + time]; }
    int dayCost(int resource, int day, quint64 pairs) const;
    int dayLoad(int resource, int day, int week) const;
    bool freeDay(int resource, int day, int week, int limit, std::vector<int> &ejected) const;

    void put(int unit, const Place &place, int sign);
    void place(int unit, const Place &place);
    Place remove(int unit);
    bool conflicts(int unit, const Place &place, std::vector<int> &ejected) const;
    int freeRoom(int unit, const Place &place, int start) const;
    int addedCost(const Item &item, const Place &place) const;
    bool choosePlace(int unit, Place &best, std::vector<int> &ejected);
    bool accept(int before, double temperature);
    int random(int count) { return static_cast<int>(m_random() % static_cast<quint32>(count)); }

    GeneratorInput m_input;
    QList<ScheduleRecord> m_kept;
    QList<int> m_removedIds;
    QHash<int, QList<LessonType>> m_oldTypes;  // за рядком плану: типи прибраних пар
    int m_cycle = 2;  // скільки різних тижнів розглядаємо: 2 або 4
    int m_pairs = 0;
    int m_times = 0;
    int m_teachers = 0;
    int m_firstStream = 0;
    std::vector<Item> m_items;
    std::vector<Unit> m_units;
    std::vector<Place> m_places;
    std::vector<int> m_busy;          // хто займає викладача, аудиторію чи групу: номер пари, Free або Fixed
    std::vector<quint64> m_dayPairs;  // зайняті пари дня, по біту на пару
    std::vector<int> m_itemDays;      // скільки пар одного рядка плану в цей день
    std::vector<WishLevel> m_wishes;
    int m_cost = 0;
    int m_placed = 0;  // тижні всіх поставлених пар, полічені для кожної групи окремо
    std::mt19937 m_random;
    std::atomic<bool> m_stopped{false};
    std::atomic<int> m_progress{0};
};

#endif // SCHEDULEGENERATOR_H
