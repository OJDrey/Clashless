#include <QtTest>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QFile>
#include "databasemanager.h"
#include "scheduleimporter.h"
#include "scheduleanalysis.h"
#include "tablefile.h"
#include "weekcycle.h"

class TstSmartSchedule : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_path;
    DatabaseManager &db = DatabaseManager::instance();

    ScheduleRecord rec(int g, int t, int c, int day, int pair, int week = 0) {
        ScheduleRecord r;
        r.groupId = g; r.subjectId = 1; r.teacherId = t; r.classroomId = c;
        r.dayOfWeek = day; r.pairNumber = pair; r.weekType = week;
        return r;
    }
    int count(const QString &sql) {
        QSqlQuery q(QSqlDatabase::database());
        q.exec(sql);
        return q.next() ? q.value(0).toInt() : -1;
    }

private slots:
    void init() {
        m_path = m_dir.filePath(QString("t%1.db").arg(QTest::currentTestFunction()));
        QFile::remove(m_path);
        QVERIFY(db.connectToDatabase(m_path));
    }
    void cleanup() { db.closeDatabase(); }

    void T01_foreignKeysEnabled() {
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(q.exec("PRAGMA foreign_keys"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }
    void T02_addPersistsAfterReopen() {
        QString err;
        QVERIFY2(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err), qPrintable(err));
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        QCOMPARE(db.getScheduleForGroup(1).size(), 1);
    }
    void T03_teacherConflict() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(!db.addScheduleRecord(rec(2, 1, 2, 1, 1), err));
        QVERIFY(err.contains("викладач"));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T04_classroomConflict() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(!db.addScheduleRecord(rec(2, 2, 1, 1, 1), err));
        QVERIFY(err.contains("аудиторія"));
    }
    void T05_groupConflict() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(!db.addScheduleRecord(rec(1, 2, 2, 1, 1), err));
        QVERIFY(err.contains("групи"));
    }
    void T06_differentWeeksNoConflict() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 1), err));
        QVERIFY2(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 2), err), qPrintable(err));
        QVERIFY(!db.addScheduleRecord(rec(2, 1, 2, 1, 1, 0), err));
    }
    void T07_updateDoesNotConflictWithItself() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(db.addScheduleRecord(rec(2, 2, 2, 2, 2), err));
        ScheduleRecord r = db.getScheduleForGroup(1).first();
        r.classroomId = 3;
        QVERIFY2(db.updateScheduleRecord(r, err), qPrintable(err));
        QCOMPARE(db.getScheduleForGroup(1).first().classroomId, 3);
        r.dayOfWeek = 2; r.pairNumber = 2; r.teacherId = 2;
        QVERIFY(db.updateScheduleRecord(r, err) == false);
    }
    void T08_deleteMissingRecordFails() {
        QVERIFY(!db.deleteScheduleRecord(9999));
    }
    void T09_cascadeDeleteAndCount() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QCOMPARE(db.countLessons(Entity::Teacher, 1), 1);
        QVERIFY(db.deleteEntity(Entity::Teacher, 1, err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 0);
        QVERIFY(!db.deleteEntity(Entity::Teacher, 1, err));
    }
    void T10_uniqueNames() {
        QString err;
        QVERIFY(!db.saveTeacher(0, "Марцюк О. В.", "X", err));
        QVERIFY(err.contains("вже існує"));
        QVERIFY(!db.saveGroup(0, "КІ-106", err));
        QVERIFY(!db.saveSubject(0, "Бази даних", "#FFFFFF", err));
        QVERIFY(!db.saveClassroom(0, "201", 10, err));
    }
    void T11_emptyAndInvalidInput() {
        QString err;
        QVERIFY(!db.saveGroup(0, "   ", err));
        QVERIFY(!db.saveTeacher(0, "", "", err));
        QVERIFY(!db.addScheduleRecord(rec(0, 1, 1, 1, 1), err));
        QVERIFY(!db.deleteEntity(Entity::Group, 0, err));
    }
    void T12_sqlInjectionTreatedAsData() {
        QString err;
        const QString evil = "x'); DROP TABLE schedule;--";
        QVERIFY2(db.saveGroup(0, evil, err), qPrintable(err));
        QVERIFY(count("SELECT COUNT(*) FROM groups WHERE name = '" + QString(evil).replace("'", "''") + "'") == 1);
        QVERIFY(count("SELECT COUNT(*) FROM schedule") >= 0);
    }
    void T13_rollbackDiscardsChanges() {
        QString err;
        QVERIFY(db.beginTransaction());
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        db.rollbackTransaction();
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 0);
        QVERIFY(db.beginTransaction());
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(db.commitTransaction());
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T14_bellsRefusedWhenInUse() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 5), err));
        QList<BellItem> bells = db.getBellSchedule();
        bells.removeLast();
        QVERIFY(!db.updateBellSchedule(bells, err));
        QCOMPARE(db.getBellSchedule().size(), 5);
        bells = db.getBellSchedule();
        bells.append({6, "16:40", "18:00"});
        QVERIFY2(db.updateBellSchedule(bells, err), qPrintable(err));
        QCOMPARE(db.getBellSchedule().size(), 6);
    }
    void T15_constraintsRejectRawInserts() {
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(!q.exec("INSERT INTO schedule(group_id,subject_id,teacher_id,classroom_id,day_of_week,pair_number)"
                        " VALUES(1,1,1,1,9,1)"));
        QVERIFY(!q.exec("INSERT INTO schedule(group_id,subject_id,teacher_id,classroom_id,day_of_week,pair_number)"
                        " VALUES(777,1,1,1,1,1)"));
        QVERIFY(!q.exec("INSERT INTO classrooms(room_number,capacity) VALUES('X1',-5)"));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 0);
    }
    void T16_freeClassrooms() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        const auto free = db.getFreeClassrooms(1, 1, 0);
        QCOMPARE(free.size(), 2);
        for (const auto &c : free) QVERIFY(c.id != 1);
    }
    void T17_analyzerFindsConflictsAndWindows() {
        QList<ScheduleRecord> list = {rec(1, 1, 1, 1, 1), rec(2, 1, 2, 1, 1), rec(1, 2, 3, 1, 4)};
        const auto conflicts = ScheduleAnalyzer::findConflicts(list, db.getBellSchedule());
        QCOMPARE(conflicts.size(), 1);
        QCOMPARE(conflicts.first().type, QString("Викладач"));
        QList<ScheduleRecord> one = {rec(1, 1, 1, 1, 1), rec(1, 1, 1, 1, 4)};
        QCOMPARE(ScheduleAnalyzer::findWindows(one, 0).size(), 2);
        QCOMPARE(ScheduleAnalyzer::findWindows({}, 0).size(), 0);
    }
    void T18_importParsesAndReportsErrors() {
        QList<QStringList> rows = {
            ScheduleImporter::header(),
            {"КІ-106", "Понеділок", "1", "Постійно", "Бази даних", "Марцюк О. В.", "201"},
            {"КІ-106", "Субота", "1", "Постійно", "Бази даних", "Марцюк О. В.", "201"},
            {"КІ-106", "2", "x", "Постійно", "Бази даних", "Марцюк О. В.", "201"},
            {"НОВА", "3", "2", "1-й тиждень (Чисельник)", "Новий предмет", "Новий В. В.", "999"}
        };
        auto parsed = ScheduleImporter::parse(rows);
        QCOMPARE(parsed.size(), 4);
        QVERIFY(parsed[1].error.contains("день"));
        QVERIFY(parsed[2].error.contains("пари"));
        const auto report = ScheduleImporter::run(parsed, ImportOptions{false, false});
        QCOMPARE(report.total, 4);
        QCOMPARE(report.imported, 1);
        QCOMPARE(report.errors.size(), 3);
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T19_importCreatesMissingAndReplaces() {
        QList<QStringList> rows = {
            {"НОВА", "3", "2", "1", "Новий предмет", "Новий В. В.", "999"}
        };
        auto parsed = ScheduleImporter::parse(rows);
        QCOMPARE(ScheduleImporter::run(parsed, ImportOptions{false, true}).imported, 1);
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name='НОВА'"), 1);
        parsed = ScheduleImporter::parse(rows);
        QCOMPARE(ScheduleImporter::run(parsed, ImportOptions{true, true}).imported, 1);
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        QCOMPARE(count("SELECT COUNT(*) FROM teachers WHERE full_name='Новий В. В.'"), 1);
    }
    void T20_backupAndRestore() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        const QString bak = m_dir.filePath("backup.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(db.deleteScheduleRecord(db.getScheduleForGroup(1).first().id));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 0);
        QVERIFY2(db.restoreFrom(bak, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        QFile bad(m_dir.filePath("bad.db"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not a database");
        bad.close();
        QVERIFY(!db.restoreFrom(bad.fileName(), err));
    }
    void T21_importAbortsWhenReplaceFails() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(q.exec("CREATE TRIGGER block_delete BEFORE DELETE ON schedule BEGIN SELECT RAISE(ABORT,'blocked'); END"));
        QList<QStringList> rows = {{"КІ-106", "2", "2", "0", "Бази даних", "Геник М. С.", "204"}};
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{true, false});
        QCOMPARE(report.imported, 0);
        QVERIFY(!report.errors.isEmpty());
        QVERIFY(q.exec("DROP TRIGGER block_delete"));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        QCOMPARE(count("SELECT COUNT(*) FROM schedule WHERE day_of_week=2"), 0);
    }
    void T22_importReportsCreateErrors() {
        const QString longName(60, QChar(u'Ж'));
        QList<QStringList> rows = {{longName, "2", "2", "0", "Бази даних", "Геник М. С.", "204"}};
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{false, true});
        QCOMPARE(report.imported, 0);
        QVERIFY(report.errors.join("\n").contains("Не вдалося створити групу"));
    }
    void T23_backupOverwritesAndKeepsOldOnFailure() {
        QString err;
        const QString bak = m_dir.filePath("keep.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(!QFile::exists(bak + ".tmp"));
        QVERIFY(!db.backupTo(m_dir.filePath("no/such/dir/x.db"), err));
        QVERIFY(QFile::exists(bak));
        QVERIFY2(db.restoreFrom(bak, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T24_reopenAfterDeletingAllGroups() {
        QString err;
        for (const auto &g : db.getGroups()) QVERIFY2(db.deleteEntity(Entity::Group, g.id, err), qPrintable(err));
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        QCOMPARE(db.getGroups().size(), 0);
        QCOMPARE(db.getTeachers().size(), 2);
        QCOMPARE(db.getBellSchedule().size(), 5);
    }
    void T25_restoreRejectsWrongColumns() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        const QString bad = m_dir.filePath("columns.db");
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "bad");
            other.setDatabaseName(bad);
            QVERIFY(other.open());
            QSqlQuery q(other);
            for (const QString name : {"groups", "teachers", "classrooms", "subjects", "bells", "schedule"})
                QVERIFY(q.exec(QString("CREATE TABLE %1 (x)").arg(name)));
        }
        QSqlDatabase::removeDatabase("bad");
        QVERIFY(!db.restoreFrom(bad, err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
    }
    void T26_restoreRollsBackWhenCopyCannotBeOpened() {
        QString err;
        const QString bad = m_dir.filePath("view.db");
        QFile::remove(bad);
        QVERIFY2(db.backupTo(bad, err), qPrintable(err));
        {
            // Колонки правильні, але таблиця з іменем індексу не дає програмі відкрити базу.
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "bad");
            other.setDatabaseName(bad);
            QVERIFY(other.open());
            QSqlQuery q(other);
            QVERIFY(q.exec("DROP INDEX idx_schedule_slot"));
            QVERIFY(q.exec("CREATE TABLE idx_schedule_slot (x)"));
        }
        QSqlDatabase::removeDatabase("bad");
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(!db.restoreFrom(bad, err));
        QVERIFY2(err.contains("Повернуто"), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
        QVERIFY(!QFile::exists(m_path + ".restore-old"));
        QVERIFY(!QFile::exists(m_path + ".restore-new"));
    }
    void T27_replaceImportIsAllOrNothing() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(db.addScheduleRecord(rec(2, 2, 2, 2, 2), err));
        QList<QStringList> rows = {
            {"КІ-106", "3", "3", "0", "Бази даних", "Марцюк О. В.", "201"},
            {"КІ-106", "2", "2", "0", "Бази даних", "Геник М. С.", "204"}
        };
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{true, true});
        QCOMPARE(report.imported, 0);
        QVERIFY(report.cancelled);
        QCOMPARE(report.errors.size(), 1);
        QCOMPARE(db.getScheduleForGroup(1).size(), 1);
        QCOMPARE(db.getScheduleForGroup(1).first().dayOfWeek, 1);
    }
    void T28_importRejectsUnknownPair() {
        QList<QStringList> rows = {
            {"КІ-106", "1", "7", "0", "Бази даних", "Марцюк О. В.", "201"},
            {"КІ-106", "1", "2000000000", "0", "Бази даних", "Марцюк О. В.", "201"}
        };
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{false, true});
        QCOMPARE(report.imported, 0);
        QCOMPARE(report.errors.size(), 2);
        QCOMPARE(ScheduleAnalyzer::findWindows({rec(1, 1, 1, 1, 2000000000)}, 0).size(), 0);
        const auto conflicts = ScheduleAnalyzer::findConflicts({rec(1, 1, 1, 1, 101), rec(2, 1, 2, 2, 1)}, {{1, "", ""}, {101, "", ""}});
        QCOMPARE(conflicts.size(), 0);
    }
    void T29_weekAlternatesAcrossNewYear() {
        const QDate start = WeekCycle::defaultSemesterStart();
        QVERIFY(WeekCycle::isNumerator(start, start));
        for (QDate d = start.addDays(-70); d < start.addDays(400); d = d.addDays(7))
            QVERIFY(WeekCycle::isNumerator(d, start) != WeekCycle::isNumerator(d.addDays(7), start));
        QVERIFY(WeekCycle::isNumerator(QDate(2026, 12, 28), start));
        QVERIFY(!WeekCycle::isNumerator(QDate(2027, 1, 4), start));
        QVERIFY(!WeekCycle::isNumerator(QDate(2027, 1, 10), start));
    }
    void T30_csvCp1251() {
        QString err;
        const QString path = m_dir.filePath("cp1251.csv");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("\xCA\xB2-405;\xBF\xE6\xE0\xEA\r\n");
        f.close();
        QCOMPARE(Csv::read(path, err), (QList<QStringList>{{"КІ-405", "їжак"}}));
    }
    void T31_formulasStayText() {
        QString err;
        const QList<QStringList> rows = {{"Назва"}, {"=1+1"}, {"-x;y"}, {"@a"}, {"'=b"}, {"'c"}, {"їжак"}};
        const QString csv = m_dir.filePath("f.csv");
        QVERIFY2(Csv::write(csv, rows, err), qPrintable(err));
        QFile f(csv);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("\n'=1+1"));
        QCOMPARE(Csv::read(csv, err), rows);

        const QString xlsx = m_dir.filePath("f.xlsx");
        QVERIFY2(TableFile::write(xlsx, rows, err), qPrintable(err));
        QXlsx::Document doc(xlsx);
        QVERIFY(!doc.cellAt(2, 1)->hasFormula());
        QCOMPARE(TableFile::read(xlsx, err), rows);
    }
    void T32_csvWriteFailureIsReported() {
        QString err;
        QVERIFY(!Csv::write(m_dir.filePath("no/such/dir/x.csv"), {{"a"}}, err));
        QVERIFY(!err.isEmpty());
    }
    void T33_farCellDoesNotHangImport() {
        QString err;
        const QString path = m_dir.filePath("far.xlsx");
        {
            QXlsx::Document doc;
            doc.write(1, 1, "a");
            doc.write(50000, 16384, "b");
            QVERIFY2(TableFile::saveDocument(doc, path, err), qPrintable(err));
        }
        QElapsedTimer timer;
        timer.start();
        const auto rows = TableFile::read(path, err);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().first(), QString("a"));
        qInfo("read: %lld ms", static_cast<long long>(timer.elapsed()));
        QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
    }
    void T34_failedBackupKeepsPrevious() {
        QString err;
        const QString bak = m_dir.filePath("locked.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
#ifdef Q_OS_WIN
        QFile lock(bak);
        QVERIFY(lock.open(QIODevice::ReadOnly));
        QVERIFY(!db.backupTo(bak, err));
        lock.close();
#endif
        QVERIFY(QFile::exists(bak));
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(!QFile::exists(bak + ".tmp"));
        QVERIFY(!QFile::exists(bak + ".old.tmp"));
    }
    void T35_failedXlsxWriteIsReported() {
        QString err;
        const QString dir = m_dir.filePath("no/such/dir/x.xlsx");
        QVERIFY(!TableFile::write(dir, {{"a"}}, err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(TableFile::safeFileName("КІ-405/1: a"), QString("КІ-405_1_ a"));
    }
    void T36_importKeepsSourceRowNumbers() {
        QString err;
        const QList<QStringList> data = {ScheduleImporter::header(), {}, {"КІ-106", "Субота", "1", "0", "Бази даних", "Марцюк О. В.", "201"}};
        for (const QString name : {"rows.csv", "rows.xlsx"}) {
            const QString path = m_dir.filePath(name);
            QVERIFY2(TableFile::write(path, data, err), qPrintable(err));
            const auto parsed = ScheduleImporter::parse(TableFile::read(path, err));
            QCOMPARE(parsed.size(), 1);
            QCOMPARE(parsed.first().sourceRow, 3);
        }

        // Excel записує порожні рядки як ";;;;;;" - вони не мають скасовувати імпорт із заміною.
        QFile f(m_dir.filePath("blank.csv"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(";;;;;;\nКІ-106;1;1;0;Бази даних;Марцюк О. В.;201\n;;;;;;\n");
        f.close();
        auto rows = ScheduleImporter::parse(Csv::read(f.fileName(), err));
        const auto report = ScheduleImporter::run(rows, ImportOptions{true, false});
        QCOMPARE(report.imported, 1);
        QVERIFY(!report.cancelled);
    }
    void T37_weekNumberIsParsedWhole() {
        const QList<QPair<QString, int>> cases = {{"", 0}, {"0", 0}, {"Постійно (Кожного тижня)", 0}, {"2", 2},
                                                  {"4-й тиждень", 4}, {"5", -1}, {"12", -1}, {"10-й", -1}, {"abc", -1}};
        for (const auto &c : cases) {
            const auto parsed = ScheduleImporter::parse({{"КІ-106", "1", "1", c.first, "Бази даних", "Марцюк О. В.", "201"}});
            QCOMPARE(parsed.first().error.isEmpty(), c.second >= 0);
            if (c.second >= 0) QCOMPARE(parsed.first().record.weekType, c.second);
        }
    }
    void T38_failedRowsLeaveNoReferences() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QList<QStringList> rows = {
            {"НОВА", "1", "1", "0", "Зайвий", "Марцюк О. В.", "999"},
            {"ІНША", "2", "1", "0", "Потрібний", "Марцюк О. В.", "201"}
        };
        auto parsed = ScheduleImporter::parse(rows);
        QCOMPARE(ScheduleImporter::run(parsed, ImportOptions{false, true}).imported, 1);
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name='НОВА'"), 0);
        QCOMPARE(count("SELECT COUNT(*) FROM subjects WHERE name='Зайвий'"), 0);
        QCOMPARE(count("SELECT COUNT(*) FROM classrooms WHERE room_number='999'"), 0);
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name='ІНША'"), 1);
        QCOMPARE(count("SELECT COUNT(*) FROM subjects WHERE name='Потрібний'"), 1);
    }
    void T39_maxUsedPair() {
        QString err;
        QCOMPARE(db.maxUsedPair(), 0);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 3), err));
        QCOMPARE(db.maxUsedPair(), 3);
    }
    void T40_restoreKeepsRescuedFile() {
        QString err;
        const QString bak = m_dir.filePath("rescue.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        for (const QString suffix : {".restore-old", ".restore-new"}) {
            QFile f(m_path + suffix);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("rescued");
        }
        QVERIFY2(db.restoreFrom(bak, err), qPrintable(err));
        for (const QString suffix : {".restore-old", ".restore-new"}) {
            QFile f(m_path + suffix);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("rescued"));
        }
        QVERIFY(QFile::exists(m_path + ".before-restore"));
        QVERIFY(!QFile::exists(m_path + ".restore-old-1"));
        QVERIFY(!QFile::exists(m_path + ".restore-new-1"));
    }
    void T42_utf16Csv() {
        QString err;
        for (const QString eol : {"\n", "\r\n"}) {
            const QString text = QString(QChar(0xFEFF)) + "КІ-405;їжак" + eol + "a;b" + eol;
            QFile f(m_dir.filePath("utf16.csv"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
            f.close();
            QCOMPARE(Csv::read(f.fileName(), err), (QList<QStringList>{{"КІ-405", "їжак"}, {"a", "b"}}));
        }
    }
    void T43_diskFullCancelsWholeImport() {
        QVERIFY(db.beginTransaction());
        QVERIFY(db.transactionActive());
        db.rollbackTransaction();
        QVERIFY(!db.transactionActive());

        // Обмеження розміру бази дає ту саму помилку SQLITE_FULL, що й заповнений диск.
        const int pages = count("PRAGMA page_count");
        QVERIFY(count(QString("PRAGMA max_page_count = %1").arg(pages + 1)) > 0);
        QList<QStringList> rows;
        for (int i = 0; i < 150; ++i) {
            const QString name = QString("%1-").arg(i) + QString(i < 140 ? 90 : 1, QChar(u'Ж'));
            rows.append({"КІ-106", QString::number(i % 5 + 1), QString::number(i / 5 % 5 + 1), "0", name, "Марцюк О. В.", "201"});
        }
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{false, true});
        QVERIFY(report.cancelled);
        QCOMPARE(report.imported, 0);
        QCOMPARE(count("SELECT COUNT(*) FROM subjects"), 3);
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 0);
        QVERIFY(!db.transactionActive());
    }
    void T41_bomKeepsUtf8DespiteBadByte() {
        QString err;
        QFile f(m_dir.filePath("bom.csv"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray("\xEF\xBB\xBF") + QString("КІ-405;їжак\n").toUtf8() + "\xFF;x\n");
        f.close();
        const auto rows = Csv::read(f.fileName(), err);
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first(), (QStringList{"КІ-405", "їжак"}));
    }
};

QTEST_GUILESS_MAIN(TstSmartSchedule)
#include "tst_smartschedule.moc"
