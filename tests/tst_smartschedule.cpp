#include <QtTest>
#include <cmath>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QBuffer>
#include <QTcpServer>
#include <QTcpSocket>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>
#include "databasemanager.h"
#include "scheduleimporter.h"
#include "scheduleanalysis.h"
#include "schedulehtml.h"
#include "tablefile.h"
#include "weekcycle.h"
#include "themepalette.h"
#include "updater.h"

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

    // Сторінка розкладу, де в кожній клітинці стоять потокові пари на вказані тижні.
    static QString fullPage(int pairs, const QList<int> &weeks) {
        QList<BellItem> bells;
        QList<ScheduleRecord> records;
        for (int pair = 1; pair <= pairs; ++pair) {
            BellItem bell;
            bell.pairNumber = pair; bell.startTime = "08:30"; bell.endTime = "09:50";
            bells << bell;
            for (int day = 1; day <= 5; ++day) {
                for (int week : weeks) {
                    ScheduleRecord r;
                    r.dayOfWeek = day; r.pairNumber = pair; r.weekType = week;
                    r.groupId = 1; r.subjectId = week + 1; r.teacherId = week + 1; r.classroomId = week + 1;
                    r.subjectName = "Об'єктно-орієнтоване програмування"; r.teacherName = "Бондаренко О. І."; r.roomNumber = "305";
                    r.groupName = "КІ-106"; r.groupNames = QStringList{"ІПЗ-31", "КІ-106", "КН-223"}; r.colorHex = "#2196F3";
                    records << r;
                }
            }
        }
        return ScheduleHtml::page("Розклад групи КІ-106", "Усі тижні", bells, records, ViewMode::Group);
    }

    // Кількість сторінок у збереженому PDF, -1, якщо файл не створено.
    int pdfPages(const QStringList &schedules) {
        const QString path = m_dir.filePath("pages.pdf");
        QFile::remove(path);
        QFile file(path);
        if (!ScheduleHtml::savePdf(schedules, path) || !file.open(QIODevice::ReadOnly)) return -1;
        static const QRegularExpression pageObject("/Type\\s*/Page\\b");
        return static_cast<int>(QString::fromLatin1(file.readAll()).count(pageObject));
    }

    // Відповідь GitHub про випуск із єдиним файлом - інсталятором.
    static QByteArray releaseJson(const QString &version, const QString &root, const QByteArray &installer) {
        const QString name = "Clashless-" + version + "-Windows.exe";
        const QString digest = QCryptographicHash::hash(installer, QCryptographicHash::Sha256).toHex();
        const QJsonObject asset{{"name", name}, {"size", installer.size()}, {"digest", "sha256:" + digest},
                                {"browser_download_url", root + name}};
        return QJsonDocument(QJsonObject{{"tag_name", "v" + version}, {"draft", false}, {"prerelease", false},
                                         {"assets", QJsonArray{asset}}}).toJson(QJsonDocument::Compact);
    }

    // Контраст двох кольорів за WCAG: від 1 до 21.
    static double contrast(const QColor &a, const QColor &b) {
        const auto luminance = [](const QColor &c) {
            const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
        };
        const double x = luminance(a), y = luminance(b);
        return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
    }

    static QByteArray readAll(const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    // Перезбирає XLSX, замінюючи в аркушах фрагмент від begin до end.
    static QByteArray replaceInSheet(const QByteArray &xlsx, const QByteArray &begin, const QByteArray &end, const QByteArray &text) {
        QBuffer in;
        in.setData(xlsx);
        QZipReader reader(&in);
        QByteArray result;
        QBuffer out(&result);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) return {};
        QZipWriter writer(&out);
        bool replaced = false;
        for (const auto &info : reader.fileInfoList()) {
            QByteArray data = reader.fileData(info.filePath);
            const int from = info.filePath.contains("worksheets/") ? data.indexOf(begin) : -1;
            if (from >= 0) {
                data.replace(from, data.indexOf(end, from) + end.size() - from, text);
                replaced = true;
            }
            writer.addFile(info.filePath, data);
        }
        writer.close();
        return replaced ? result : QByteArray();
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
        QVERIFY2(db.saveLesson(r, {r.groupId}, {r.id}, err), qPrintable(err));
        QCOMPARE(db.getScheduleForGroup(1).first().classroomId, 3);
        r.dayOfWeek = 2; r.pairNumber = 2; r.teacherId = 2;
        QVERIFY(db.saveLesson(r, {r.groupId}, {r.id}, err) == false);
    }
    void T08_deleteMissingRecordFails() {
        QVERIFY(!db.deleteScheduleRecords({9999}));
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
        QVERIFY(db.deleteScheduleRecords({db.getScheduleForGroup(1).first().id}));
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
        QVERIFY2(err.contains("не є коректною копією"), qPrintable(err));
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
    void T44_badByteKeepsUtf8WithoutBom() {
        const QString text = Csv::decode(QString("КІ-405;їжак\n").toUtf8() + "\xFF;x\n");
        QVERIFY2(text.startsWith("КІ-405;їжак\n"), qPrintable(text));
    }
    void T45_shortCp1251Names() {
        QCOMPARE(Csv::decode("\xCA\xB2-405\n\xCF\xB2-21\n"), QString("КІ-405\nПІ-21\n"));
        QCOMPARE(Csv::decode("\xD1\xB2-21\n"), QString("СІ-21\n"));
        QCOMPARE(Csv::decode("\xD2\xB2-31\n\xD0\xB2-5\n"), QString("ТІ-31\nРІ-5\n"));
        for (const QString text : {"López\n", "Площа, m²\n", "№ 5\n", "КІ-405\n", "в\n", "abc\n"})
            QCOMPARE(Csv::decode(text.toUtf8()), text);
    }
    void T46_csvApostropheIsRemovedFromXlsx() {
        QString err;
        const QString path = m_dir.filePath("resaved.xlsx");
        {
            QXlsx::Document doc;
            doc.currentWorksheet()->writeString(1, 1, "'-1");
            QVERIFY2(TableFile::saveDocument(doc, path, err), qPrintable(err));
        }
        QCOMPARE(TableFile::read(path, err), (QList<QStringList>{{"-1"}}));
    }
    void T47_xlsxWithWrongDimension() {
        QString err;
        const QList<QStringList> rows = {{"a", "b"}, {"c", "d"}};
        const QString path = m_dir.filePath("dimension.xlsx");
        QVERIFY2(TableFile::write(path, rows, err), qPrintable(err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray original = f.readAll();
        f.close();
        for (const QByteArray tag : {QByteArray(), QByteArray("<dimension ref=\"A1\"/>")}) {
            const QByteArray changed = replaceInSheet(original, "<dimension", "/>", tag);
            QVERIFY(!changed.isEmpty());
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(changed);
            f.close();
            QCOMPARE(TableFile::read(path, err), rows);
        }
    }
    void T48_severalWeeksAreRejected() {
        for (const QString week : {"1,3", "1/3", "1-4", "1.5", "2 і 4", "1-й, 3-й"}) {
            const auto parsed = ScheduleImporter::parse({{"КІ-106", "1", "1", week, "Бази даних", "Марцюк О. В.", "201"}});
            QVERIFY2(!parsed.first().error.isEmpty(), qPrintable(week));
        }
        for (int week = 0; week <= 4; ++week) {
            const auto parsed = ScheduleImporter::parse({{"КІ-106", "1", "1", weekTypeName(week), "Бази даних", "Марцюк О. В.", "201"}});
            QVERIFY(parsed.first().error.isEmpty());
            QCOMPARE(parsed.first().record.weekType, week);
        }
    }
    void T49_exactNameWins() {
        QString err;
        QVERIFY2(db.saveGroup(0, "КІ-106а", err), qPrintable(err));
        QVERIFY2(db.saveGroup(0, "КІ-106А", err), qPrintable(err));
        for (const QString name : {"КІ-106а", "КІ-106А"}) {
            auto parsed = ScheduleImporter::parse({{name, "1", "1", "0", "Бази даних", "Марцюк О. В.", "201"}});
            ScheduleImporter::resolveReferences(parsed);
            QCOMPARE(parsed.first().record.groupId, count(QString("SELECT id FROM groups WHERE name='%1'").arg(name)));
        }
    }
    void T50_databaseFailureIsReportedFirst() {
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(q.exec("CREATE TRIGGER fail_insert BEFORE INSERT ON schedule BEGIN SELECT RAISE(ROLLBACK,'disk is full'); END"));
        QList<QStringList> rows;
        for (int i = 0; i < 12; ++i) rows.append({"КІ-106", "Субота", "1", "0", "Бази даних", "Марцюк О. В.", "201"});
        rows.append({"КІ-106", "1", "1", "0", "Бази даних", "Марцюк О. В.", "201"});
        auto parsed = ScheduleImporter::parse(rows);
        const auto report = ScheduleImporter::run(parsed, ImportOptions{false, false});
        QVERIFY(report.cancelled);
        QVERIFY2(report.failure.contains("disk is full"), qPrintable(report.failure));
        QCOMPARE(report.errors.first(), report.failure);
    }
    void T51_failedStartLeavesNoTables() {
        db.closeDatabase();
        const QString path = m_dir.filePath("partial.db");
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "bad");
            other.setDatabaseName(path);
            QVERIFY(other.open());
            QVERIFY(QSqlQuery(other).exec("CREATE TABLE idx_schedule_slot (x)"));
        }
        QSqlDatabase::removeDatabase("bad");
        QVERIFY(!db.connectToDatabase(path));
        QCOMPARE(count("SELECT COUNT(*) FROM sqlite_master WHERE name='groups'"), 0);
    }
    void T52_lockedDatabaseIsNotSeeded() {
        QString err;
        for (const auto &g : db.getGroups()) QVERIFY2(db.deleteEntity(Entity::Group, g.id, err), qPrintable(err));
        db.closeDatabase();
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "lock");
            other.setDatabaseName(m_path);
            QVERIFY(other.open());
            QSqlQuery q(other);
            QVERIFY(q.exec("BEGIN EXCLUSIVE"));
            QVERIFY(!db.connectToDatabase(m_path));
            db.closeDatabase();
            QVERIFY(q.exec("ROLLBACK"));
        }
        QSqlDatabase::removeDatabase("lock");
        QVERIFY(db.connectToDatabase(m_path));
        QCOMPARE(db.getGroups().size(), 0);
    }
    void T53_failedBellCommitIsRolledBack() {
        QString err;
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "reader");
            other.setDatabaseName(m_path);
            QVERIFY(other.open());
            QSqlQuery q(other);
            QVERIFY(q.exec("BEGIN"));
            QVERIFY(q.exec("SELECT * FROM bells"));
            QVERIFY(q.next());
            QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("PRAGMA busy_timeout = 100"));
            QVERIFY(!db.updateBellSchedule(db.getBellSchedule(), err));
            QVERIFY(!err.isEmpty());
            QVERIFY(!db.transactionActive());
        }
        QSqlDatabase::removeDatabase("reader");
        QVERIFY2(db.saveGroup(0, "НОВА", err), qPrintable(err));
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name='НОВА'"), 1);
    }
    void T54_readOnlyBackupIsKept() {
        QString err;
        const QString bak = m_dir.filePath("protected.db");
        QFile f(bak);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("protected");
        f.close();
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::ReadUser));
        QVERIFY(!db.backupTo(bak, err));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("protected"));
        f.close();
        QVERIFY(!QFile::exists(bak + ".old.tmp"));
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser));
    }
    void T55_restoreUsesJournal() {
        QString err;
        const QString crashed = m_dir.filePath("crashed.db");
        {
            // Малий кеш змушує SQLite записати частину незавершеної транзакції у файл, як під час збою.
            QSqlQuery q(QSqlDatabase::database());
            QVERIFY(q.exec("PRAGMA cache_size = 1"));
            QVERIFY(q.exec("BEGIN"));
            QVERIFY(q.exec("UPDATE groups SET name = 'X' || id"));
            QVERIFY(q.exec("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 5000) "
                           "INSERT INTO teachers (full_name) SELECT 'T' || i FROM n"));
            QVERIFY(QFile::copy(m_path, crashed));
            QVERIFY(QFile::copy(m_path + "-journal", crashed + "-journal"));
            QVERIFY(q.exec("ROLLBACK"));
        }
        QVERIFY2(db.restoreFrom(crashed, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name='КІ-106'"), 1);
        QCOMPARE(db.getTeachers().size(), 2);
        QVERIFY(QFile::exists(crashed + "-journal"));
        QVERIFY(!QFile::exists(m_path + ".restore-new-journal"));
    }
    void T56_backupIntoFolderWithPercent() {
        QString err;
        QVERIFY(QDir(m_dir.path()).mkpath("100%1"));
        const QString bak = m_dir.filePath("100%1/b.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QFile rescued(bak + ".old.tmp");
        QVERIFY(rescued.open(QIODevice::WriteOnly));
        rescued.close();
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(rescued.exists());
    }
    void T57_separatorIsDetected() {
        QString err;
        const QList<QPair<QString, QList<QStringList>>> cases = {
            {"ПІБ\tКафедра\nІваненко І. І.\tІнформатики\n", {{"ПІБ", "Кафедра"}, {"Іваненко І. І.", "Інформатики"}}},
            {"\nа,б\nв,г\n", {{}, {"а", "б"}, {"в", "г"}}},
            {"201,30\n204\n", {{"201", "30"}, {"204"}}},
            {"Історія, культура\nФізика\n", {{"Історія, культура"}, {"Фізика"}}},
            {"Назва\nІсторія,культура\n", {{"Назва"}, {"Історія,культура"}}},
            {"Назва;Опис\nа, б, в;г\n", {{"Назва", "Опис"}, {"а, б, в", "г"}}},
            {"\"а \"\"б;в;г\"\"\",д\nе,ж\n", {{"а \"б;в;г\"", "д"}, {"е", "ж"}}}
        };
        for (const auto &c : cases) {
            QFile f(m_dir.filePath("separator.csv"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(c.first.toUtf8());
            f.close();
            QCOMPARE(Csv::read(f.fileName(), err), c.second);
        }
    }
    void T58_quoteInsideName() {
        QString err;
        QFile f(m_dir.filePath("quote.csv"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QString("Дисплей 5\" монітор;a\nТОВ \"Ромашка\";b\n \"x;y\";c\n").toUtf8());
        f.close();
        QCOMPARE(Csv::read(f.fileName(), err), (QList<QStringList>{{"Дисплей 5\" монітор", "a"}, {"ТОВ \"Ромашка\"", "b"}, {" x;y", "c"}}));
    }
    void T59_numbersFromXlsx() {
        QString err;
        const QString path = m_dir.filePath("numbers.xlsx");
        const QList<QStringList> rows = {{"100000"}, {"12000000"}, {"201"}, {"007"}, {"1e5"}, {"4.10"}, {"-5"}};
        QVERIFY2(TableFile::write(path, rows, err), qPrintable(err));
        QCOMPARE(TableFile::read(path, err), rows);

        // Excel записує числа без типу клітинки й з 17 цифрами.
        QVERIFY2(TableFile::write(path, {{"100000"}}, err), qPrintable(err));
        const QByteArray changed = replaceInSheet(readAll(path), "<c r=\"A1\"", "</c>", "<c r=\"A1\"><v>4.0999999999999996</v></c>");
        QVERIFY(!changed.isEmpty());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(changed);
        f.close();
        QCOMPARE(TableFile::read(path, err), (QList<QStringList>{{"4.1"}}));
    }
    void T60_lessonBeyondBellsDoesNotBlockEdit() {
        QString err;
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number) "
                                                         "VALUES (1, 1, 1, 1, 1, 7)"));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 3), err));
        auto bells = db.getBellSchedule();
        bells[0].startTime = "08:00";
        QVERIFY2(db.updateBellSchedule(bells, err), qPrintable(err));
        QVERIFY2(db.updateBellSchedule(bells.mid(0, 3), err), qPrintable(err));
        QVERIFY(!db.updateBellSchedule(bells.mid(0, 2), err));
    }
    void T61_restoreReportsWherePreviousBaseIs() {
        QString err, previous;
        const QString bak = m_dir.filePath("place.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY2(db.restoreFrom(bak, err, &previous), qPrintable(err));
        QCOMPARE(previous, m_path + ".before-restore");
#ifdef Q_OS_WIN
        QFile lock(previous);
        QVERIFY(lock.open(QIODevice::ReadOnly));
        QVERIFY2(db.restoreFrom(bak, err, &previous), qPrintable(err));
        QCOMPARE(previous, m_path + ".restore-old");
        QVERIFY(QFile::exists(previous));
#endif
    }
    void T62_restoreWhenCurrentFileIsMissing() {
        QString err, previous;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        const QString bak = m_dir.filePath("missing.db");
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        db.closeDatabase();
        QVERIFY(QFile::remove(m_path));
        QVERIFY2(db.restoreFrom(bak, err, &previous), qPrintable(err));
        QVERIFY(previous.isEmpty());
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T63_backupKeepsForeignTmpFile() {
        QString err;
        const QString bak = m_dir.filePath("foreign.db");
        QFile f(bak + ".tmp");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("mine");
        f.close();
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QCOMPARE(readAll(f.fileName()), QByteArray("mine"));
        QVERIFY(!QFile::exists(bak + ".tmp-1"));
    }
    void T64_semesterStartTravelsWithBackup() {
        QString err;
        const QString bak = m_dir.filePath("semester.db");
        QVERIFY(db.saveSetting("semesterStart", "2026-08-31"));
        QVERIFY2(db.backupTo(bak, err), qPrintable(err));
        QVERIFY(db.saveSetting("semesterStart", "2026-09-07"));
        QVERIFY2(db.restoreFrom(bak, err), qPrintable(err));
        QCOMPARE(WeekCycle::semesterStart(), QDate(2026, 8, 31));

        // Копія зі старої версії не має таблиці settings, але відновлюється.
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "old");
            other.setDatabaseName(bak);
            QVERIFY(other.open());
            QVERIFY(QSqlQuery(other).exec("DROP TABLE settings"));
        }
        QSqlDatabase::removeDatabase("old");
        QVERIFY2(db.restoreFrom(bak, err), qPrintable(err));
        QVERIFY(db.setting("semesterStart").isEmpty());
        QVERIFY(db.saveSetting("semesterStart", "2026-09-07"));
    }
    void T65_failedCountIsNotZero() {
        QCOMPARE(db.countLessons(Entity::Group, 1), 0);
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("DROP TABLE schedule"));
        QCOMPARE(db.countLessons(Entity::Group, 1), -1);
    }
    void T66_themesAreReadable() {
        for (const auto &theme : ThemePalette::all()) {
            if (theme.id == Theme::System) continue;
            const QPalette p = ThemePalette::make(theme.colors);
            const auto check = [&](const QColor &front, const QColor &back, double minimum, const char *what) {
                const double ratio = contrast(front, back);
                QVERIFY2(ratio >= minimum, qPrintable(QString("%1, %2: %3").arg(theme.name, QString(what)).arg(ratio, 0, 'f', 2)));
            };
            const QColor text = p.color(QPalette::Text);
            const QColor base = p.color(QPalette::Base);
            check(text, base, 4.5, "текст таблиці");
            check(p.color(QPalette::WindowText), p.color(QPalette::Window), 4.5, "текст вікна");
            check(p.color(QPalette::Link), p.color(QPalette::Window), 4.5, "посилання");
            check(p.color(QPalette::ButtonText), p.color(QPalette::Button), 4.5, "текст кнопки");
            check(p.color(QPalette::HighlightedText), p.color(QPalette::Highlight), 4.5, "текст на акценті");
            check(text, ThemePalette::surfaceStep(p, 0.14), 4.5, "клітинка з кількома парами");
            check(ThemePalette::errorColor(p), base, 4.5, "помилка");
            check(p.color(QPalette::Highlight), base, 3.0, "стовпець діаграми");
            check(p.color(QPalette::PlaceholderText), base, 3.0, "підказка");
            check(ThemePalette::successColor(p), base, 4.5, "готово");
            check(ThemePalette::successColor(p), p.color(QPalette::Window), 4.5, "підсумок без конфліктів");
            check(ThemePalette::errorColor(p), p.color(QPalette::Window), 4.5, "підсумок із конфліктами");
            check(ThemePalette::secondaryText(p), p.color(QPalette::Window), 4.5, "заголовок таблиці");
        }
    }
    void T68_lessonCardsAreReadable() {
        // Користувач може вибрати будь-який колір предмета, тому перевіряємо й крайні.
        const QStringList subjects = {"#000000", "#FFFFFF", "#FF0000", "#00FF00", "#0000FF", "#FFFF00", "#00FFFF", "#FF00FF",
                                      "#FF9800", "#2196F3", "#7E57C2", "#26A69A", "#EC407A", "#8BC34A", "#FFCA28"};
        for (const auto &theme : ThemePalette::all()) {
            if (theme.id == Theme::System) continue;
            const QPalette p = ThemePalette::make(theme.colors);
            for (const QString &subject : subjects) {
                const QColor card = ThemePalette::cardColor(p, QColor(subject));
                const double title = contrast(p.color(QPalette::Text), card);
                const double details = contrast(ThemePalette::secondaryText(p), card);
                QVERIFY2(qMin(title, details) >= 4.5, qPrintable(QString("%1, %2: %3 / %4").arg(theme.name, subject).arg(title).arg(details)));
            }
        }
    }
    void T69_lessonCardTexts() {
        ScheduleRecord r;
        r.teacherName = "Коваль Н. М.";
        r.groupName = "КІ-106";
        r.roomNumber = "204";
        QCOMPARE(recordPlace(r, ViewMode::Group), QStringList({"Коваль Н. М.", "ауд. 204"}));
        QCOMPARE(recordPlace(r, ViewMode::Teacher), QStringList({"КІ-106", "ауд. 204"}));
        QCOMPARE(recordPlace(r, ViewMode::Classroom), QStringList({"КІ-106", "Коваль Н. М."}));
        QCOMPARE(recordShortPlace(r, ViewMode::Group), QString("204"));
        QCOMPARE(recordShortPlace(r, ViewMode::Classroom), QString("КІ-106"));
        QVERIFY(weekTag(0).isEmpty());
        QCOMPARE(weekTag(1), QString("чис."));
        QCOMPARE(weekTag(2), QString("знам."));
        QCOMPARE(weekTag(3), QString("3 тиж."));
    }
    void T70_ukrainianNameOrder() {
        QString err;
        const QStringList expected = {"Андрієнко", "Гнатюк", "Ґудзь", "Дорош", "Євтушенко", "Іваненко", "Їжак", "Яковенко"};
        QVERIFY(count("DELETE FROM teachers") == -1);
        for (const QString name : {"Яковенко", "Їжак", "Ґудзь", "Андрієнко", "Іваненко", "Дорош", "Євтушенко", "Гнатюк"})
            QVERIFY(db.saveTeacher(0, name, QString(), err));
        QStringList teachers;
        for (const auto &t : db.getTeachers()) teachers << t.name;
        QCOMPARE(teachers, expected);

        // Навчальні аудиторії: 201 і 312 на 30 і 25 місць, 204 на 40.
        QVERIFY(db.saveClassroom(0, "9", 30, err));
        QVERIFY(db.saveClassroom(0, "1001", 25, err));
        QStringList rooms, freeRooms;
        for (const auto &c : db.getClassrooms()) rooms << c.roomNumber;
        for (const auto &c : db.getFreeClassrooms(1, 1, 0)) freeRooms << c.roomNumber;
        QCOMPARE(rooms, QStringList({"9", "201", "204", "312", "1001"}));
        QCOMPARE(freeRooms, QStringList({"312", "1001", "9", "201", "204"}));
    }
    void T71_fourWeekCycle() {
        const QDate start(2026, 9, 7);
        for (int week = 0; week < 9; ++week) {
            QCOMPARE(WeekCycle::weekNumber(start.addDays(7 * week + 6), start, 4), week % 4 + 1);
            QCOMPARE(WeekCycle::weekNumber(start.addDays(7 * week), start, 2), week % 2 + 1);
        }
        // Дати до початку семестру теж мають номер від 1.
        QCOMPARE(WeekCycle::weekNumber(QDate(2026, 9, 6), start, 4), 4);
        QCOMPARE(WeekCycle::weekNumber(QDate(2026, 8, 10), start, 4), 1);

        QString err;
        QCOMPARE(ScheduleAnalyzer::cycleLength(db.maxWeekType()), 1);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 2), err));
        QCOMPARE(ScheduleAnalyzer::cycleLength(db.maxWeekType()), 2);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 3), err));
        QCOMPARE(ScheduleAnalyzer::cycleLength(db.maxWeekType()), 4);
    }
    void T72_readFailureIsReported() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        const auto fails = [this](auto read) {
            db.clearReadError();
            read();
            return !db.readError().isEmpty();
        };
        QVERIFY(!fails([this] {
            db.getGroups(); db.getTeachers(); db.getClassrooms(); db.getSubjects(); db.getBellSchedule();
            db.getAllScheduleRecords(); db.getFreeClassrooms(1, 1, 0); db.maxWeekType(); db.setting("немає");
        }));

        for (const QString table : {"schedule", "groups", "teachers", "classrooms", "subjects", "bells", "settings"})
            QCOMPARE(count("ALTER TABLE " + table + " RENAME TO broken_" + table), -1);
        QVERIFY(fails([this] { db.getGroups(); }));
        QVERIFY(fails([this] { db.getTeachers(); }));
        QVERIFY(fails([this] { db.getClassrooms(); }));
        QVERIFY(fails([this] { db.getSubjects(); }));
        QVERIFY(fails([this] { db.getBellSchedule(); }));
        QVERIFY(fails([this] { db.getScheduleForGroup(1); }));
        QVERIFY(db.readError().contains("no such table"));
        QVERIFY(fails([this] { db.getFreeClassrooms(1, 1, 0); }));
        QVERIFY(fails([this] { db.maxWeekType(); }));
        QVERIFY(fails([this] { db.setting("semesterStart"); }));
        QVERIFY(fails([this] { ScheduleRecord r; db.getScheduleRecord(1, r); }));

        // Без перевірки занять дзвінки не змінюються.
        QCOMPARE(db.maxUsedPair(), -1);
        QVERIFY(!db.updateBellSchedule({{1, "08:30", "09:50"}}, err));
        QVERIFY(err.contains("не змінено"));
    }
    void T73_importStopsAfterReadFailure() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        auto rows = ScheduleImporter::parse(ScheduleImporter::toRows(db.getAllScheduleRecords()));
        QCOMPARE(count("ALTER TABLE teachers RENAME TO broken_teachers"), -1);
        ImportOptions options;
        options.createMissing = true;
        options.replaceGroups = true;
        const auto report = ScheduleImporter::run(rows, options);
        QVERIFY(report.cancelled);
        QVERIFY(report.failure.contains("довідники"));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 1);
    }
    void T74_suggestedWeek() {
        const auto cell = [this](const QList<int> &weeks) {
            QList<ScheduleRecord> list;
            for (int w : weeks) list << rec(1, 1, 1, 1, 1, w);
            return list;
        };
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({}), 0, 1), 0);
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({}), 2, 2), 2);
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({1}), 0, 2), 2);
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({2}), 0, 2), 1);
        // Повну клітинку не доповнюємо 3-м тижнем: він змінив би цикл усього розкладу.
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({1, 2}), 0, 2), 0);
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({1, 2}), 0, 4), 3);
        QCOMPARE(ScheduleAnalyzer::suggestedWeek(cell({0}), 0, 2), 0);
    }
    void T75_streamIsNotConflict() {
        QString err;
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY2(db.addScheduleRecord(rec(2, 1, 1, 1, 1), err), qPrintable(err));
        QVERIFY2(db.addScheduleRecord(rec(3, 1, 1, 1, 1), err), qPrintable(err));
        QVERIFY(!db.addScheduleRecord(rec(3, 1, 1, 1, 1), err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 3);

        // Відрізняється аудиторія, предмет, викладач або тиждень: це вже різні пари в один час.
        QVERIFY(db.deleteScheduleForGroup(3));
        ScheduleRecord otherSubject = rec(3, 1, 1, 1, 1);
        otherSubject.subjectId = 2;
        QVERIFY(!db.addScheduleRecord(otherSubject, err));
        QVERIFY(!db.addScheduleRecord(rec(3, 1, 2, 1, 1), err));
        QVERIFY(err.contains("викладач"));
        QVERIFY(!db.addScheduleRecord(rec(3, 2, 1, 1, 1), err));
        QVERIFY(err.contains("аудиторія"));
        QVERIFY(!db.addScheduleRecord(rec(3, 1, 1, 1, 1, 2), err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 2);

        const auto records = db.getScheduleForGroup(1);
        QCOMPARE(records.size(), 1);
        QCOMPARE(records.first().groupNames, QStringList({"КІ-106", "КН-223"}));
        QCOMPARE(records.first().groupName, QString("КІ-106"));
        QVERIFY(isStream(records.first()));
        QVERIFY(recordDetails(records.first(), ViewMode::Group).contains("Потік: КІ-106, КН-223"));

        // Однакові записи однієї групи зі старої бази не є потоком.
        QCOMPARE(count("DROP INDEX uq_schedule_cell"), -1);
        QCOMPARE(count("DELETE FROM schedule WHERE group_id = 2"), -1);
        QCOMPARE(count("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type) "
                       "SELECT group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type FROM schedule"), -1);
        QCOMPARE(db.getScheduleForGroup(1).size(), 2);
        QVERIFY(!isStream(db.getScheduleForGroup(1).first()));
    }
    void T76_streamIsSavedAsWhole() {
        QString err;
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err), qPrintable(err));
        const auto idsOf = [this](const ScheduleRecord &lesson) {
            QList<int> ids;
            for (const auto &r : db.getLessonRecords(lesson)) ids << r.id;
            return ids;
        };
        const QList<int> ids = idsOf(rec(0, 1, 1, 1, 1));
        QCOMPARE(ids.size(), 2);

        // Нова аудиторія, час і викладач одразу для всіх груп потоку.
        QVERIFY2(db.saveLesson(rec(0, 2, 2, 3, 2), {1, 2}, ids, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 2);
        const QList<int> moved = idsOf(rec(0, 2, 2, 3, 2));
        QCOMPARE(moved.size(), 2);

        // Третя група в цей час зайнята, тому не змінюється жоден запис.
        QVERIFY(db.addScheduleRecord(rec(3, 1, 3, 4, 4), err));
        QVERIFY(!db.saveLesson(rec(0, 2, 2, 4, 4), {1, 2, 3}, moved, err));
        QVERIFY(err.contains("КІ-405"));
        QCOMPARE(idsOf(rec(0, 2, 2, 3, 2)), moved);
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 3);

        // Одну групу прибрали, іншу додали.
        QVERIFY2(db.saveLesson(rec(0, 2, 2, 3, 2), {2, 3}, moved, err), qPrintable(err));
        QCOMPARE(db.getScheduleForGroup(1).size(), 0);
        QCOMPARE(db.getScheduleForGroup(2).first().groupNames, QStringList({"КІ-405", "КН-223"}));

        QVERIFY(!db.saveLesson(rec(0, 2, 2, 5, 1), {}, {}, err));
        QVERIFY(!db.saveLesson(rec(0, 2, 2, 5, 1), {1}, {9999}, err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 3);
    }
    void T77_streamCountedOnce() {
        QString err;
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2, 3}, {}, err));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 3), err));
        const auto records = db.getScheduleForTeacher(1);
        QCOMPARE(records.size(), 4);
        QCOMPARE(ScheduleAnalyzer::mergeStreams(records).size(), 2);

        const auto hours = ScheduleAnalyzer::pairHours(db.getBellSchedule());
        const auto load = ScheduleAnalyzer::computeLoad(records, hours, 0, 1);
        QCOMPARE(load.lessons, 2.0);
        QCOMPARE(load.hours, hours.value(1) + hours.value(3));
        QCOMPARE(load.windows, 1.0);
        QCOMPARE(ScheduleAnalyzer::computeRoomLoad(records, 5, 0, 1).busyPairs, 2.0);
        QCOMPARE(db.countLessons(Entity::Teacher, 1), 2);
        QCOMPARE(db.countLessons(Entity::Group, 2), 1);

        // Аудиторія потоку вільна для нього самого й зайнята для інших.
        QList<int> ids;
        for (const auto &r : db.getLessonRecords(rec(0, 1, 1, 1, 1))) ids << r.id;
        QCOMPARE(db.getFreeClassrooms(1, 1, 0, ids).size(), 3);
        QCOMPARE(db.getFreeClassrooms(1, 1, 0, {ids.first()}).size(), 2);
        QCOMPARE(db.getFreeClassrooms(1, 1, 0).size(), 2);
    }
    void T78_streamInConflictReport() {
        QString err;
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err));
        QCOMPARE(ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule()).size(), 0);

        // Справжній конфлікт із потоком показано один раз, а не для кожної його групи.
        QCOMPARE(count("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type) "
                       "VALUES (3, 1, 1, 2, 1, 1, 2)"), -1);
        const auto conflicts = ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule());
        QCOMPARE(conflicts.size(), 1);
        QCOMPARE(conflicts.first().type, QString("Викладач"));
        QVERIFY2(conflicts.first().description.contains("потік КІ-106, КН-223 та група КІ-405. [2 тиждень]"),
                 qPrintable(conflicts.first().description));
    }
    void T79_streamSurvivesExportAndImport() {
        QString err;
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err));
        const auto exported = ScheduleImporter::toRows(db.getScheduleForTeacher(1));
        QCOMPARE(exported.size(), 3);
        QCOMPARE(exported[1].first(), QString("КІ-106"));

        ImportOptions options;
        options.replaceGroups = true;
        auto rows = ScheduleImporter::parse(exported);
        auto report = ScheduleImporter::run(rows, options);
        QCOMPARE(report.imported, 2);
        QCOMPARE(db.getLessonRecords(rec(0, 1, 1, 1, 1)).size(), 2);

        // Файл однієї групи не чіпає іншу, і потік відновлюється.
        rows = ScheduleImporter::parse(ScheduleImporter::toRows(db.getScheduleForGroup(1)));
        report = ScheduleImporter::run(rows, options);
        QCOMPARE(report.imported, 1);
        QCOMPARE(db.getScheduleForGroup(2).first().groupNames, QStringList({"КІ-106", "КН-223"}));
    }

    void T80_denseScheduleFitsOnePage() {
        const QString usual = fullPage(5, {0});
        const QString dense = fullPage(6, {1, 2});
        QCOMPARE(pdfPages({usual}), 1);
        QCOMPARE(pdfPages({dense}), 1);

        // Кожна група починає нову сторінку, і щільний розклад не зсуває наступні.
        QCOMPARE(pdfPages({usual, dense, usual}), 3);

        // Якщо для однієї сторінки шрифт став би нечитабельним, решта йде на наступну, а не зникає.
        QVERIFY(pdfPages({fullPage(10, {1, 2, 3, 4})}) > 1);
    }

    void T81_updateIsOfferedOnlyWithTrustedInstaller() {
        const QString root = "https://github.com/";
        const auto parse = [&](const QByteArray &json, const char *current, ReleaseInfo &release) {
            return UpdatePolicy::parseRelease(json, QVersionNumber::fromString(QLatin1String(current)), root, release);
        };
        const QByteArray good = releaseJson("1.10.0", root, "installer");

        // 1.10 новіша за 1.9, хоча за абеткою стоїть раніше.
        ReleaseInfo release;
        QCOMPARE(parse(good, "1.9.1", release), UpdatePolicy::Answer::Newer);
        QCOMPARE(release.version.toString(), QString("1.10.0"));
        QCOMPARE(release.size, 9);
        QCOMPARE(release.sha256, QCryptographicHash::hash("installer", QCryptographicHash::Sha256).toHex());
        QCOMPARE(parse(good, "1.10.0", release), UpdatePolicy::Answer::Latest);
        QCOMPARE(parse(good, "1.11.0", release), UpdatePolicy::Answer::Latest);

        const auto changed = [&](const QByteArray &from, const QByteArray &to) {
            QByteArray json = good;
            json.replace(from, to);
            return json;
        };
        QCOMPARE(parse(changed("\"draft\":false", "\"draft\":true"), "1.9.1", release), UpdatePolicy::Answer::Latest);
        QCOMPARE(parse(changed("\"prerelease\":false", "\"prerelease\":true"), "1.9.1", release), UpdatePolicy::Answer::Latest);

        ReleaseInfo untouched;
        for (const QByteArray &json : {changed("sha256:", "md5:"), changed("sha256:", "sha256:zz"), changed("https://", "http://"),
                                       changed("github.com", "example.com"), changed("\"size\":9", "\"size\":0"),
                                       changed("-Windows.exe", "-Windows.zip"), changed("v1.10.0", "next"), QByteArray("{}"), QByteArray()}) {
            QCOMPARE(parse(json, "1.9.1", untouched), UpdatePolicy::Answer::Invalid);
            QVERIFY(!untouched.isValid());
        }
    }

    void T82_updateSettingsAndReminders() {
        const QDate today(2026, 12, 22);
        const QDateTime now(today, QTime(12, 0));
        using UpdatePolicy::StartAction;

        // Без збережених налаштувань програма оновлюється сама, а після вимкнення нагадує раз на тиждень.
        QSettings store(m_dir.filePath("update.ini"), QSettings::IniFormat);
        UpdateSettings settings = UpdateSettings::load(store);
        QVERIFY(settings.automatic);
        QCOMPARE(settings.remindDays, 7);
        QCOMPARE(UpdatePolicy::startAction(settings, true, now), StartAction::Download);
        QCOMPARE(UpdatePolicy::startAction(settings, false, now), StartAction::Remind);

        settings.automatic = false;
        settings.postponedOn = today;
        for (const auto &choice : UpdatePolicy::reminderChoices()) {
            settings.remindDays = choice.first;
            settings.save(store);
            const UpdateSettings saved = UpdateSettings::load(store);
            QVERIFY(!saved.automatic);
            QCOMPARE(saved.remindDays, choice.first);
            QCOMPARE(saved.postponedOn, today);

            const auto after = [&](int days) { return UpdatePolicy::startAction(saved, true, now.addDays(days)); };
            if (choice.first == UpdatePolicy::kNeverRemind) {
                QCOMPARE(after(3650), StartAction::Nothing);
                continue;
            }
            if (choice.first > 0) QCOMPARE(after(choice.first - 1), StartAction::Nothing);
            QCOMPARE(after(choice.first), StartAction::Remind);
        }

        // Щойно GitHub відповів, що версія остання, тож удруге поспіль не питаємо. Переведений назад годинник не заважає.
        settings = UpdateSettings();
        settings.latestAt = now;
        QCOMPARE(UpdatePolicy::startAction(settings, true, now.addSecs(3600)), StartAction::Nothing);
        QCOMPARE(UpdatePolicy::startAction(settings, true, now.addDays(1)), StartAction::Download);
        QCOMPARE(UpdatePolicy::startAction(settings, true, now.addDays(-1)), StartAction::Download);
        QVERIFY(UpdatePolicy::reminderDue(7, today.addDays(30), today));
    }

    void T83_onlyInstalledCopyUpdatesItself() {
        const QString installed = m_dir.filePath("Program Files/Clashless");
        const QString portable = m_dir.filePath("Portable");
        QVERIFY(QDir().mkpath(installed + "/bin"));
        QVERIFY(QDir().mkpath(portable + "/bin"));

        const QString quoted = "\"" + QDir::toNativeSeparators(installed + "/Uninstall.exe") + "\"";
        QCOMPARE(UpdatePolicy::installDir(quoted, installed + "/bin"), QDir::cleanPath(installed));
        QCOMPARE(UpdatePolicy::installDir(installed + "/Uninstall.exe", installed + "/bin"), QDir::cleanPath(installed));
        QCOMPARE(UpdatePolicy::installDir(quoted, portable + "/bin"), QString());
        QCOMPARE(UpdatePolicy::installDir(QString(), portable + "/bin"), QString());
        QCOMPARE(UpdatePolicy::installDir("C:/Missing/Uninstall.exe", "C:/Missing/bin"), QString());
    }

    void T84_downloadedInstallerIsVerified() {
        const QByteArray installer(300000, 'x');
        QByteArray served = installer;
        int downloads = 0;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QString root = QString("http://127.0.0.1:%1/").arg(server.serverPort());
        connect(&server, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const bool latest = socket->readAll().startsWith("GET /latest");
                if (!latest) ++downloads;
                const QByteArray body = latest ? releaseJson("1.10.0", root, installer) : served;
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });

        const QString previousVersion = QCoreApplication::applicationVersion();
        QCoreApplication::setApplicationVersion("1.9.1");
        const QString cache = m_dir.filePath("update");
        const QString file = cache + "/Clashless-1.10.0-Windows.exe";
        const auto run = [&](Updater &updater) {
            updater.check();
            QTRY_COMPARE(updater.state(), Updater::State::Available);
            updater.download();
            QTRY_VERIFY(updater.state() != Updater::State::Downloading);
        };

        // Підмінений, обрізаний і задовгий файли не лишаються на диску.
        QByteArray damaged = installer;
        damaged[5] = 'y';
        for (const QByteArray &body : {damaged, installer.left(1000), installer + "z"}) {
            served = body;
            Updater updater({QUrl(root + "latest"), root}, cache);
            run(updater);
            QCOMPARE(updater.state(), Updater::State::Available);
            QVERIFY(!updater.error().isEmpty());
            QVERIFY(QDir(cache).entryList(QDir::Files).isEmpty());
        }

        served = installer;
        downloads = 0;
        for (int i = 0; i < 2; ++i) {
            Updater updater({QUrl(root + "latest"), root}, cache);
            run(updater);
            QCOMPARE(updater.state(), Updater::State::Ready);
            QVERIFY(updater.error().isEmpty());
            QCOMPARE(QFileInfo(file).size(), installer.size());
        }
        // Другого разу взято вже завантажений файл.
        QCOMPARE(downloads, 1);

        // Після оновлення завантажене прибирається.
        QCoreApplication::setApplicationVersion("1.10.0");
        Updater updater({QUrl(root + "latest"), root}, cache);
        updater.check();
        QTRY_COMPARE(updater.state(), Updater::State::Latest);
        QVERIFY(!QDir(cache).exists());
        QCoreApplication::setApplicationVersion(previousVersion);
    }

    void T67_themeNumbersAndCategories() {
        // Номери 0-2 уже збережені в користувачів.
        QCOMPARE(ThemePalette::info(0).id, Theme::System);
        QCOMPARE(ThemePalette::info(1).id, Theme::Light);
        QCOMPARE(ThemePalette::info(2).id, Theme::Dark);
        QCOMPARE(ThemePalette::info(-1).id, Theme::System);
        QCOMPARE(ThemePalette::info(999).id, Theme::System);

        QSet<int> ids;
        QSet<QString> names;
        for (const auto &theme : ThemePalette::all()) {
            ids << static_cast<int>(theme.id);
            names << theme.name;
            if (theme.category == ThemeCategory::Other) continue;
            QCOMPARE(ThemePalette::isDark(ThemePalette::make(theme.colors)), theme.category == ThemeCategory::Dark);
        }
        QCOMPARE(ids.size(), ThemePalette::all().size());
        QCOMPARE(names.size(), ThemePalette::all().size());
    }
};

QTEST_MAIN(TstSmartSchedule)
#include "tst_smartschedule.moc"
