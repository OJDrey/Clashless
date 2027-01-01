#ifndef UNDOLOG_H
#define UNDOLOG_H

#include <QList>
#include <QSqlDatabase>
#include <QString>

// Журнал для скасування дій. Тимчасові тригери записують до кожної зміни в базі обернену команду SQL,
// тому один крок повертає все, що змінила дія, разом із каскадним видаленням. У файл бази журнал не потрапляє.
class UndoLog {
public:
    enum class Result { Done, Nothing, Outdated, Failed };

    bool open(const QSqlDatabase &db);  // коли таблиці вже створено
    void close();

    // Усе, що змінено між beginStep() і endStep(), скасовується разом. Вкладені кроки стають частиною зовнішнього.
    void beginStep(const QString &name);
    void endStep();
    void clear();  // забути всі дії

    Result undo(QString &outErrorMessage) { return replay(m_undo, m_redo, outErrorMessage); }
    Result redo(QString &outErrorMessage) { return replay(m_redo, m_undo, outErrorMessage); }
    // Назва дії, яку буде скасовано чи повернуто; порожня, якщо такої немає.
    QString undoName() const { return m_undo.isEmpty() ? QString() : m_undo.last().name; }
    QString redoName() const { return m_redo.isEmpty() ? QString() : m_redo.last().name; }

private:
    struct Step {
        QString name;
        qint64 first = 0;  // номери рядків журналу
        qint64 last = 0;
    };

    Result replay(QList<Step> &from, QList<Step> &to, QString &outErrorMessage);
    bool createTriggers();
    qint64 lastRow() const;
    int fileVersion() const;
    bool outdated() const;
    void forget(const Step &step);

    QSqlDatabase m_db;
    bool m_ready = false;
    QList<Step> m_undo, m_redo;
    QString m_name;
    int m_depth = 0;
    qint64 m_lastRow = 0;
    int m_fileVersion = 0;
};

#endif // UNDOLOG_H
