#include "databasemanager.h"
#include <QCollator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSqlRecord>
#include <algorithm>

namespace {
const char *tableOf(Entity entity)
{
    switch (entity) {
    case Entity::Group: return "groups";
    case Entity::Teacher: return "teachers";
    case Entity::Classroom: return "classrooms";
    default: return "subjects";
    }
}

// Наявний файл із таким ім'ям може бути єдиною копією даних після збою, тому його не чіпаємо.
QString freePath(const QString &base)
{
    QString path = base;
    for (int i = 1; QFileInfo::exists(path); ++i)
        path = base + "-" + QString::number(i);
    return path;
}

// SQLite порівнює коди символів, тому Є, І, Ї опинялися перед А, а Ґ після Я.
// Числа порівнюємо за значенням: аудиторія 9 стоїть перед 101.
const QCollator &nameCollator()
{
    static const QCollator collator = [] {
        QCollator c(QLocale(QLocale::Ukrainian, QLocale::Ukraine));
        c.setNumericMode(true);
        return c;
    }();
    return collator;
}

template <typename Item, typename Name>
void sortByName(QList<Item> &items, Name name)
{
    const QCollator &collator = nameCollator();
    std::stable_sort(items.begin(), items.end(), [&](const Item &a, const Item &b) {
        return collator.compare(name(a), name(b)) < 0;
    });
}

QString idList(const QList<int> &ids)
{
    QStringList parts;
    for (int id : ids) parts << QString::number(id);
    return parts.join(',');
}

// Таблиці з днем тижня. Опис потрібен двічі: для нової бази й для перебудови тієї, що не приймає суботи.
struct DayTable {
    const char *name;
    const char *columns;
    const char *definition;
};

const DayTable dayTables[] = {
    {"schedule", "id, group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup", R"((
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            group_id INTEGER NOT NULL,
            subject_id INTEGER NOT NULL,
            teacher_id INTEGER NOT NULL,
            classroom_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
            pair_number INTEGER NOT NULL CHECK(pair_number > 0),
            week_type INTEGER NOT NULL DEFAULT 0 CHECK(week_type BETWEEN 0 AND 4),
            subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
            FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE);)"},
    // Посилання на дзвінки немає навмисно: їхня зміна видаляє й записує всі пари заново.
    {"teacher_busy_times", "teacher_id, day_of_week, pair_number", R"((
            teacher_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
            pair_number INTEGER NOT NULL CHECK(pair_number >= 0),
            PRIMARY KEY(teacher_id, day_of_week, pair_number),
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE);)"}
};

const char *scheduleColumnOf(Entity entity)
{
    switch (entity) {
    case Entity::Group: return "group_id";
    case Entity::Teacher: return "teacher_id";
    case Entity::Classroom: return "classroom_id";
    default: return "subject_id";
    }
}
}

void sortNames(QStringList &names) {
    sortByName(names, [](const QString &name) { return name; });
}

DatabaseManager& DatabaseManager::instance() {
    static DatabaseManager instance;
    return instance;
}

DatabaseManager::~DatabaseManager() {
    closeDatabase();
}

bool DatabaseManager::connectToDatabase(const QString &dbPath) {
    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setDatabaseName(dbPath);
    m_dbPath = dbPath;

    if (!m_db.open()) {
        qDebug() << "Помилка відкриття БД:" << m_db.lastError().text();
        return false;
    }

    // На час перебудови таблиць зовнішні ключі вимкнено, як радить SQLite, а всередині транзакції цього не зробити.
    QSqlQuery pragma(m_db);
    if (!pragma.exec("PRAGMA foreign_keys = OFF;")) return false;

    // Одна транзакція: перерваний перший запуск не лишає бази без початкових даних.
    if (!m_db.transaction()) return false;
    const int tables = countTables();
    if (tables < 0 || !createTables() || !seedInitialData(tables == 0) || !m_db.commit()) {
        m_db.rollback();
        return false;
    }

    if (!pragma.exec("PRAGMA foreign_keys = ON;") || !pragma.exec("PRAGMA foreign_keys;")
        || !pragma.next() || pragma.value(0).toInt() != 1) {
        qDebug() << "Не вдалося ввімкнути контроль зовнішніх ключів";
        return false;
    }
    m_undoLog.open(m_db);  // без журналу програма працює, лише скасувати дію не можна
    return true;
}

// Повертає -1, якщо запит не вдався: зайняту іншою програмою базу не можна вважати новою.
int DatabaseManager::countTables() {
    QSqlQuery query(m_db);
    const bool ok = query.exec("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%';")
                    && query.next();
    if (!ok) qDebug() << "Не вдалося прочитати базу:" << query.lastError().text();
    return ok ? query.value(0).toInt() : -1;
}

void DatabaseManager::closeDatabase() {
    if (!m_db.isValid()) return;
    m_undoLog.close();
    const QString connection = m_db.connectionName();
    if (m_db.isOpen()) m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection);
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
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE);)"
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

// Бази версії 1.10.0 і старіших не мають підгруп і кількості студентів. Нові стовпці мають типові значення,
// а індекс зберігає назву, тому таку базу відкриє й попередня версія програми.
bool DatabaseManager::upgradeTables() {
    struct Column {
        const char *table;
        const char *name;
    };
    QSqlQuery query(m_db);
    for (const Column &c : {Column{"groups", "student_count"}, Column{"schedule", "subgroup"}}) {
        if (m_db.record(c.table).contains(c.name)) continue;
        if (!query.exec(QString("ALTER TABLE %1 ADD COLUMN %2 INTEGER NOT NULL DEFAULT 0 CHECK(%2 >= 0);").arg(c.table, c.name))) {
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
        const QStringList seed = {
            "INSERT INTO groups (name) VALUES ('КІ-106'), ('КН-223'), ('КІ-405');",
            "INSERT INTO teachers (full_name, department) VALUES ('Марцюк О. В.', 'Системного програмування'), ('Геник М. С.', 'Інформатики');",
            "INSERT INTO classrooms (room_number, capacity) VALUES ('201', 30), ('204', 40), ('312', 25);",
            "INSERT INTO subjects (name, color_hex) VALUES ('Системне програмування', '#4CAF50'), ('Основи C++', '#2196F3'), ('Бази даних', '#FF9800');"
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

// Після повного читання помилки немає; є вона, якщо запит не виконався або обірвався посередині.
// Після невдалого prepare() запит не виконують: exec() замінив би справжню причину збою.
void DatabaseManager::checkRead(const QSqlQuery &query) {
    if (!query.lastError().isValid()) return;
    qDebug() << "Помилка читання бази:" << query.lastError().text();
    if (m_readError.isEmpty()) m_readError = query.lastError().text();
}

// Порушене обмеження стосується одного запису, а заповнений диск чи зайнята база - усієї дії. Через тригери журналу
// SQLite скасовує після такого збою лише один запис, тому транзакцію завершуємо самі: про це каже transactionActive().
void DatabaseManager::abortAfterFailure(const QSqlError &error) {
    constexpr int SqliteConstraint = 19;
    if ((error.nativeErrorCode().toInt() & 0xFF) != SqliteConstraint) m_db.rollback();
}

// Усі зміни дії або жодної. На відміну від transaction(), працює й усередині транзакції імпорту.
bool DatabaseManager::runAtomic(const std::function<bool()> &action, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    if (!query.exec("SAVEPOINT change;")) {
        outErrorMessage = "Помилка бази даних: " + query.lastError().text();
        return false;
    }
    if (action()) {
        if (query.exec("RELEASE change;")) return true;
        outErrorMessage = "Помилка бази даних: " + query.lastError().text();
    }
    query.exec("ROLLBACK TO change;");
    query.exec("RELEASE change;");
    return false;
}

QList<GroupItem> DatabaseManager::getGroups() {
    QList<GroupItem> list;
    QSqlQuery query("SELECT g.id, g.name, g.student_count, (SELECT MAX(s.subgroup) FROM schedule s WHERE s.group_id = g.id) "
                    "FROM groups g ORDER BY g.id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt(), query.value(3).toInt()});
    }
    checkRead(query);
    sortByName(list, [](const GroupItem &g) { return g.name; });
    return list;
}

QList<TeacherItem> DatabaseManager::getTeachers() {
    QList<TeacherItem> list;
    QSqlQuery query("SELECT id, full_name, department FROM teachers ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    sortByName(list, [](const TeacherItem &t) { return t.name; });
    return list;
}

QList<ClassroomItem> DatabaseManager::getClassrooms() {
    QList<ClassroomItem> list;
    QSqlQuery query("SELECT id, room_number, capacity FROM classrooms ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt()});
    }
    checkRead(query);
    sortByName(list, [](const ClassroomItem &c) { return c.roomNumber; });
    return list;
}

QList<SubjectItem> DatabaseManager::getSubjects() {
    QList<SubjectItem> list;
    QSqlQuery query("SELECT id, name, color_hex FROM subjects ORDER BY id;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    sortByName(list, [](const SubjectItem &s) { return s.name; });
    return list;
}

QList<BellItem> DatabaseManager::getBellSchedule() {
    QList<BellItem> list;
    QSqlQuery query("SELECT pair_number, start_time, end_time FROM bells ORDER BY pair_number;", m_db);
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toString()});
    }
    checkRead(query);
    return list;
}

bool DatabaseManager::runSave(int id, const QString &insertSql, const QString &updateSql, const QVariantMap &values,
                              const QString &duplicateMessage, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    query.prepare(id > 0 ? updateSql : insertSql);
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        query.bindValue(":" + it.key(), it.value());
    }
    if (id > 0) query.bindValue(":id", id);

    if (!query.exec()) {
        const QString text = query.lastError().text();
        outErrorMessage = text.contains("UNIQUE", Qt::CaseInsensitive)
                              ? duplicateMessage
                              : "Помилка бази даних: " + text;
        abortAfterFailure(query.lastError());
        return false;
    }
    return true;
}

bool DatabaseManager::saveGroup(int id, const QString &name, int students, QString &outErrorMessage) {
    if (name.trimmed().isEmpty()) {
        outErrorMessage = "Назва групи не може бути порожньою.";
        return false;
    }
    return runSave(id,
                   "INSERT INTO groups (name, student_count) VALUES (:name, :students);",
                   "UPDATE groups SET name = :name, student_count = :students WHERE id = :id;",
                   {{"name", name.trimmed()}, {"students", qMax(0, students)}},
                   "Група з такою назвою вже існує.", outErrorMessage);
}

bool DatabaseManager::saveTeacher(int id, const QString &fullName, const QString &department, QString &outErrorMessage) {
    if (fullName.trimmed().isEmpty()) {
        outErrorMessage = "ПІБ викладача не може бути порожнім.";
        return false;
    }
    return runSave(id,
                   "INSERT INTO teachers (full_name, department) VALUES (:name, :dept);",
                   "UPDATE teachers SET full_name = :name, department = :dept WHERE id = :id;",
                   {{"name", fullName.trimmed()}, {"dept", department.trimmed()}},
                   "Такий викладач вже існує.", outErrorMessage);
}

bool DatabaseManager::saveClassroom(int id, const QString &roomNumber, int capacity, QString &outErrorMessage) {
    if (roomNumber.trimmed().isEmpty()) {
        outErrorMessage = "Номер аудиторії не може бути порожнім.";
        return false;
    }
    return runSave(id,
                   "INSERT INTO classrooms (room_number, capacity) VALUES (:room, :cap);",
                   "UPDATE classrooms SET room_number = :room, capacity = :cap WHERE id = :id;",
                   {{"room", roomNumber.trimmed()}, {"cap", capacity > 0 ? capacity : 30}},
                   "Аудиторія з таким номером вже існує.", outErrorMessage);
}

bool DatabaseManager::saveSubject(int id, const QString &name, const QString &colorHex, QString &outErrorMessage) {
    if (name.trimmed().isEmpty()) {
        outErrorMessage = "Назва предмета не може бути порожньою.";
        return false;
    }
    const QString color = QColor::isValidColorName(colorHex) ? colorHex : QString("#4CAF50");
    return runSave(id,
                   "INSERT INTO subjects (name, color_hex) VALUES (:name, :color);",
                   "UPDATE subjects SET name = :name, color_hex = :color WHERE id = :id;",
                   {{"name", name.trimmed()}, {"color", color}},
                   "Такий предмет вже існує.", outErrorMessage);
}

bool DatabaseManager::deleteEntity(Entity entity, int id, QString &outErrorMessage) {
    if (id <= 0) {
        outErrorMessage = "Некоректний ідентифікатор запису.";
        return false;
    }

    return runAtomic([&] {
        QSqlQuery query(m_db);
        query.prepare(QString("DELETE FROM %1 WHERE id = :id;").arg(tableOf(entity)));
        query.bindValue(":id", id);
        if (!query.exec()) {
            outErrorMessage = "Помилка видалення: " + query.lastError().text();
            return false;
        }
        if (query.numRowsAffected() <= 0) {
            outErrorMessage = "Запис не знайдено.";
            return false;
        }
        // Рядок плану без жодної групи нікому не потрібен.
        if (entity == Entity::Group && !query.exec("DELETE FROM plan_items WHERE id NOT IN (SELECT plan_id FROM plan_groups);")) {
            outErrorMessage = "Помилка видалення: " + query.lastError().text();
            return false;
        }
        return true;
    }, outErrorMessage);
}

QList<PlanItem> DatabaseManager::getPlanItems() {
    QHash<int, QStringList> names;
    QHash<int, QHash<QString, int>> ids;
    QSqlQuery groups("SELECT p.plan_id, g.id, g.name FROM plan_groups p JOIN groups g ON p.group_id = g.id;", m_db);
    while (groups.next()) {
        const int plan = groups.value(0).toInt();
        names[plan] << groups.value(2).toString();
        ids[plan].insert(groups.value(2).toString(), groups.value(1).toInt());
    }
    checkRead(groups);

    QList<PlanItem> list;
    QSqlQuery query(R"(SELECT p.id, p.subject_id, p.teacher_id, p.classroom_id, p.subgroup, p.pairs_per_two_weeks,
                              s.name, t.full_name, c.room_number, s.color_hex
                       FROM plan_items p JOIN subjects s ON p.subject_id = s.id JOIN teachers t ON p.teacher_id = t.id
                       LEFT JOIN classrooms c ON p.classroom_id = c.id ORDER BY p.id;)", m_db);
    while (query.next()) {
        PlanItem item;
        item.id = query.value(0).toInt();
        item.subjectId = query.value(1).toInt();
        item.teacherId = query.value(2).toInt();
        item.classroomId = query.value(3).toInt();
        item.subgroup = query.value(4).toInt();
        item.pairsPerTwoWeeks = query.value(5).toInt();
        item.subjectName = query.value(6).toString();
        item.teacherName = query.value(7).toString();
        item.roomNumber = query.value(8).toString();
        item.colorHex = query.value(9).toString();
        item.groupNames = names.value(item.id);
        sortNames(item.groupNames);
        for (const QString &name : item.groupNames) item.groupIds << ids[item.id].value(name);
        if (!item.groupIds.isEmpty()) list.append(item);
    }
    checkRead(query);
    sortByName(list, [](const PlanItem &p) { return p.subjectName; });
    sortByName(list, [](const PlanItem &p) { return p.groupNames.join(", "); });
    return list;
}

bool DatabaseManager::savePlanItem(const PlanItem &item, QString &outErrorMessage) {
    if (item.groupIds.isEmpty() || item.subjectId <= 0 || item.teacherId <= 0) {
        outErrorMessage = "Позначте хоча б одну групу, виберіть предмет і викладача.";
        return false;
    }
    QList<int> groupIds = item.groupIds;
    std::sort(groupIds.begin(), groupIds.end());

    QSqlQuery query(m_db);
    query.prepare(R"(SELECT 1 FROM plan_items p WHERE p.id != :id AND p.subject_id = :subject AND p.teacher_id = :teacher
                      AND p.subgroup = :subgroup AND COALESCE(p.classroom_id, 0) = :room
                      AND (SELECT group_concat(group_id) FROM (SELECT group_id FROM plan_groups WHERE plan_id = p.id ORDER BY group_id)) = :groups;)");
    query.bindValue(":id", item.id);
    query.bindValue(":subject", item.subjectId);
    query.bindValue(":teacher", item.teacherId);
    query.bindValue(":subgroup", item.subgroup);
    query.bindValue(":room", item.classroomId);
    query.bindValue(":groups", idList(groupIds));
    if (!query.exec()) {
        outErrorMessage = "Помилка бази даних: " + query.lastError().text();
        return false;
    }
    if (query.next()) {
        outErrorMessage = "Такий рядок у плані вже є. Змініть у ньому кількість пар.";
        return false;
    }
    query.finish();

    return runAtomic([&] {
        query.prepare(item.id > 0 ? "UPDATE plan_items SET subject_id = :subject, teacher_id = :teacher, classroom_id = :room, "
                                    "subgroup = :subgroup, pairs_per_two_weeks = :pairs WHERE id = :id;"
                                  : "INSERT INTO plan_items (subject_id, teacher_id, classroom_id, subgroup, pairs_per_two_weeks) "
                                    "VALUES (:subject, :teacher, :room, :subgroup, :pairs);");
        query.bindValue(":subject", item.subjectId);
        query.bindValue(":teacher", item.teacherId);
        query.bindValue(":room", item.classroomId > 0 ? QVariant(item.classroomId) : QVariant());
        query.bindValue(":subgroup", item.subgroup);
        query.bindValue(":pairs", item.pairsPerTwoWeeks);
        if (item.id > 0) query.bindValue(":id", item.id);
        bool ok = query.exec();
        const int id = item.id > 0 ? item.id : query.lastInsertId().toInt();
        ok = ok && query.exec(QString("DELETE FROM plan_groups WHERE plan_id = %1;").arg(id));
        for (int groupId : groupIds) {
            ok = ok && query.exec(QString("INSERT INTO plan_groups (plan_id, group_id) VALUES (%1, %2);").arg(id).arg(groupId));
        }
        if (!ok) {
            outErrorMessage = "Помилка бази даних: " + query.lastError().text();
            abortAfterFailure(query.lastError());
        }
        return ok;
    }, outErrorMessage);
}

bool DatabaseManager::deletePlanItem(int id, QString &outErrorMessage) {
    QSqlQuery query(m_db);
    if (query.exec(QString("DELETE FROM plan_items WHERE id = %1;").arg(id)) && query.numRowsAffected() > 0) return true;
    outErrorMessage = query.lastError().isValid() ? "Помилка бази даних: " + query.lastError().text() : QString("Рядок плану не знайдено.");
    return false;
}

int DatabaseManager::countPlanItems(Entity entity, int id) {
    const QString condition = entity == Entity::Group ? QString("id IN (SELECT plan_id FROM plan_groups WHERE group_id = %1)")
                                                      : QString(scheduleColumnOf(entity)) + " = %1";
    QSqlQuery query(m_db);
    return query.exec("SELECT COUNT(*) FROM plan_items WHERE " + condition.arg(id)) && query.next() ? query.value(0).toInt() : -1;
}

int DatabaseManager::countLessons(Entity entity, int id) {
    return countLessonsWhere(scheduleColumnOf(entity), id);
}

int DatabaseManager::countLessonsOnDay(int day) {
    return countLessonsWhere("day_of_week", day);
}

int DatabaseManager::countLessonsWhere(const char *column, int value) {
    QSqlQuery query(m_db);
    query.prepare(QString("SELECT COUNT(*) FROM (SELECT DISTINCT subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup "
                          "FROM schedule WHERE %1 = :value);").arg(column));
    query.bindValue(":value", value);
    return (query.exec() && query.next()) ? query.value(0).toInt() : -1;
}

GroupSubjects DatabaseManager::getGroupSubjects() {
    GroupSubjects subjects;
    QSqlQuery query("SELECT group_id, subject_id FROM group_subjects;", m_db);
    while (query.next()) subjects[query.value(0).toInt()].insert(query.value(1).toInt());
    checkRead(query);
    return subjects;
}

bool DatabaseManager::saveGroupSubjects(const GroupSubjects &subjects, QString &outErrorMessage) {
    return runAtomic([&] {
        QSqlQuery query(m_db);
        bool ok = true;
        for (auto it = subjects.cbegin(); it != subjects.cend(); ++it) {
            ok = ok && query.exec(QString("DELETE FROM group_subjects WHERE group_id = %1;").arg(it.key()));
            for (int subjectId : it.value()) {
                ok = ok && query.exec(QString("INSERT INTO group_subjects (group_id, subject_id) VALUES (%1, %2);").arg(it.key()).arg(subjectId));
            }
        }
        if (!ok) {
            outErrorMessage = "Помилка бази даних: " + query.lastError().text();
            abortAfterFailure(query.lastError());
        }
        return ok;
    }, outErrorMessage);
}

BusyTimes DatabaseManager::getTeacherBusyTimes(int teacherId) {
    BusyTimes times;
    QSqlQuery query(m_db);
    const bool prepared = query.prepare("SELECT day_of_week, pair_number FROM teacher_busy_times WHERE teacher_id = :id;");
    query.bindValue(":id", teacherId);
    if (prepared) query.exec();
    while (query.next()) times.insert(qMakePair(query.value(0).toInt(), query.value(1).toInt()));
    checkRead(query);
    return times;
}

bool DatabaseManager::saveTeacherBusyTimes(int teacherId, const BusyTimes &times, QString &outErrorMessage) {
    if (!m_db.transaction()) {
        outErrorMessage = "Помилка бази даних: " + m_db.lastError().text();
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM teacher_busy_times WHERE teacher_id = :id;");
    query.bindValue(":id", teacherId);
    bool ok = query.exec();
    if (ok) ok = query.prepare("INSERT INTO teacher_busy_times (teacher_id, day_of_week, pair_number) VALUES (:id, :day, :pair);");
    for (const auto &time : times) {
        if (!ok) break;
        query.bindValue(":id", teacherId);
        query.bindValue(":day", time.first);
        query.bindValue(":pair", time.second);
        ok = query.exec();
    }
    if (!ok) outErrorMessage = "Помилка бази даних: " + query.lastError().text();
    if (ok && !m_db.commit()) {
        outErrorMessage = "Помилка бази даних: " + m_db.lastError().text();
        ok = false;
    }
    if (!ok) m_db.rollback();
    return ok;
}

QList<ClassroomItem> DatabaseManager::getFreeClassrooms(int dayOfWeek, int pairNumber, int weekType, const QList<int> &excludeRecordIds) {
    QList<ClassroomItem> list;
    QSqlQuery query(m_db);
    const bool prepared = query.prepare(QString(R"(
        SELECT c.id, c.room_number, c.capacity FROM classrooms c
        WHERE c.id NOT IN (
            SELECT s.classroom_id FROM schedule s
            WHERE s.id NOT IN (%1) AND s.day_of_week = :day AND s.pair_number = :pair
              AND (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type))
        ORDER BY c.id;
    )").arg(idList(excludeRecordIds)));
    query.bindValue(":day", dayOfWeek);
    query.bindValue(":pair", pairNumber);
    query.bindValue(":w_all", weekType);
    query.bindValue(":w_type", weekType);

    if (prepared) query.exec();
    while (query.next()) {
        list.append({query.value(0).toInt(), query.value(1).toString(), query.value(2).toInt()});
    }
    checkRead(query);
    sortByName(list, [](const ClassroomItem &c) { return c.roomNumber; });
    std::stable_sort(list.begin(), list.end(), [](const ClassroomItem &a, const ClassroomItem &b) { return a.capacity < b.capacity; });
    return list;
}

// Заняття на парах, яких немає в дзвінках (зі старого імпорту), не мають блокувати зміну наявних пар.
int DatabaseManager::maxUsedPair() {
    QSqlQuery query("SELECT COALESCE(MAX(pair_number), 0) FROM schedule "
                    "WHERE pair_number IN (SELECT pair_number FROM bells);", m_db);
    return query.next() ? query.value(0).toInt() : -1;
}

int DatabaseManager::maxWeekType() {
    QSqlQuery query("SELECT COALESCE(MAX(week_type), 0) FROM schedule;", m_db);
    const int type = query.next() ? query.value(0).toInt() : 0;
    checkRead(query);
    return type;
}

int DatabaseManager::studyDays() {
    if (setting("saturday") == "1") return MaxWeekDays;
    QSqlQuery query("SELECT EXISTS (SELECT 1 FROM schedule WHERE day_of_week > 5);", m_db);
    const bool used = query.next() && query.value(0).toBool();
    checkRead(query);
    return used ? MaxWeekDays : WeekDays;
}

QList<QDate> SaturdayPeriod::saturdays() const {
    QList<QDate> dates;
    if (!isLimited()) return dates;
    for (QDate d = from.addDays((Qt::Saturday - from.dayOfWeek() + 7) % 7); d <= to; d = d.addDays(7)) dates << d;
    return dates;
}

QString SaturdayPeriod::text() const {
    if (!isLimited()) return QString();
    const QString format = from.year() == to.year() ? "dd.MM" : "dd.MM.yyyy";
    return from.toString(format) + " - " + to.toString(format);
}

// Обидві дати лежать в одному записі, щоб період не міг зберегтися наполовину.
SaturdayPeriod DatabaseManager::saturdayPeriod() {
    const QStringList dates = setting("saturdayPeriod").split('/');
    const SaturdayPeriod period{QDate::fromString(dates.value(0), Qt::ISODate), QDate::fromString(dates.value(1), Qt::ISODate)};
    return period.saturdays().isEmpty() ? SaturdayPeriod() : period;
}

bool DatabaseManager::saveSaturday(bool enabled, const SaturdayPeriod &period) {
    const QString dates = enabled && period.isLimited()
                              ? period.from.toString(Qt::ISODate) + '/' + period.to.toString(Qt::ISODate) : QString("");
    if (!m_db.transaction()) return false;
    if (saveSetting("saturday", enabled ? "1" : "0") && saveSetting("saturdayPeriod", dates) && m_db.commit()) return true;
    m_db.rollback();
    return false;
}

bool DatabaseManager::updateBellSchedule(const QList<BellItem> &bells, QString &outErrorMessage) {
    if (bells.isEmpty()) {
        outErrorMessage = "Розклад дзвінків не може бути порожнім.";
        return false;
    }

    QSqlQuery query(m_db);
    const int usedPair = maxUsedPair();
    if (usedPair < 0) {
        outErrorMessage = "Не вдалося перевірити, які пари використовуються. Дзвінки не змінено.";
        return false;
    }
    if (usedPair > bells.size()) {
        outErrorMessage = QString("У розкладі вже є заняття на %1-й парі. Видалення пар, що використовуються, неможливе.")
                              .arg(usedPair);
        return false;
    }

    if (!m_db.transaction()) {
        outErrorMessage = m_db.lastError().text();
        return false;
    }
    if (!query.exec("DELETE FROM bells;")) {
        outErrorMessage = query.lastError().text();
        m_db.rollback();
        return false;
    }

    query.prepare("INSERT INTO bells (pair_number, start_time, end_time) VALUES (:p, :s, :e);");
    for (const auto &b : bells) {
        query.bindValue(":p", b.pairNumber);
        query.bindValue(":s", b.startTime);
        query.bindValue(":e", b.endTime);
        if (!query.exec()) {
            outErrorMessage = query.lastError().text();
            m_db.rollback();
            return false;
        }
    }

    if (!m_db.commit()) {
        outErrorMessage = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}

QString DatabaseManager::findConflict(const ScheduleRecord &record) {
    struct Check {
        const char *column;
        int value;
        int subgroup;  // різні підгрупи займаються одночасно, але викладач і аудиторія в них мають бути різні
        const char *message;
    };

    const Check checks[] = {
        {"s.teacher_id", record.teacherId, 0, "Конфлікт: викладач вже веде пару у групи %1 у цей час!"},
        {"s.classroom_id", record.classroomId, 0, "Конфлікт: аудиторія вже зайнята групою %1 у цей час!"},
        {"s.group_id", record.groupId, record.subgroup, "Конфлікт: у групи %1 вже є пара у цей час!"}
    };

    for (const auto &c : checks) {
        QSqlQuery query(m_db);
        query.prepare(QString("SELECT g.name, s.subgroup FROM schedule s JOIN groups g ON s.group_id = g.id "
                              "WHERE %1 = :value AND s.id != :self AND s.day_of_week = :day AND s.pair_number = :pair "
                              "AND (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type) "
                              "AND (s.subgroup = 0 OR :sub_all = 0 OR s.subgroup = :sub) "
                              // Та сама пара іншої групи: групи займаються разом, це потік, а не конфлікт.
                              "AND NOT (s.group_id != :group AND s.subject_id = :subject AND s.teacher_id = :teacher "
                              "AND s.classroom_id = :room AND s.week_type = :w_same AND s.subgroup = :sub_same) LIMIT 1;")
                          .arg(c.column));
        query.bindValue(":value", c.value);
        query.bindValue(":self", record.id);
        query.bindValue(":day", record.dayOfWeek);
        query.bindValue(":pair", record.pairNumber);
        query.bindValue(":w_all", record.weekType);
        query.bindValue(":w_type", record.weekType);
        query.bindValue(":sub_all", c.subgroup);
        query.bindValue(":sub", c.subgroup);
        query.bindValue(":group", record.groupId);
        query.bindValue(":subject", record.subjectId);
        query.bindValue(":teacher", record.teacherId);
        query.bindValue(":room", record.classroomId);
        query.bindValue(":w_same", record.weekType);
        query.bindValue(":sub_same", record.subgroup);

        if (!query.exec())
            return "Помилка бази даних: " + query.lastError().text();
        if (query.next())
            return QString::fromUtf8(c.message).arg(groupLabel(query.value(0).toString(), query.value(1).toInt()));
    }
    return QString();
}

bool DatabaseManager::addScheduleRecord(const ScheduleRecord &record, QString &outErrorMessage) {
    if (record.groupId <= 0 || record.subjectId <= 0 || record.teacherId <= 0 || record.classroomId <= 0) {
        outErrorMessage = "Заповніть усі поля: група, предмет, викладач та аудиторія.";
        return false;
    }

    outErrorMessage = findConflict(record);
    if (!outErrorMessage.isEmpty())
        return false;

    QSqlQuery query(m_db);
    query.prepare("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup) "
                  "VALUES (:g_id, :s_id, :t_id, :c_id, :day, :pair, :w_type, :sub);");
    query.bindValue(":g_id", record.groupId);
    query.bindValue(":s_id", record.subjectId);
    query.bindValue(":t_id", record.teacherId);
    query.bindValue(":c_id", record.classroomId);
    query.bindValue(":day", record.dayOfWeek);
    query.bindValue(":pair", record.pairNumber);
    query.bindValue(":w_type", record.weekType);
    query.bindValue(":sub", record.subgroup);

    if (!query.exec()) {
        outErrorMessage = "Помилка бази даних: " + query.lastError().text();
        abortAfterFailure(query.lastError());
        return false;
    }
    return true;
}

bool DatabaseManager::saveLesson(const ScheduleRecord &lesson, const QList<int> &groupIds, const QList<int> &replacedIds,
                                 QString &outErrorMessage) {
    if (groupIds.isEmpty()) {
        outErrorMessage = "Позначте хоча б одну групу.";
        return false;
    }
    QList<ScheduleRecord> records;
    for (int groupId : groupIds) {
        records.append(lesson);
        records.last().groupId = groupId;
    }
    return replaceRecords(replacedIds, records, outErrorMessage);
}

bool DatabaseManager::replaceRecords(const QList<int> &replacedIds, const QList<ScheduleRecord> &records, QString &outErrorMessage) {
    if (!m_db.transaction()) {
        outErrorMessage = "Помилка бази даних: " + m_db.lastError().text();
        return false;
    }

    // Старі записи прибираємо до перевірки: інакше пара конфліктувала б сама із собою.
    bool ok = replacedIds.isEmpty() || deleteScheduleRecords(replacedIds);
    if (!ok) outErrorMessage = "Не вдалося замінити пару: її вже видалено або база недоступна.";
    for (int i = 0; ok && i < records.size(); ++i) ok = addScheduleRecord(records[i], outErrorMessage);
    if (ok && !m_db.commit()) {
        outErrorMessage = "Помилка бази даних: " + m_db.lastError().text();
        ok = false;
    }
    if (!ok) m_db.rollback();
    return ok;
}

bool DatabaseManager::getScheduleRecord(int recordId, ScheduleRecord &outRecord) {
    QSqlQuery query(m_db);
    const bool prepared = query.prepare("SELECT id, group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup "
                  "FROM schedule WHERE id = :id;");
    query.bindValue(":id", recordId);
    if (!prepared || !query.exec() || !query.next()) {
        checkRead(query);
        return false;
    }

    outRecord.id = query.value(0).toInt();
    outRecord.groupId = query.value(1).toInt();
    outRecord.subjectId = query.value(2).toInt();
    outRecord.teacherId = query.value(3).toInt();
    outRecord.classroomId = query.value(4).toInt();
    outRecord.dayOfWeek = query.value(5).toInt();
    outRecord.pairNumber = query.value(6).toInt();
    outRecord.weekType = query.value(7).toInt();
    outRecord.subgroup = query.value(8).toInt();
    return true;
}

QList<ScheduleRecord> DatabaseManager::loadSchedule(const QString &filterColumn, int filterId, int weekType) {
    QList<ScheduleRecord> list;

    QString sql = R"SQL(
        SELECT s.id, s.group_id, s.subject_id, s.teacher_id, s.classroom_id,
               s.day_of_week, s.pair_number, s.week_type,
               sub.name, t.full_name, c.room_number, sub.color_hex, g.name,
               (SELECT group_concat(g2.name, char(31)) FROM schedule s2 JOIN groups g2 ON s2.group_id = g2.id
                WHERE s2.day_of_week = s.day_of_week AND s2.pair_number = s.pair_number AND s2.week_type = s.week_type
                  AND s2.subject_id = s.subject_id AND s2.teacher_id = s.teacher_id AND s2.classroom_id = s.classroom_id
                  AND s2.subgroup = s.subgroup),
               s.subgroup, g.student_count, (SELECT MAX(s3.subgroup) FROM schedule s3 WHERE s3.group_id = s.group_id), c.capacity,
               EXISTS (SELECT 1 FROM teacher_busy_times b WHERE b.teacher_id = s.teacher_id AND b.day_of_week = s.day_of_week
                       AND b.pair_number IN (0, s.pair_number))
        FROM schedule s
        JOIN subjects sub ON s.subject_id = sub.id
        JOIN teachers t ON s.teacher_id = t.id
        JOIN classrooms c ON s.classroom_id = c.id
        JOIN groups g ON s.group_id = g.id
        WHERE (s.week_type = 0 OR :w_all = 0 OR s.week_type = :w_type)
    )SQL";
    if (!filterColumn.isEmpty()) {
        sql += QString(" AND %1 = :filter").arg(filterColumn);
    }
    sql += " ORDER BY s.day_of_week, s.pair_number, s.week_type, s.subgroup;";

    QSqlQuery query(m_db);
    const bool prepared = query.prepare(sql);
    query.bindValue(":w_all", weekType);
    query.bindValue(":w_type", weekType);
    if (!filterColumn.isEmpty()) query.bindValue(":filter", filterId);

    if (prepared) query.exec();
    while (query.next()) {
        ScheduleRecord r;
        r.id = query.value(0).toInt();
        r.groupId = query.value(1).toInt();
        r.subjectId = query.value(2).toInt();
        r.teacherId = query.value(3).toInt();
        r.classroomId = query.value(4).toInt();
        r.dayOfWeek = query.value(5).toInt();
        r.pairNumber = query.value(6).toInt();
        r.weekType = query.value(7).toInt();
        r.subjectName = query.value(8).toString();
        r.teacherName = query.value(9).toString();
        r.roomNumber = query.value(10).toString();
        r.colorHex = query.value(11).toString();
        r.groupName = query.value(12).toString();
        r.groupNames = query.value(13).toString().split(QChar(31));
        r.groupNames.removeDuplicates();  // у старих базах трапляються однакові записи однієї групи
        if (r.groupNames.size() > 1) sortNames(r.groupNames);
        r.subgroup = query.value(14).toInt();
        r.students = studentsOnLesson(query.value(15).toInt(), query.value(16).toInt(), r.subgroup);
        r.roomCapacity = query.value(17).toInt();
        r.teacherUnavailable = query.value(18).toBool();
        list.append(r);
    }
    checkRead(query);
    return list;
}

QList<ScheduleRecord> DatabaseManager::getScheduleForEntity(Entity entity, int id, int weekType) {
    switch (entity) {
    case Entity::Group: return loadSchedule("s.group_id", id, weekType);
    case Entity::Teacher: return loadSchedule("s.teacher_id", id, weekType);
    case Entity::Classroom: return loadSchedule("s.classroom_id", id, weekType);
    default: return loadSchedule("s.subject_id", id, weekType);
    }
}

QList<ScheduleRecord> DatabaseManager::getScheduleForGroup(int groupId, int weekType) {
    return loadSchedule("s.group_id", groupId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getScheduleForTeacher(int teacherId, int weekType) {
    return loadSchedule("s.teacher_id", teacherId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getScheduleForClassroom(int classroomId, int weekType) {
    return loadSchedule("s.classroom_id", classroomId, weekType);
}

QList<ScheduleRecord> DatabaseManager::getLessonRecords(const ScheduleRecord &lesson) {
    QList<ScheduleRecord> records;
    for (const auto &r : loadSchedule("s.teacher_id", lesson.teacherId, lesson.weekType)) {
        if (sameLesson(r, lesson)) records.append(r);
    }
    return records;
}

QList<ScheduleRecord> DatabaseManager::getAllScheduleRecords() {
    return loadSchedule(QString(), 0, 0);
}

bool DatabaseManager::deleteScheduleForGroup(int groupId) {
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM schedule WHERE group_id = :id;");
    query.bindValue(":id", groupId);
    return query.exec();
}

QString DatabaseManager::setting(const QString &key) {
    QSqlQuery query(m_db);
    const bool prepared = query.prepare("SELECT value FROM settings WHERE key = :key;");
    query.bindValue(":key", key);
    const QString value = prepared && query.exec() && query.next() ? query.value(0).toString() : QString();
    checkRead(query);
    return value;
}

bool DatabaseManager::saveSetting(const QString &key, const QString &value) {
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO settings (key, value) VALUES (:key, :value);");
    query.bindValue(":key", key);
    query.bindValue(":value", value);
    return query.exec();
}

bool DatabaseManager::beginTransaction() {
    return m_db.transaction();
}

// Після збою диска транзакцію вже скасовано, і наступні записи зберігалися б поодинці.
// Вкладений BEGIN вдається лише тоді, коли транзакції вже немає.
bool DatabaseManager::transactionActive() {
    QSqlQuery query(m_db);
    if (!query.exec("BEGIN;")) return true;
    query.exec("ROLLBACK;");
    return false;
}

bool DatabaseManager::commitTransaction() {
    return m_db.commit();
}

void DatabaseManager::rollbackTransaction() {
    m_db.rollback();
}

bool DatabaseManager::deleteScheduleRecords(const QList<int> &recordIds) {
    QSqlQuery query(m_db);
    return query.exec(QString("DELETE FROM schedule WHERE id IN (%1);").arg(idList(recordIds)))
           && query.numRowsAffected() > 0;
}

bool DatabaseManager::backupTo(const QString &path, QString &outErrorMessage) {
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(m_dbPath).canonicalFilePath() && QFileInfo::exists(path)) {
        outErrorMessage = "Не можна зберегти копію поверх робочої бази.";
        return false;
    }
    if (QFileInfo::exists(path) && !QFileInfo(path).isWritable()) {
        outErrorMessage = "Файл захищено від запису: " + path;
        return false;
    }

    const QString tempPath = freePath(path + ".tmp");
    QString escaped = tempPath;
    escaped.replace("'", "''");
    QSqlQuery query(m_db);
    bool created = query.exec(QString("VACUUM INTO '%1';").arg(escaped));
    const QString vacuumError = query.lastError().text();
    if (!created) {
        QFile::remove(tempPath);
        created = QFile::copy(m_dbPath, tempPath);
    }

    if (!created) {
        QFile::remove(tempPath);
        outErrorMessage = "Не вдалося створити копію: " + vacuumError;
        return false;
    }

    // Стару копію відкладаємо, а не видаляємо, щоб повернути її, якщо записати нову не вдасться.
    const QString previousPath = freePath(path + ".old.tmp");
    const bool hadPrevious = QFile::exists(path);
    const bool replaced = (!hadPrevious || QFile::rename(path, previousPath)) && QFile::rename(tempPath, path);
    if (replaced) {
        QFile::remove(previousPath);
    } else {
        if (QFile::exists(previousPath)) QFile::rename(previousPath, path);
        QFile::remove(tempPath);
        outErrorMessage = "Не вдалося записати файл копії: " + path;
        return false;
    }
    return true;
}

bool DatabaseManager::isValidBackup(const QString &path) {
    if (!QFileInfo::exists(path)) return false;

    const QList<QPair<QString, QStringList>> required = {
        {"groups", {"id", "name"}},
        {"teachers", {"id", "full_name", "department"}},
        {"classrooms", {"id", "room_number", "capacity"}},
        {"subjects", {"id", "name", "color_hex"}},
        {"bells", {"pair_number", "start_time", "end_time"}},
        {"schedule", {"id", "group_id", "subject_id", "teacher_id", "classroom_id", "day_of_week", "pair_number", "week_type"}}
    };

    const QString connectionName = "smartschedule_backup_check";
    bool valid = false;
    {
        QSqlDatabase check = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        check.setDatabaseName(path);
        if (check.open()) {
            const QStringList tables = check.tables();
            valid = true;
            for (const auto &table : required) {
                const QSqlRecord columns = check.record(table.first);
                valid = valid && tables.contains(table.first);
                for (const QString &column : table.second) {
                    valid = valid && columns.contains(column);
                }
            }
            if (valid) {
                QSqlQuery query(check);
                valid = query.exec("PRAGMA integrity_check;") && query.next() && query.value(0).toString() == "ok";
            }
            check.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return valid;
}

bool DatabaseManager::restoreFrom(const QString &path, QString &outErrorMessage, QString *outPreviousPath) {
    if (outPreviousPath) outPreviousPath->clear();
    if (!QFileInfo::exists(path)) {
        outErrorMessage = "Файл копії не знайдено.";
        return false;
    }
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(m_dbPath).canonicalFilePath()) {
        outErrorMessage = "Оберіть файл, відмінний від поточної бази.";
        return false;
    }

    const QString currentPath = m_dbPath;
    const QString safetyPath = currentPath + ".before-restore";
    const QString incomingPath = freePath(currentPath + ".restore-new");
    const QString previousPath = freePath(currentPath + ".restore-old");

    // Копію готуємо поруч, доки робоча база ще ціла й відкрита.
    if (!QFile::copy(path, incomingPath)) {
        QFile::remove(incomingPath);
        outErrorMessage = "Не вдалося скопіювати файл копії. Поточну базу не змінено.";
        return false;
    }
    QFile::setPermissions(incomingPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    // Після збою поруч із базою лишається журнал; без нього SQLite не поверне дані до цілого стану.
    const QString journalPath = path + "-journal";
    const QString incomingJournal = incomingPath + "-journal";
    QFile::remove(incomingJournal);
    if (QFileInfo::exists(journalPath)) {
        if (!QFile::copy(journalPath, incomingJournal)) {
            QFile::remove(incomingPath);
            outErrorMessage = "Не вдалося скопіювати журнал копії. Поточну базу не змінено.";
            return false;
        }
        QFile::setPermissions(incomingJournal, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // Перевіряємо власну копію, щоб відновлення за журналом не змінило файл користувача.
    const bool valid = isValidBackup(incomingPath);
    QFile::remove(incomingJournal);
    if (!valid) {
        QFile::remove(incomingPath);
        outErrorMessage = "Файл не є коректною копією бази Clashless.";
        return false;
    }

    closeDatabase();

    // Після попередньої невдачі файла бази може не бути; тоді відкладати нічого.
    const bool hadCurrent = QFileInfo::exists(currentPath);
    if (hadCurrent && !QFile::rename(currentPath, previousPath)) {
        QFile::remove(incomingPath);
        outErrorMessage = connectToDatabase(currentPath)
                              ? "Не вдалося замінити файл бази даних. Поточну базу не змінено."
                              : "Не вдалося замінити файл бази даних і знову відкрити поточну базу.";
        return false;
    }

    if (QFile::rename(incomingPath, currentPath) && connectToDatabase(currentPath)) {
        if (hadCurrent) {
            // Якщо .before-restore зайнятий, попередня база лишається під тимчасовим іменем, і про це треба сказати.
            QFile::remove(safetyPath);
            const bool moved = QFile::rename(previousPath, safetyPath);
            if (outPreviousPath) *outPreviousPath = moved ? safetyPath : previousPath;
        }
        return true;
    }

    closeDatabase();
    QFile::remove(incomingPath);
    QFile::remove(currentPath);
    if (!hadCurrent) {
        outErrorMessage = "Не вдалося відкрити базу з копії, а файла поточної бази немає: " + currentPath;
    } else if (QFile::rename(previousPath, currentPath) && connectToDatabase(currentPath)) {
        outErrorMessage = "Не вдалося відкрити базу з копії. Повернуто попередню базу.";
    } else {
        outErrorMessage = "Не вдалося відновити базу. Попередні дані збережено у файлі: "
                          + (QFileInfo::exists(previousPath) ? previousPath : currentPath);
    }
    return false;
}
