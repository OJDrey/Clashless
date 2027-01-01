#include "databasemanager.h"
#include "language.h"
#include "databaseutils.h"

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

    // Одна транзакція: перерваний перший запуск не лишає бази без дзвінків і без позначки, що майстер ще не показано.
    if (!m_db.transaction()) return false;
    const int tables = countTables();
    if (tables < 0 || !createTables() || !seedBells()
        || (tables == 0 && !saveSetting("setupPending", "1")) || !m_db.commit()) {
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

void DatabaseManager::closeDatabase() {
    if (!m_db.isValid()) return;
    m_undoLog.close();
    const QString connection = m_db.connectionName();
    if (m_db.isOpen()) m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection);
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
        outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
        return false;
    }
    if (action()) {
        if (query.exec("RELEASE change;")) return true;
        outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
    }
    query.exec("ROLLBACK TO change;");
    query.exec("RELEASE change;");
    return false;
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

bool DatabaseManager::isEmpty() {
    QSqlQuery query(m_db);
    // Решта таблиць без цих порожня: їхні записи посилаються на групи, викладачів та інше.
    const bool read = query.exec("SELECT EXISTS(SELECT 1 FROM groups) OR EXISTS(SELECT 1 FROM teachers) OR EXISTS(SELECT 1 FROM classrooms) "
                                 "OR EXISTS(SELECT 1 FROM subjects) OR EXISTS(SELECT 1 FROM days_off);") && query.next();
    return read && query.value(0).toInt() == 0;
}

bool DatabaseManager::needsSetup() {
    return setting("setupPending") == "1" && isEmpty();
}

bool DatabaseManager::startOver(const std::function<bool()> &fill, QString &outErrorMessage) {
    const bool done = runAtomic([&] {
        QSqlQuery query(m_db);
        for (const char *table : {"lesson_changes", "substitutions", "schedule", "plan_groups", "plan_items", "group_subjects", "teacher_busy_times",
                                  "days_off", "groups", "teachers", "classrooms", "subjects", "bells", "settings"}) {
            if (query.exec(QString("DELETE FROM %1;").arg(table))) continue;
            outErrorMessage = Lang::tr("Помилка бази даних: ") + query.lastError().text();
            abortAfterFailure(query.lastError());
            return false;
        }
        if (!seedBells()) {
            outErrorMessage = Lang::tr("Помилка бази даних: ") + m_db.lastError().text();
            return false;
        }
        return fill();
    }, outErrorMessage);
    // Дати семестру в журнал не потрапляють, тому Ctrl+Z повернув би попередні дані лише частково.
    if (done) m_undoLog.clear();
    return done;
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
