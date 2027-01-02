#include "demodata.h"
#include "curriculum.h"
#include "databasemanager.h"
#include "language.h"

namespace {
struct Name {
    const char *uk;
    const char *en;
    QString text() const { return QString::fromUtf8(Lang::isEnglish() ? en : uk); }
};

struct Group { Name name; int students; };
struct Teacher { Name name; Name department; };
struct Room { const char *number; int capacity; RoomType type; };
struct Subject { Name name; const char *color; };

enum GroupIndex { CE1, SE2, CE4, SE1 };
const Group groups[] = {{{"КІ-106", "CE-106"}, 28}, {{"КН-223", "SE-223"}, 24}, {{"КІ-405", "CE-405"}, 20}, {{"КН-124", "SE-124"}, 26}};

enum TeacherIndex { Kovalenko, Shevchuk, Bondar, Melnyk, Tkachuk, Kravets, Savchuk };
const Teacher teachers[] = {
    {{"Коваленко І. П.", "I. Kovalenko"}, {"Вищої математики", "Mathematics"}},
    {{"Шевчук О. М.", "O. Shevchuk"}, {"Програмування", "Programming"}},
    {{"Бондар Н. В.", "N. Bondar"}, {"Програмування", "Programming"}},
    {{"Мельник С. А.", "S. Melnyk"}, {"Комп'ютерних мереж", "Computer Networks"}},
    {{"Ткачук Л. І.", "L. Tkachuk"}, {"Іноземних мов", "Foreign Languages"}},
    {{"Кравець В. О.", "V. Kravets"}, {"Фізики", "Physics"}},
    {{"Савчук Р. Д.", "R. Savchuk"}, {"Програмування", "Programming"}},
};

enum RoomIndex { R101, R201, R204, R305, R312, R314 };
const Room rooms[] = {
    {"101", 80, RoomType::Lecture}, {"201", 30, RoomType::General}, {"204", 40, RoomType::General},
    {"305", 30, RoomType::General}, {"312", 16, RoomType::Computer}, {"314", 16, RoomType::Computer},
};

enum SubjectIndex { Maths, Cpp, Databases, Networks, English, Physics, Systems, SystemProgramming };
const Subject subjects[] = {
    {{"Вища математика", "Calculus"}, "#7E57C2"},
    {{"Основи C++", "C++ Basics"}, "#2196F3"},
    {{"Бази даних", "Databases"}, "#FF9800"},
    {{"Комп'ютерні мережі", "Computer Networks"}, "#EC407A"},
    {{"Англійська мова", "English"}, "#8BC34A"},
    {{"Фізика", "Physics"}, "#26A69A"},
    {{"Операційні системи", "Operating Systems"}, "#FF7043"},
    {{"Системне програмування", "Systems Programming"}, "#4CAF50"},
};

// Тиждень: 0 - щотижня, 1 - чисельник, 2 - знаменник.
struct Lesson { QList<int> groups; int day, pair, week, subgroup, subject, teacher, room; LessonType type; };

QList<Lesson> lessons() {
    return {
        {{CE1, SE2}, 1, 1, 0, 0, Maths, Kovalenko, R101, LessonType::Lecture},  // потік
        {{CE1}, 1, 2, 0, 0, Cpp, Shevchuk, R204, LessonType::Lecture},
        {{CE1}, 1, 3, 0, 0, English, Tkachuk, R201, LessonType::Practice},
        {{CE1}, 2, 1, 0, 0, Physics, Kravets, R101, LessonType::Lecture},
        {{CE1}, 2, 2, 0, 1, Cpp, Shevchuk, R312, LessonType::Lab},
        {{CE1}, 2, 2, 0, 2, Cpp, Savchuk, R314, LessonType::Lab},
        {{CE1}, 3, 2, 0, 0, Maths, Kovalenko, R201, LessonType::Practice},
        {{CE1}, 3, 3, 1, 0, Physics, Kravets, R305, LessonType::Practice},
        {{CE1}, 3, 3, 2, 0, English, Tkachuk, R201, LessonType::Practice},
        {{CE1}, 4, 1, 0, 0, Cpp, Shevchuk, R204, LessonType::Practice},
        {{CE1}, 4, 2, 0, 0, Physics, Kravets, R305, LessonType::Practice},
        {{CE1}, 5, 1, 0, 0, English, Tkachuk, R201, LessonType::Practice},
        {{CE1}, 5, 2, 0, 0, Maths, Kovalenko, R204, LessonType::Practice},

        {{SE2}, 1, 2, 0, 0, Databases, Bondar, R201, LessonType::Lecture},
        {{SE2}, 1, 3, 0, 1, Databases, Bondar, R312, LessonType::Lab},
        {{SE2}, 1, 3, 0, 2, Networks, Melnyk, R314, LessonType::Lab},
        {{SE2}, 2, 1, 0, 0, Networks, Melnyk, R204, LessonType::Lecture},
        {{SE2}, 2, 2, 0, 0, English, Tkachuk, R201, LessonType::Practice},
        {{SE2}, 2, 3, 0, 0, Maths, Kovalenko, R201, LessonType::Practice},
        {{SE2}, 3, 1, 0, 0, Systems, Savchuk, R305, LessonType::Lecture},
        {{SE2}, 3, 2, 0, 0, Databases, Bondar, R204, LessonType::Practice},
        {{SE2}, 4, 2, 0, 1, Networks, Melnyk, R314, LessonType::Lab},
        {{SE2}, 4, 2, 0, 2, Databases, Bondar, R312, LessonType::Lab},
        {{SE2}, 4, 3, 0, 0, English, Tkachuk, R201, LessonType::Practice},
        {{SE2}, 5, 2, 1, 0, Systems, Savchuk, R305, LessonType::Practice},
        {{SE2}, 5, 2, 2, 0, Networks, Melnyk, R305, LessonType::Practice},
        {{SE2}, 5, 3, 0, 0, Systems, Savchuk, R305, LessonType::Practice},

        {{CE4}, 1, 2, 0, 0, SystemProgramming, Savchuk, R305, LessonType::Lecture},
        {{CE4}, 1, 3, 0, 0, Systems, Savchuk, R305, LessonType::Lecture},
        {{CE4}, 2, 1, 0, 0, SystemProgramming, Savchuk, R305, LessonType::Practice},
        {{CE4}, 2, 2, 0, 0, Networks, Melnyk, R204, LessonType::Lecture},
        {{CE4}, 3, 2, 0, 0, SystemProgramming, Savchuk, R305, LessonType::Practice},
        {{CE4}, 3, 3, 0, 0, Databases, Bondar, R204, LessonType::Lecture},
        {{CE4}, 4, 1, 0, 0, Networks, Melnyk, R305, LessonType::Practice},
        {{CE4}, 4, 2, 0, 0, English, Tkachuk, R201, LessonType::Practice},
        {{CE4}, 4, 3, 0, 0, Databases, Bondar, R204, LessonType::Practice},
        {{CE4}, 5, 1, 0, 0, Systems, Savchuk, R305, LessonType::Practice},
        {{CE4}, 5, 2, 0, 0, Databases, Bondar, R201, LessonType::Practice},
    };
}

// План групи, для якої розклад ще не складено.
struct Plan { int subject, teacher, pairsPerTwoWeeks; };
const Plan newGroupPlan[] = {{Maths, Kovalenko, 4}, {Cpp, Shevchuk, 4}, {Physics, Kravets, 3}, {English, Tkachuk, 4}, {Databases, Bondar, 2}};
}

bool DemoData::fill(QString &outErrorMessage) {
    auto &db = DatabaseManager::instance();
    // Номери записів упізнаємо за назвами: база видає їх сама.
    QHash<QString, int> groupIds, teacherIds, roomIds, subjectIds;
    for (const auto &g : groups) {
        if (!db.saveGroup(0, g.name.text(), g.students, outErrorMessage)) return false;
    }
    for (const auto &t : teachers) {
        if (!db.saveTeacher(0, t.name.text(), t.department.text(), outErrorMessage)) return false;
    }
    for (const auto &r : rooms) {
        if (!db.saveClassroom(0, r.number, r.capacity, outErrorMessage, r.type)) return false;
    }
    for (const auto &s : subjects) {
        if (!db.saveSubject(0, s.name.text(), s.color, outErrorMessage)) return false;
    }
    for (const auto &g : db.getGroups()) groupIds.insert(g.name, g.id);
    for (const auto &t : db.getTeachers()) teacherIds.insert(t.name, t.id);
    for (const auto &r : db.getClassrooms()) roomIds.insert(r.roomNumber, r.id);
    for (const auto &s : db.getSubjects()) subjectIds.insert(s.name, s.id);

    for (const auto &l : lessons()) {
        ScheduleRecord r;
        r.dayOfWeek = l.day;
        r.pairNumber = l.pair;
        r.weekType = l.week;
        r.subgroup = l.subgroup;
        r.lessonType = l.type;
        r.subjectId = subjectIds.value(subjects[l.subject].name.text());
        r.teacherId = teacherIds.value(teachers[l.teacher].name.text());
        r.classroomId = roomIds.value(rooms[l.room].number);
        for (int group : l.groups) {
            r.groupId = groupIds.value(groups[group].name.text());
            if (!db.addScheduleRecord(r, outErrorMessage)) return false;
        }
    }

    QList<PlanItem> plan = Curriculum::fromSchedule({}, db.getAllScheduleRecords());
    for (const auto &p : newGroupPlan) {
        PlanItem item;
        item.groupIds = {groupIds.value(groups[SE1].name.text())};
        item.subjectId = subjectIds.value(subjects[p.subject].name.text());
        item.teacherId = teacherIds.value(teachers[p.teacher].name.text());
        item.pairsPerTwoWeeks = p.pairsPerTwoWeeks;
        plan << item;
    }
    for (const auto &item : std::as_const(plan)) {
        if (!db.savePlanItem(item, outErrorMessage)) return false;
    }

    TeacherWishes wishes;
    wishes.busy = {{1, 0}};
    wishes.unwanted = {{5, 1}, {5, 4}, {5, 5}};
    return db.saveTeacherWishes(teacherIds.value(teachers[Kravets].name.text()), wishes, outErrorMessage);
}
