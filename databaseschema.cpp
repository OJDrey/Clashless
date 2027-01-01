#include "databasemanager.h"
#include "language.h"
#include <QRegularExpression>
#include <QSqlRecord>

namespace {
// Таблиці з днем тижня. Опис потрібен двічі: для нової бази й для перебудови тієї, що не приймає суботи.
struct DayTable {
    const char *name;
    const char *columns;
    const char *definition;
};

const DayTable dayTables[] = {
    {"schedule", "id, group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup, pinned", R"((
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            group_id INTEGER NOT NULL,
            subject_id INTEGER NOT NULL,
            teacher_id INTEGER NOT NULL,
            classroom_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
            pair_number INTEGER NOT NULL CHECK(pair_number > 0),
            week_type INTEGER NOT NULL DEFAULT 0 CHECK(week_type BETWEEN 0 AND 4),
            subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
            pinned INTEGER NOT NULL DEFAULT 0 CHECK(pinned IN (0, 1)),
            FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE);)"},
    // Посилання на дзвінки немає навмисно: їхня зміна видаляє й записує всі пари заново.
    {"teacher_busy_times", "teacher_id, day_of_week, pair_number, unwanted", R"((
            teacher_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
            pair_number INTEGER NOT NULL CHECK(pair_number >= 0),
            unwanted INTEGER NOT NULL DEFAULT 0 CHECK(unwanted IN (0, 1)),
            PRIMARY KEY(teacher_id, day_of_week, pair_number),
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE);)"}
};
}

// Повертає -1, якщо запит не вдався: зайняту іншою програмою базу не можна вважати новою.
int DatabaseManager::countTables() {
    QSqlQuery query(m_db);
    const bool ok = query.exec("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%';")
                    && query.next();
    if (!ok) qDebug() << "Не вдалося прочитати базу:" << query.lastError().text();
    return ok ? query.value(0).toInt() : -1;
}

bool DatabaseManager::createTables() {
    QStringList statements = {
        R"(CREATE TABLE IF NOT EXISTS groups (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL UNIQUE CHECK(length(trim(name)) BETWEEN 1 AND 50),
            student_count INTEGER NOT NULL DEFAULT 0 CHECK(student_count >= 0));)",
        R"(CREATE TABLE IF NOT EXISTS teachers (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            full_name TEXT NOT NULL CHECK(length(trim(full_name)) BETWEEN 1 AND 100),
            department TEXT);)",
        R"(CREATE TABLE IF NOT EXISTS classrooms (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            room_number TEXT NOT NULL UNIQUE,
            capacity INTEGER NOT NULL DEFAULT 30 CHECK(capacity > 0));)",
        R"(CREATE TABLE IF NOT EXISTS subjects (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100),
            color_hex TEXT DEFAULT '#4CAF50');)",
        R"(CREATE TABLE IF NOT EXISTS bells (
            pair_number INTEGER PRIMARY KEY,
            start_time TEXT NOT NULL,
            end_time TEXT NOT NULL);)",
        R"(CREATE TABLE IF NOT EXISTS settings (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL);)"
    };
    // Попередні версії програми цих таблиць не знають і не чіпають.
    statements << QStringList{
        R"(CREATE TABLE IF NOT EXISTS plan_items (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            subject_id INTEGER NOT NULL,
            teacher_id INTEGER NOT NULL,
            classroom_id INTEGER,
            subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
            pairs_per_two_weeks INTEGER NOT NULL CHECK(pairs_per_two_weeks BETWEEN 1 AND 60),
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE SET NULL);)",
        R"(CREATE TABLE IF NOT EXISTS plan_groups (
            plan_id INTEGER NOT NULL,
            group_id INTEGER NOT NULL,
            PRIMARY KEY(plan_id, group_id),
            FOREIGN KEY(plan_id) REFERENCES plan_items(id) ON DELETE CASCADE,
            FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE);)",
        R"(CREATE TABLE IF NOT EXISTS group_subjects (
            group_id INTEGER NOT NULL,
            subject_id INTEGER NOT NULL,
            PRIMARY KEY(group_id, subject_id),
            FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE);)",
        R"(CREATE TABLE IF NOT EXISTS substitutions (
            lesson_date TEXT NOT NULL CHECK(lesson_date LIKE '____-__-__'),
            pair_number INTEGER NOT NULL CHECK(pair_number > 0),
            teacher_id INTEGER NOT NULL,
            substitute_id INTEGER NOT NULL CHECK(substitute_id != teacher_id),
            PRIMARY KEY(lesson_date, pair_number, teacher_id),
            UNIQUE(lesson_date, pair_number, substitute_id),
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(substitute_id) REFERENCES teachers(id) ON DELETE CASCADE);)",
        R"(CREATE TABLE IF NOT EXISTS lesson_changes (
            lesson_date TEXT NOT NULL CHECK(lesson_date LIKE '____-__-__'),
            pair_number INTEGER NOT NULL CHECK(pair_number > 0),
            teacher_id INTEGER NOT NULL,
            new_date TEXT CHECK(new_date LIKE '____-__-__'),
            new_pair INTEGER CHECK(new_pair > 0),
            classroom_id INTEGER,
            PRIMARY KEY(lesson_date, pair_number, teacher_id),
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE,
            CHECK((new_date IS NULL) = (new_pair IS NULL)),
            CHECK(new_date IS NOT NULL OR classroom_id IS NULL));)",
        R"(CREATE TABLE IF NOT EXISTS days_off (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            first_date TEXT NOT NULL CHECK(first_date LIKE '____-__-__'),
            last_date TEXT NOT NULL CHECK(last_date LIKE '____-__-__'),
            name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100),
            CHECK(last_date >= first_date));)"
    };
    for (const DayTable &t : dayTables) statements << QString("CREATE TABLE IF NOT EXISTS %1 ").arg(t.name) + t.definition;

    QSqlQuery query(m_db);
    for (const QString &sql : statements) {
        if (!query.exec(sql)) {
            qDebug() << "Помилка створення таблиці:" << query.lastError().text();
            return false;
        }
    }

    if (!upgradeTables() || !allowSaturday()) return false;

    // Індекси створюємо після оновлення: разом зі старою таблицею зникають і вони.
    const QStringList indexes = {
        "CREATE INDEX IF NOT EXISTS idx_schedule_slot ON schedule(day_of_week, pair_number);",
        "CREATE INDEX IF NOT EXISTS idx_schedule_group ON schedule(group_id);",
        "CREATE INDEX IF NOT EXISTS idx_schedule_teacher ON schedule(teacher_id);",
        "CREATE INDEX IF NOT EXISTS idx_schedule_room ON schedule(classroom_id);"
    };
    for (const QString &sql : indexes) {
        if (!query.exec(sql)) {
            qDebug() << "Помилка створення індексу:" << query.lastError().text();
            return false;
        }
    }

    const QStringList uniqueIndexes = {
        "CREATE UNIQUE INDEX IF NOT EXISTS uq_teachers_name ON teachers(full_name);",
        "CREATE UNIQUE INDEX IF NOT EXISTS uq_subjects_name ON subjects(name);",
        "CREATE UNIQUE INDEX IF NOT EXISTS uq_schedule_cell ON schedule(group_id, day_of_week, pair_number, week_type, subgroup);"
    };
    for (const QString &sql : uniqueIndexes) {
        if (!query.exec(sql))
            qDebug() << "Унікальний індекс не створено (у базі є дублікати):" << query.lastError().text();
    }
    return true;
}

// Бази версії 1.10.0 і старіших не мають підгруп і кількості студентів, а 1.14.0 і старіших - закріплених пар. До 1.17.0
// побажання викладачів мали один рівень: такий час лишається тим, коли викладач не може.
// Нові стовпці мають типові значення, а індекс зберігає назву, тому таку базу відкриє й попередня версія програми.
bool DatabaseManager::upgradeTables() {
    struct Column {
        const char *table;
        const char *name;
        const char *check;
    };
    const Column columns[] = {
        {"groups", "student_count", "student_count >= 0"},
        {"schedule", "subgroup", "subgroup >= 0"},
        {"schedule", "pinned", "pinned IN (0, 1)"},
        {"teacher_busy_times", "unwanted", "unwanted IN (0, 1)"}
    };
    QSqlQuery query(m_db);
    for (const Column &c : columns) {
        if (m_db.record(c.table).contains(c.name)) continue;
        if (!query.exec(QString("ALTER TABLE %1 ADD COLUMN %2 INTEGER NOT NULL DEFAULT 0 CHECK(%3);").arg(c.table, c.name, c.check))) {
            qDebug() << "Не вдалося оновити таблицю:" << query.lastError().text();
            return false;
        }
    }

    if (!query.exec("SELECT sql FROM sqlite_master WHERE type = 'index' AND name = 'uq_schedule_cell';")) return false;
    const bool oldIndex = query.next() && !query.value(0).toString().contains("subgroup");
    query.finish();
    if (oldIndex && !query.exec("DROP INDEX uq_schedule_cell;")) {
        qDebug() << "Не вдалося оновити індекс розкладу:" << query.lastError().text();
        return false;
    }
    return true;
}

// База версії 1.11.0 і старіших приймає лише дні 1-5. Змінити CHECK наявної таблиці SQLite не вміє, тому створюємо її заново
// з тими самими записами й номерами. Попередня версія програми відкриє й таку базу.
bool DatabaseManager::allowSaturday() {
    static const QRegularExpression fiveDays("day_of_week\\s+BETWEEN\\s+1\\s+AND\\s+5\\b", QRegularExpression::CaseInsensitiveOption);
    QSqlQuery query(m_db);
    for (const DayTable &t : dayTables) {
        if (!query.exec(QString("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = '%1';").arg(t.name))) return false;
        const bool rebuild = query.next() && query.value(0).toString().contains(fiveDays);
        query.finish();
        if (!rebuild) continue;

        const QString copy = QString(t.name) + "_new";
        const QStringList steps = {
            "CREATE TABLE " + copy + " " + t.definition,
            QString("INSERT INTO %1 (%2) SELECT %2 FROM %3;").arg(copy, t.columns, t.name),
            QString("DROP TABLE %1;").arg(t.name),
            QString("ALTER TABLE %1 RENAME TO %2;").arg(copy, t.name)
        };
        for (const QString &sql : steps) {
            if (query.exec(sql)) continue;
            qDebug() << "Не вдалося додати суботу до таблиці" << t.name << query.lastError().text();
            return false;
        }
    }
    return true;
}

bool DatabaseManager::seedInitialData(bool withDemoData) {
    QSqlQuery query(m_db);
    if (withDemoData) {
        const bool english = Lang::isEnglish();
        const QStringList seed = {
            english ? "INSERT INTO groups (name) VALUES ('CS-106'), ('SE-223'), ('CS-405');"
                    : "INSERT INTO groups (name) VALUES ('КІ-106'), ('КН-223'), ('КІ-405');",
            english ? "INSERT INTO teachers (full_name, department) VALUES ('O. Martsiuk', 'Systems Programming'), ('M. Henyk', 'Computer Science');"
                    : "INSERT INTO teachers (full_name, department) VALUES ('Марцюк О. В.', 'Системного програмування'), ('Геник М. С.', 'Інформатики');",
            "INSERT INTO classrooms (room_number, capacity) VALUES ('201', 30), ('204', 40), ('312', 25);",
            english ? "INSERT INTO subjects (name, color_hex) VALUES ('Systems Programming', '#4CAF50'), ('C++ Basics', '#2196F3'), ('Databases', '#FF9800');"
                    : "INSERT INTO subjects (name, color_hex) VALUES ('Системне програмування', '#4CAF50'), ('Основи C++', '#2196F3'), ('Бази даних', '#FF9800');"
        };
        for (const QString &sql : seed) {
            if (!query.exec(sql)) return false;
        }
    }

    query.exec("SELECT COUNT(*) FROM bells;");
    if (query.next() && query.value(0).toInt() == 0) {
        if (!query.exec("INSERT INTO bells (pair_number, start_time, end_time) VALUES "
                        "(1, '08:30', '09:50'), (2, '10:10', '11:30'), (3, '11:50', '13:10'), "
                        "(4, '13:30', '14:50'), (5, '15:05', '16:25');")) {
            return false;
        }
    }
    return true;
}
