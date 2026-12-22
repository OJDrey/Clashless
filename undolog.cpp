#include "undolog.h"
#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringList>

namespace {
constexpr int MaxSteps = 100;
}

bool UndoLog::open(const QSqlDatabase &db) {
    m_db = db;
    m_ready = createTriggers();
    m_lastRow = lastRow();
    m_fileVersion = fileVersion();
    return m_ready;
}

void UndoLog::close() {
    m_undo.clear();
    m_redo.clear();
    m_ready = false;
    m_db = QSqlDatabase();
}

// Стовпці беремо із самої бази, тому новій таблиці чи стовпцю окремий код не потрібен.
bool UndoLog::createTriggers() {
    QStringList statements = {
        "PRAGMA temp_store = MEMORY;",
        "CREATE TEMP TABLE undo_log (seq INTEGER PRIMARY KEY, command TEXT NOT NULL);"
    };
    for (const QString &table : m_db.tables()) {
        if (table == "settings" || table.startsWith("sqlite_")) continue;

        QStringList names, oldValues, assignments;
        const QSqlRecord columns = m_db.record(table);
        for (int i = 0; i < columns.count(); ++i) {
            const QString name = columns.fieldName(i);
            names << name;
            oldValues << QString("quote(OLD.%1)").arg(name);
            assignments << QString("'%1 = ' || quote(OLD.%1)").arg(name);
        }
        // Номер рядка зберігаємо й там, де немає свого id: за ним журнал знаходить рядок удруге.
        const QString trigger = "CREATE TEMP TRIGGER undo_%1_%2 AFTER %2 ON main.%1 BEGIN INSERT INTO undo_log (command) VALUES (%3); END;";
        statements << trigger.arg(table, "INSERT", QString("'DELETE FROM %1 WHERE rowid = ' || NEW.rowid").arg(table))
                   << trigger.arg(table, "UPDATE", QString("'UPDATE %1 SET ' || %2 || ' WHERE rowid = ' || NEW.rowid")
                                                       .arg(table, assignments.join(" || ', ' || ")))
                   << trigger.arg(table, "DELETE", QString("'INSERT INTO %1 (rowid, %2) VALUES (' || OLD.rowid || ', ' || %3 || ')'")
                                                       .arg(table, names.join(", "), oldValues.join(" || ', ' || ")));
    }

    QSqlQuery query(m_db);
    for (const QString &sql : statements) {
        if (query.exec(sql)) continue;
        qDebug() << "Скасування дій недоступне:" << query.lastError().text();
        return false;
    }
    return true;
}

qint64 UndoLog::lastRow() const {
    QSqlQuery query(m_db);
    return m_ready && query.exec("SELECT MAX(seq) FROM undo_log;") && query.next() ? query.value(0).toLongLong() : 0;
}

// Число змінюється, коли до бази записала інша копія програми.
int UndoLog::fileVersion() const {
    QSqlQuery query(m_db);
    return m_ready && query.exec("PRAGMA data_version;") && query.next() ? query.value(0).toInt() : 0;
}

// Обернені команди правильні лише для того стану бази, у якому їх записано.
bool UndoLog::outdated() const {
    return fileVersion() != m_fileVersion || lastRow() != m_lastRow;
}

void UndoLog::forget(const Step &step) {
    QSqlQuery query(m_db);
    query.exec(QString("DELETE FROM undo_log WHERE seq BETWEEN %1 AND %2;").arg(step.first).arg(step.last));
}

void UndoLog::clear() {
    m_undo.clear();
    m_redo.clear();
    QSqlQuery(m_db).exec("DELETE FROM undo_log;");
    m_lastRow = lastRow();
    m_fileVersion = fileVersion();
}

void UndoLog::beginStep(const QString &name) {
    if (m_depth++ > 0 || !m_ready) return;
    if (outdated()) clear();
    m_name = name;
}

void UndoLog::endStep() {
    if (--m_depth > 0 || !m_ready) return;
    if (fileVersion() != m_fileVersion) {
        clear();
        return;
    }
    const qint64 last = lastRow();
    if (last <= m_lastRow) return;  // дію скасовано або вона нічого не змінила

    m_undo.append(Step{m_name, m_lastRow + 1, last});
    m_lastRow = last;
    for (const Step &step : m_redo) forget(step);
    m_redo.clear();
    if (m_undo.size() > MaxSteps) forget(m_undo.takeFirst());
}

// Під час виконання обернених команд тригери записують обернені вже до них, і так з'являється крок для протилежної дії.
UndoLog::Result UndoLog::replay(QList<Step> &from, QList<Step> &to, QString &outErrorMessage) {
    if (!m_ready || from.isEmpty()) return Result::Nothing;
    if (outdated()) {
        clear();
        return Result::Outdated;
    }
    if (!m_db.transaction()) {
        outErrorMessage = m_db.lastError().text();
        return Result::Failed;
    }

    const Step step = from.last();
    QSqlQuery query(m_db);
    QStringList commands;
    bool ok = query.exec(QString("SELECT command FROM undo_log WHERE seq BETWEEN %1 AND %2 ORDER BY seq DESC;").arg(step.first).arg(step.last));
    while (query.next()) commands << query.value(0).toString();
    // Посилання перевіряються в кінці: видалений запис повертається разом зі своїми заняттями, у будь-якому порядку.
    ok = ok && query.exec("PRAGMA defer_foreign_keys = ON;");
    if (ok) forget(step);
    const qint64 before = lastRow();
    for (const QString &command : commands) ok = ok && query.exec(command);
    if (!ok) outErrorMessage = query.lastError().text();
    query.finish();

    if (ok && !m_db.commit()) {
        outErrorMessage = m_db.lastError().text();
        ok = false;
    }
    // Разом зі змінами скасовано й запис до журналу, тому крок лишається і його можна повторити.
    if (!ok) {
        m_db.rollback();
        return Result::Failed;
    }

    from.removeLast();
    m_lastRow = lastRow();
    to.append(Step{step.name, before + 1, m_lastRow});
    return Result::Done;
}
