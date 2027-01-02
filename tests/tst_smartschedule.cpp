#include <QtTest>
#include <cmath>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSignalSpy>
#include <QXmlStreamReader>
#include <QElapsedTimer>
#include <QThread>
#include <memory>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QBuffer>
#include <QHeaderView>
#include <QScrollBar>
#include <QProcess>
#include <QTextBlock>
#include <QTcpServer>
#include <QTcpSocket>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>
#include "autobackup.h"
#include "databasemanager.h"
#include "demodata.h"
#include "language.h"
#include "namelookup.h"
#include "filedialogs.h"
#include "scheduleimporter.h"
#include "scheduleanalysis.h"
#include "curriculum.h"
#include "schedulegenerator.h"
#include "schedulegrid.h"
#include "report.h"
#include "schedulehtml.h"
#include "schedulexlsx.h"
#include "schedulesite.h"
#include "icalendar.h"
#include "studycalendar.h"
#include "subjectcombo.h"
#include "tablefile.h"
#include "weekcycle.h"
#include "themepalette.h"
#include "updater.h"
#include "userguide.h"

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
    // Записи, на які посилаються тести: номери 1-3 для груп, аудиторій і предметів, 1-2 для викладачів.
    void addSamples() {
        const bool english = Lang::isEnglish();
        QSqlQuery q(QSqlDatabase::database());
        for (const char *sql : {
                 english ? "INSERT INTO groups (name) VALUES ('CS-106'), ('SE-223'), ('CS-405');"
                         : "INSERT INTO groups (name) VALUES ('КІ-106'), ('КН-223'), ('КІ-405');",
                 english ? "INSERT INTO teachers (full_name, department) VALUES ('O. Martsiuk', 'Systems Programming'), ('M. Henyk', 'Computer Science');"
                         : "INSERT INTO teachers (full_name, department) VALUES ('Марцюк О. В.', 'Системного програмування'), ('Геник М. С.', 'Інформатики');",
                 "INSERT INTO classrooms (room_number, capacity) VALUES ('201', 30), ('204', 40), ('312', 25);",
                 english ? "INSERT INTO subjects (name, color_hex) VALUES ('Systems Programming', '#4CAF50'), ('C++ Basics', '#2196F3'), ('Databases', '#FF9800');"
                         : "INSERT INTO subjects (name, color_hex) VALUES ('Системне програмування', '#4CAF50'), ('Основи C++', '#2196F3'), ('Бази даних', '#FF9800');"}) {
            QVERIFY2(q.exec(QString::fromUtf8(sql)), sql);
        }
        db.undoLog().clear();
    }
    // Повертає українську, навіть коли перевірка не пройшла й тест перервано.
    struct UkrainianAgain {
        ~UkrainianAgain() { Lang::use("uk"); }
    };
    static QRegularExpression ukrainianLetter() { return QRegularExpression("[\\x{0400}-\\x{04FF}«»]"); }
    static bool hasUkrainian(const QString &text) { return text.contains(ukrainianLetter()); }

    int count(const QString &sql) {
        QSqlQuery q(QSqlDatabase::database());
        q.exec(sql);
        return q.next() ? q.value(0).toInt() : -1;
    }

    // Сторінка розкладу, де в кожній клітинці стоять потокові пари на вказані тижні.
    static QString fullPage(int pairs, const QList<int> &weeks, LessonType type = LessonType::None) {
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
                    r.groupId = 1; r.subjectId = week + 1; r.teacherId = week + 1; r.classroomId = week + 1; r.lessonType = type;
                    r.subjectName = "Об'єктно-орієнтоване програмування"; r.teacherName = "Бондаренко О. І."; r.roomNumber = "305";
                    r.groupName = "КІ-106"; r.groupNames = QStringList{"ІПЗ-31", "КІ-106", "КН-223"}; r.colorHex = "#2196F3";
                    records << r;
                }
            }
        }
        return ScheduleHtml::page("Розклад групи КІ-106", "Усі тижні", bells, records, ViewMode::Group);
    }

    static QByteArray sheetXml(const QString &path, int number) {
        QXlsx::ZipReader reader(path);
        return reader.fileData(QString("xl/worksheets/sheet%1.xml").arg(number));
    }

    // Кількість сторінок у збереженому PDF, -1, якщо файл не створено.
    int pdfPages(const QStringList &schedules, qreal minScale = ScheduleHtml::MinScale) {
        const QString path = m_dir.filePath("pages.pdf");
        QFile::remove(path);
        QFile file(path);
        if (!ScheduleHtml::savePdf(schedules, path, minScale) || !file.open(QIODevice::ReadOnly)) return -1;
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

    // Увесь вміст бази, крім налаштувань, разом із номерами рядків.
    QString dump() {
        QString text;
        QSqlQuery q(QSqlDatabase::database());
        QStringList tables = QSqlDatabase::database().tables();
        tables.sort();
        for (const QString &table : tables) {
            if (table == "settings" || table == "undo_log" || table.startsWith("sqlite_")) continue;
            q.exec("SELECT rowid, * FROM " + table + " ORDER BY rowid");
            while (q.next()) {
                text += table;
                for (int i = 0; i < q.record().count(); ++i) text += "|" + q.value(i).toString();
                text += QChar(kNewLine);
            }
        }
        return text;
    }

    static PlanItem planItem(const QList<int> &groups, int subject, int teacher, int pairsPerTwoWeeks, int room = 0, int subgroup = 0) {
        PlanItem item;
        item.groupIds = groups; item.subjectId = subject; item.teacherId = teacher;
        item.pairsPerTwoWeeks = pairsPerTwoWeeks; item.classroomId = room; item.subgroup = subgroup;
        return item;
    }

    // Те саме, що збирає для генератора вікно програми.
    GeneratorInput generatorInput() {
        GeneratorInput input;
        input.plan = db.getPlanItems();
        input.schedule = db.getAllScheduleRecords();
        input.groups = db.getGroups();
        input.rooms = db.getClassrooms();
        for (const auto &bell : db.getBellSchedule()) input.pairs << bell.pairNumber;
        for (const auto &teacher : db.getTeachers()) input.wishes.insert(teacher.id, db.getTeacherWishes(teacher.id));
        return input;
    }

    // Порожньо, якщо в складеному розкладі немає ні накладок, ні зауважень, і день не довший за дозволений.
    static QString scheduleProblem(const GeneratorInput &input, const GeneratorResult &result) {
        QList<BellItem> bells;
        for (int pair : input.pairs) bells << BellItem{pair, "08:00", "09:00"};
        const auto all = result.kept + result.lessons;
        for (const auto &conflict : ScheduleAnalyzer::findConflicts(all, bells)) {
            if (conflict.type != "Побажання") return conflict.description;
        }
        for (const auto &r : result.lessons) {
            if (r.wish == WishLevel::Busy) return "викладач не може: " + r.teacherName;
            if (r.wish != input.wishes.value(r.teacherId).at(r.dayOfWeek, r.pairNumber)) return QString("неправильна позначка побажання");
        }
        if (input.maxTeacherPairsPerDay > 0) {
            QMap<QList<int>, int> load;
            for (const auto &r : ScheduleAnalyzer::mergeStreams(all)) {
                for (int week = 1; week <= 4; ++week) {
                    if (ScheduleAnalyzer::occupies(r, week) && ++load[{r.teacherId, r.dayOfWeek, week}] > input.maxTeacherPairsPerDay) return "забагато пар на день: " + r.teacherName;
                }
            }
        }
        // Те, що показує вікно плану після запису, має збігатися зі звітом генератора.
        double missing = 0, reported = 0;
        const auto coverage = Curriculum::cover(input.plan, all);
        for (const auto &item : input.plan) missing += (Curriculum::neededPerFourWeeks(item) - qMin(Curriculum::neededPerFourWeeks(item), coverage.placed.value(item.id))) / 4.0;
        for (const auto &entry : result.unplaced) reported += entry.pairsPerWeek;
        if (!qFuzzyCompare(1 + missing, 1 + reported)) return QString("у плані бракує %1, а у звіті %2").arg(missing).arg(reported);

        QMap<QList<int>, int> load;
        for (const auto &r : all) {
            if (r.dayOfWeek > input.days) return "зайвий день";
            for (int week = 1; week <= 4; ++week) {
                for (int part = 1; part <= MaxSubgroup; ++part) {
                    if ((r.weekType == 0 || r.weekType == week) && (r.subgroup == 0 || r.subgroup == part)
                        && ++load[{r.groupId, r.dayOfWeek, week, part}] > input.maxPairsPerDay) return "забагато пар на день: " + r.groupName;
                }
            }
        }
        return QString();
    }

    static void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos) {
        const bool move = type == QEvent::MouseMove;
        QMouseEvent event(type, pos, widget->mapToGlobal(pos), move ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(widget, &event);
    }

private slots:
    void init() {
        m_path = m_dir.filePath(QString("t%1.db").arg(QTest::currentTestFunction()));
        QFile::remove(m_path);
        QVERIFY(db.connectToDatabase(m_path));
        addSamples();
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
        QVERIFY(!db.saveGroup(0, "КІ-106", 0, err));
        QVERIFY(!db.saveSubject(0, "Бази даних", "#FFFFFF", err));
        QVERIFY(!db.saveClassroom(0, "201", 10, err));
    }
    void T11_emptyAndInvalidInput() {
        QString err;
        QVERIFY(!db.saveGroup(0, "   ", 0, err));
        QVERIFY(!db.saveTeacher(0, "", "", err));
        QVERIFY(!db.addScheduleRecord(rec(0, 1, 1, 1, 1), err));
        QVERIFY(!db.deleteEntity(Entity::Group, 0, err));
    }
    void T12_sqlInjectionTreatedAsData() {
        QString err;
        const QString evil = "x'); DROP TABLE schedule;--";
        QVERIFY2(db.saveGroup(0, evil, 0, err), qPrintable(err));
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
            {"КІ-106", "Неділя", "1", "Постійно", "Бази даних", "Марцюк О. В.", "201"},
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
        QVERIFY2(db.saveGroup(0, "КІ-106а", 0, err), qPrintable(err));
        QVERIFY2(db.saveGroup(0, "КІ-106А", 0, err), qPrintable(err));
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
        QVERIFY2(db.saveGroup(0, "НОВА", 0, err), qPrintable(err));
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
        // Тип заняття додає картці рядок.
        QCOMPARE(pdfPages({fullPage(6, {0}, LessonType::Practice)}), 1);
        QCOMPARE(pdfPages({fullPage(6, {1, 2}, LessonType::Practice)}), 1);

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

        // Після оновлення завантажене прибирається, а файл, який поруч зберіг користувач, лишається.
        QCoreApplication::setApplicationVersion("1.10.0");
        const QStringList own = {"attempt-1.10.0", "Clashless-1.9.1-Windows.exe", "Clashless-1.10.0-Windows.exe.part", "ClashlessUpdate.exe"};
        const QString saved = "КІ-405.pdf";
        for (const auto &name : own + QStringList{saved}) {
            QFile f(cache + "/" + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        const auto checkLatest = [&] {
            Updater updater({QUrl(root + "latest"), root}, cache);
            updater.check();
            QTRY_COMPARE(updater.state(), Updater::State::Latest);
        };
        checkLatest();
        QCOMPARE(QDir(cache).entryList(QDir::Files), QStringList{saved});

        QVERIFY(QFile::remove(cache + "/" + saved));
        checkLatest();
        QVERIFY(!QDir(cache).exists());
        QCoreApplication::setApplicationVersion(previousVersion);
    }

    void T85_oldDatabaseIsUpgraded() {
        // База в тому вигляді, у якому її створювала версія 1.10.0.
        const QString old = m_dir.filePath("v1100.db");
        QFile::remove(old);
        {
            QSqlDatabase base = QSqlDatabase::addDatabase("QSQLITE", "old");
            base.setDatabaseName(old);
            QVERIFY(base.open());
            QSqlQuery q(base);
            for (const char *sql : {
                     "CREATE TABLE groups (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE)",
                     "CREATE TABLE teachers (id INTEGER PRIMARY KEY AUTOINCREMENT, full_name TEXT NOT NULL, department TEXT)",
                     "CREATE TABLE classrooms (id INTEGER PRIMARY KEY AUTOINCREMENT, room_number TEXT NOT NULL UNIQUE, "
                     "capacity INTEGER NOT NULL DEFAULT 30 CHECK(capacity > 0))",
                     "CREATE TABLE subjects (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, color_hex TEXT)",
                     "CREATE TABLE bells (pair_number INTEGER PRIMARY KEY, start_time TEXT NOT NULL, end_time TEXT NOT NULL)",
                     "CREATE TABLE schedule (id INTEGER PRIMARY KEY AUTOINCREMENT, "
                     "group_id INTEGER NOT NULL REFERENCES groups(id) ON DELETE CASCADE, "
                     "subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE, "
                     "teacher_id INTEGER NOT NULL REFERENCES teachers(id) ON DELETE CASCADE, "
                     "classroom_id INTEGER NOT NULL REFERENCES classrooms(id) ON DELETE CASCADE, "
                     "day_of_week INTEGER NOT NULL, pair_number INTEGER NOT NULL, week_type INTEGER NOT NULL DEFAULT 0)",
                     "CREATE UNIQUE INDEX uq_schedule_cell ON schedule(group_id, day_of_week, pair_number, week_type)",
                     "INSERT INTO groups (name) VALUES ('Стара-1'), ('Стара-2')",
                     "INSERT INTO teachers (full_name, department) VALUES ('Перший П. П.', 'К1'), ('Другий Д. Д.', 'К2')",
                     "INSERT INTO classrooms (room_number, capacity) VALUES ('1', 10), ('2', 20)",
                     "INSERT INTO subjects (name, color_hex) VALUES ('Предмет', '#123456')",
                     "INSERT INTO bells VALUES (1, '08:30', '09:50'), (2, '10:10', '11:30')",
                     "INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type) "
                     "VALUES (1, 1, 1, 1, 1, 1, 0), (2, 1, 2, 2, 3, 2, 1)"})
                QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
            q.finish();
            base.close();
        }
        QSqlDatabase::removeDatabase("old");
        const QString backup = m_dir.filePath("v1100-backup.db");
        QFile::remove(backup);
        QVERIFY(QFile::copy(old, backup));

        db.closeDatabase();
        QVERIFY(db.connectToDatabase(old));
        const auto check = [this] {
            const auto records = db.getAllScheduleRecords();
            QCOMPARE(records.size(), 2);
            QCOMPARE(records[1].groupName, QString("Стара-2"));
            QCOMPARE(records[1].teacherName, QString("Другий Д. Д."));
            QCOMPARE(records[1].weekType, 1);
            QCOMPARE(records[1].subgroup, 0);
            QCOMPARE(db.getGroups().first().students, 0);
            QVERIFY(ScheduleAnalyzer::findConflicts(records, db.getBellSchedule()).isEmpty());
        };
        check();

        // Паралельні пари підгруп зберігаються, а однакові записи індекс і далі відхиляє.
        QString err;
        ScheduleRecord first = rec(1, 1, 1, 5, 1), second = rec(1, 2, 2, 5, 1);
        first.subgroup = 1;
        second.subgroup = 2;
        QVERIFY2(db.addScheduleRecord(first, err), qPrintable(err));
        QVERIFY2(db.addScheduleRecord(second, err), qPrintable(err));
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(!q.exec("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type, subgroup) "
                        "VALUES (1, 1, 1, 1, 5, 1, 0, 2)"));

        // Версія 1.10.0 створює індекс із тією самою назвою, тому нового не замінить, а її запис стосується всієї групи.
        QVERIFY(q.exec("CREATE UNIQUE INDEX IF NOT EXISTS uq_schedule_cell ON schedule(group_id, day_of_week, pair_number, week_type)"));
        QVERIFY(q.exec("INSERT INTO schedule (group_id, subject_id, teacher_id, classroom_id, day_of_week, pair_number, week_type) "
                       "VALUES (2, 1, 1, 1, 4, 1, 0)"));
        QCOMPARE(count("SELECT subgroup FROM schedule WHERE day_of_week = 4"), 0);
        q.finish();

        db.closeDatabase();
        QVERIFY(db.connectToDatabase(old));
        QCOMPARE(db.getAllScheduleRecords().size(), 5);

        // Стара резервна копія теж підходить.
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        check();
    }
    void T86_subgroupConflicts() {
        const auto part = [this](int group, int teacher, int room, int subgroup, int week = 0) {
            ScheduleRecord r = rec(group, teacher, room, 1, 1, week);
            r.subgroup = subgroup;
            return r;
        };
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const int third = count("SELECT id FROM teachers WHERE full_name = 'Третій Т. Т.'");

        QVERIFY(db.addScheduleRecord(part(1, 1, 1, 1), err));
        QVERIFY(!db.addScheduleRecord(part(1, 2, 2, 1), err));
        QVERIFY2(err.contains("КІ-106 (1 підгр.)"), qPrintable(err));
        QVERIFY(!db.addScheduleRecord(part(1, 2, 2, 0), err));
        QVERIFY(err.contains("група") || err.contains("групи"));
        // Підгрупи різні, але викладач або аудиторія ті самі.
        QVERIFY(!db.addScheduleRecord(part(1, 1, 2, 2), err));
        QVERIFY(err.contains("викладач"));
        QVERIFY(!db.addScheduleRecord(part(1, 2, 1, 2), err));
        QVERIFY(err.contains("аудиторія"));
        QVERIFY(!db.addScheduleRecord(part(1, 1, 1, 2), err));
        QVERIFY2(db.addScheduleRecord(part(1, 2, 2, 2), err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 2);

        // Після двох підгруп уся група зайнята, а третя підгрупа вільна.
        QVERIFY(!db.addScheduleRecord(part(1, third, 3, 0), err));
        QVERIFY2(db.addScheduleRecord(part(1, third, 3, 3), err), qPrintable(err));
        QVERIFY(ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule()).isEmpty());

        // Те саме бачить звіт у базі, зміненій іншою програмою.
        const auto types = [this](const QList<ScheduleRecord> &records) {
            QStringList list;
            for (const auto &c : ScheduleAnalyzer::findConflicts(records, db.getBellSchedule())) list << c.type;
            return list;
        };
        QCOMPARE(types({part(1, 1, 1, 1), part(1, 2, 2, 2)}), QStringList());
        QCOMPARE(types({part(1, 1, 1, 1), part(1, 2, 2, 1)}), QStringList({"Група"}));
        QCOMPARE(types({part(1, 1, 1, 0), part(1, 2, 2, 2)}), QStringList({"Група"}));
        QCOMPARE(types({part(1, 1, 1, 1, 1), part(1, 2, 2, 1, 2)}), QStringList());
        QCOMPARE(types({part(1, 1, 1, 1), part(1, 1, 2, 2)}), QStringList({"Викладач"}));
        QCOMPARE(types({part(1, 1, 1, 1), part(1, 2, 1, 2)}), QStringList({"Аудиторія"}));

        // Перша підгрупа однієї групи й уся інша група - різні пари, а не потік.
        QVERIFY(!sameLesson(part(1, 1, 1, 1), part(2, 1, 1, 0)));
        QCOMPARE(types({part(1, 1, 1, 1), part(2, 1, 1, 0)}), QStringList({"Викладач", "Аудиторія"}));
        QCOMPARE(types({part(1, 1, 1, 1), part(2, 1, 1, 1)}), QStringList());
    }
    void T87_subgroupLessonIsEditedAndSuggested() {
        QString err;
        ScheduleRecord lesson = rec(0, 1, 1, 2, 3);
        lesson.subgroup = 1;
        QVERIFY2(db.saveLesson(lesson, {1, 2}, {}, err), qPrintable(err));
        ScheduleRecord other = rec(1, 2, 2, 2, 3);
        other.subgroup = 2;
        QVERIFY2(db.addScheduleRecord(other, err), qPrintable(err));

        const auto cell = db.getScheduleForGroup(1);
        QCOMPARE(cell.size(), 2);
        QCOMPARE(cell[0].subgroup, 1);
        QCOMPARE(cell[0].groupNames, QStringList({"КІ-106", "КН-223"}));
        QCOMPARE(cell[1].groupNames, QStringList({"КІ-106"}));
        QCOMPARE(db.countLessons(Entity::Group, 1), 2);

        // Редагування знаходить записи лише своєї підгрупи й не конфліктує із собою.
        ScheduleRecord loaded;
        QVERIFY(db.getScheduleRecord(cell[0].id, loaded));
        QCOMPARE(loaded.subgroup, 1);
        QList<int> ids;
        for (const auto &r : db.getLessonRecords(loaded)) ids << r.id;
        QCOMPARE(ids.size(), 2);
        loaded.classroomId = 3;
        QVERIFY2(db.saveLesson(loaded, {1, 2}, ids, err), qPrintable(err));
        QCOMPARE(db.getScheduleForGroup(1).size(), 2);
        QCOMPARE(db.getScheduleForGroup(2).first().roomNumber, QString("312"));
        QCOMPARE(db.getScheduleForGroup(2).first().subgroup, 1);

        // Пару всієї групи можна передати одній підгрупі, а потім іншій.
        QVERIFY(db.addScheduleRecord(rec(3, 1, 1, 4, 2), err));
        ScheduleRecord whole = db.getScheduleForGroup(3).first();
        for (int subgroup : {1, 2, 0}) {
            whole.subgroup = subgroup;
            QVERIFY2(db.saveLesson(whole, {3}, {db.getScheduleForGroup(3).first().id}, err), qPrintable(err));
            QCOMPARE(db.getScheduleForGroup(3).size(), 1);
            QCOMPARE(db.getScheduleForGroup(3).first().subgroup, subgroup);
        }

        const auto suggest = [this](const QList<QPair<int, int>> &inCell) {
            QList<ScheduleRecord> records;
            for (const auto &p : inCell) {
                records << rec(1, 1, 1, 1, 1, p.first);
                records.last().subgroup = p.second;
            }
            const auto next = ScheduleAnalyzer::suggestedParallel(records);
            return qMakePair(next.weekType, next.subgroup);
        };
        QCOMPARE(suggest({}), qMakePair(0, 0));
        QCOMPARE(suggest({{0, 0}}), qMakePair(0, 0));
        QCOMPARE(suggest({{0, 1}}), qMakePair(0, 2));
        QCOMPARE(suggest({{2, 2}}), qMakePair(2, 1));
        QCOMPARE(suggest({{1, 0}, {2, 1}}), qMakePair(2, 2));
        QCOMPARE(suggest({{0, 1}, {0, 2}}), qMakePair(0, 0));
        QCOMPARE(suggest({{0, 1}, {0, 3}}), qMakePair(0, 2));
    }
    void T88_subgroupExportAndImport() {
        QString err;
        ScheduleRecord first = rec(1, 1, 1, 1, 1), second = rec(1, 2, 2, 1, 1);
        first.subgroup = 1;
        second.subgroup = 2;
        QVERIFY(db.addScheduleRecord(first, err));
        QVERIFY(db.addScheduleRecord(second, err));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 2, 2), err));

        ImportOptions options;
        options.replaceGroups = true;
        const auto exported = ScheduleImporter::toRows(db.getScheduleForGroup(1));
        for (const QString suffix : {"xlsx", "csv"}) {
            const QString path = m_dir.filePath("subgroups." + suffix);
            QVERIFY2(suffix == "csv" ? Csv::write(path, exported, err) : TableFile::writeSheets(path, {{"Дані", exported}}, err), qPrintable(err));
            auto rows = ScheduleImporter::parse(TableFile::readSheet(path, "Дані", err));
            QCOMPARE(rows.size(), 3);
            const auto report = ScheduleImporter::run(rows, options);
            QVERIFY2(report.errors.isEmpty(), qPrintable(report.errors.join("; ")));
            const auto records = db.getScheduleForGroup(1);
            QCOMPARE(records.size(), 3);
            QCOMPARE(records[0].subgroup, 1);
            QCOMPARE(records[1].subgroup, 2);
            QCOMPARE(records[1].teacherName, QString("Геник М. С."));
            QCOMPARE(records[2].subgroup, 0);
        }

        const QStringList row = {"КІ-106", "3", "1", "0", "Бази даних", "Марцюк О. В.", "201"};
        const auto parseOne = [&row](const QStringList &header, const QString &last) {
            const auto rows = ScheduleImporter::parse(header.isEmpty() ? QList<QStringList>{row + QStringList{last}}
                                                                       : QList<QStringList>{header, row + QStringList{last}});
            return rows.first().error.isEmpty() ? rows.first().record.subgroup : -1;
        };
        const QStringList header = ScheduleImporter::header().mid(0, 8);
        QCOMPARE(parseOne(header, QString()), 0);
        QCOMPARE(parseOne(header, "Уся група"), 0);
        QCOMPARE(parseOne(header, "2 підгрупа"), 2);
        QCOMPARE(parseOne({}, "1"), 1);
        QCOMPARE(parseOne(header, "5"), -1);
        QCOMPARE(parseOne(header, "1,2"), -1);
        QCOMPARE(parseOne(header, "перша"), -1);
        // У файлі без стовпця підгруп далі можуть стояти власні нотатки.
        QCOMPARE(parseOne(header.mid(0, 7), "замінити"), 0);
        QCOMPARE(parseOne(header.mid(0, 7) + QStringList{"Примітка"}, "2"), 0);
    }
    void T89_windowsOfSubgroups() {
        const auto part = [this](int pair, int subgroup, int week = 0) {
            ScheduleRecord r = rec(1, 1, 1, 1, pair, week);
            r.subgroup = subgroup;
            return r;
        };
        const auto windows = [](const QList<ScheduleRecord> &records, int week = 0) {
            QStringList list;
            for (const auto &w : ScheduleAnalyzer::findGroupWindows(records, week)) list << QString("%1:%2").arg(w.pair).arg(w.subgroup);
            return list;
        };
        // Різні підгрупи приходять на різні пари, і вікон між ними ні в кого немає.
        QCOMPARE(windows({part(1, 1), part(4, 2)}), QStringList());
        // Під час лабораторної першої підгрупи друга чекає, навіть якщо своїх пар не має.
        QCOMPARE(windows({part(1, 0), part(2, 1), part(3, 0)}), QStringList({"2:2"}));
        QCOMPARE(windows({part(1, 0), part(3, 1)}), QStringList({"2:1"}));
        const QList<ScheduleRecord> alternating = {part(1, 0), part(2, 1, 1), part(2, 2, 2), part(3, 0)};
        QCOMPARE(windows(alternating, 1), QStringList({"2:2"}));
        QCOMPARE(windows(alternating, 2), QStringList({"2:1"}));
        QCOMPARE(windows({part(1, 0), part(2, 1), part(3, 0), part(5, 2)}), QStringList({"2:2", "4:2"}));
        // Порожня клітинка: вікно в обох підгруп або лише в однієї.
        QCOMPARE(windows({part(1, 0), part(3, 1), part(3, 2)}), QStringList({"2:0"}));
        QCOMPARE(windows({part(1, 0), part(3, 1), part(1, 2)}), QStringList({"2:1"}));
        QCOMPARE(windows({part(1, 0), part(4, 0)}), QStringList({"2:0", "3:0"}));

        // Викладач веде всі підгрупи, тому для нього це справжнє вікно.
        const QList<ScheduleRecord> records = {part(1, 1), part(3, 2)};
        QCOMPARE(ScheduleAnalyzer::findWindows(records, 0).size(), 1);
        QCOMPARE(ScheduleAnalyzer::computeLoad(records, {}, 0, 1).windows, 1.0);
        QCOMPARE(ScheduleAnalyzer::computeLoad(records, {}, 0, 1).lessons, 2.0);
    }
    void T90_smallRoomIsReported() {
        QCOMPARE(studentsOnLesson(25, 0, 0), 25);
        QCOMPARE(studentsOnLesson(25, 0, 1), 13);
        QCOMPARE(studentsOnLesson(25, 3, 1), 9);
        QCOMPARE(studentsOnLesson(25, 0, 3), 9);
        QCOMPARE(studentsOnLesson(0, 2, 1), 0);

        // Аудиторія 201 має 30 місць.
        QString err;
        QVERIFY(db.saveGroup(1, "КІ-106", 20, err));
        QVERIFY(db.saveGroup(2, "КН-223", 15, err));
        QCOMPARE(count("SELECT student_count FROM groups WHERE id = 1"), 20);
        const auto remarks = [this] {
            QStringList list;
            for (const auto &c : ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule())) {
                list << (c.remark ? c.type + ": " + c.description : "конфлікт " + c.description);
            }
            return list;
        };
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1}, {}, err));
        QCOMPARE(remarks(), QStringList());

        // Потік не вміщується. Пару збережено: це зауваження, а не заборона.
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 1, 2), {1, 2}, {}, err), qPrintable(err));
        QCOMPARE(remarks(), QStringList({"Місткість: Аудиторія 201 замала: місць 30, а студентів 35 (потік КІ-106, КН-223)."}));

        // Третя група без указаної кількості: відомо лише, що студентів не менше.
        QVERIFY(db.addScheduleRecord(rec(3, 1, 1, 1, 2), err));
        QCOMPARE(remarks().size(), 1);
        QVERIFY(remarks().first().contains("щонайменше 35"));

        // Половини груп уміщуються.
        QVERIFY(db.deleteScheduleForGroup(1) && db.deleteScheduleForGroup(2) && db.deleteScheduleForGroup(3));
        ScheduleRecord half = rec(0, 1, 1, 1, 2);
        half.subgroup = 1;
        QVERIFY(db.saveLesson(half, {1, 2}, {}, err));
        QCOMPARE(remarks(), QStringList());
        QCOMPARE(db.getScheduleForGroup(1).first().students, 10);

        // Без кількості студентів перевіряти нічого.
        QVERIFY(db.saveGroup(1, "КІ-106", 0, err) && db.saveGroup(2, "КН-223", -5, err));
        QCOMPARE(count("SELECT SUM(student_count) FROM groups"), 0);
        QCOMPARE(remarks(), QStringList());
    }
    void T91_teacherWishes() {
        QString err;
        const BusyTimes times = {{1, 2}, {3, 0}};
        QVERIFY2(db.saveTeacherWishes(1, {times, {}}, err), qPrintable(err));
        QCOMPARE(db.getTeacherWishes(1).busy, times);
        QVERIFY(db.getTeacherWishes(1).unwanted.isEmpty());
        QVERIFY(db.getTeacherWishes(2).isEmpty());
        QVERIFY(containsTime(times, 1, 2) && !containsTime(times, 1, 1) && containsTime(times, 3, 5));

        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(db.addScheduleRecord(rec(1, 2, 1, 1, 2), err));
        QVERIFY(ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule()).isEmpty());
        // Окрема пара й цілий день. Потік дає одне зауваження, а не два.
        QVERIFY2(db.addScheduleRecord(rec(2, 1, 2, 1, 2), err), qPrintable(err));
        QVERIFY(db.saveLesson(rec(0, 1, 1, 3, 4), {1, 2}, {}, err));
        const auto found = ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule());
        QCOMPARE(found.size(), 2);
        QVERIFY(found[0].remark && found[1].remark);
        QCOMPARE(found[0].type, QString("Побажання"));
        QCOMPARE(found[1].description, QString("Марцюк О. В. не може вести пари в цей час (потік КІ-106, КН-223)."));

        // Зміна дзвінків побажань не чіпає, а нова пара недоступного дня теж недоступна.
        auto bells = db.getBellSchedule();
        bells.append(BellItem{6, "16:40", "18:00"});
        QVERIFY2(db.updateBellSchedule(bells, err), qPrintable(err));
        QCOMPARE(db.getTeacherWishes(1).busy, times);
        QVERIFY(db.getTeacherWishes(1).unwanted.isEmpty());
        QVERIFY(db.addScheduleRecord(rec(3, 1, 3, 3, 6), err));
        QCOMPARE(db.getScheduleForGroup(3).first().wish, WishLevel::Busy);

        // Невдалий запис лишає попередні побажання.
        QVERIFY(!db.saveTeacherWishes(1, {{{2, 1}, {9, 1}}, {}}, err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(db.getTeacherWishes(1).busy, times);
        QVERIFY(db.getTeacherWishes(1).unwanted.isEmpty());
        QVERIFY(!db.saveTeacherWishes(777, {{{2, 1}}, {}}, err));

        QVERIFY(db.saveTeacherWishes(1, {}, err));
        QVERIFY(db.getTeacherWishes(1).isEmpty());
        QVERIFY(db.saveTeacherWishes(1, {times, {}}, err));
        QVERIFY(db.deleteEntity(Entity::Teacher, 1, err));
        QCOMPARE(count("SELECT COUNT(*) FROM teacher_busy_times"), 0);

        QCOMPARE(count("DROP TABLE teacher_busy_times"), -1);
        db.clearReadError();
        db.getTeacherWishes(1);
        QVERIFY(!db.readError().isEmpty());
    }
    void T92_subgroupIsShown() {
        ScheduleRecord r = rec(1, 1, 1, 1, 1);
        r.subjectName = "Бази даних";
        QCOMPARE(recordTitle(r), QString("Бази даних"));
        QVERIFY(cardTag(r).isEmpty());
        r.subgroup = 2;
        QCOMPARE(recordTitle(r), QString("[2 підгр] Бази даних"));
        QCOMPARE(cardTag(r), QString("2 підгр."));
        r.weekType = 1;
        QCOMPARE(recordTitle(r), QString("[1 тижд, 2 підгр] Бази даних"));
        QCOMPARE(cardTag(r), QString("чис. ") + QChar(0x00B7) + " 2 підгр.");
        QCOMPARE(groupLabel("КІ-%1", 1), QString("КІ-%1 (1 підгр.)"));

        // Дві підгрупи двох тижнів у кожній клітинці на аркуші A4.
        QList<BellItem> bells;
        QList<ScheduleRecord> records;
        for (int pair = 1; pair <= 5; ++pair) {
            bells << BellItem{pair, "08:30", "09:50"};
            for (int day = 1; day <= 5; ++day) {
                for (int i = 0; i < 4; ++i) {
                    ScheduleRecord part = rec(1, i + 1, i + 1, day, pair, i / 2 + 1);
                    part.subgroup = i % 2 + 1;
                    part.subjectName = "Комп'ютерні мережі"; part.teacherName = "Бондаренко О. І."; part.roomNumber = "305";
                    part.groupName = "КІ-106"; part.groupNames = QStringList{"КІ-106"}; part.colorHex = "#2196F3";
                    records << part;
                }
            }
        }
        QVERIFY(ScheduleAnalyzer::findConflicts(records, bells).isEmpty());
        const QString html = ScheduleHtml::page("Розклад групи КІ-106", "Усі тижні", bells, records, ViewMode::Group);
        QCOMPARE(html.count("1 підгр."), 50);
        QVERIFY(html.contains(QString("чис. ") + QChar(0x00B7) + " 1 підгр.") && html.contains("Чис. - 1-й тиждень"));
        QCOMPARE(pdfPages({html}), 1);
    }
    void T93_fiveDayDatabaseAcceptsSaturday() {
        // Таблиці з днем тижня в тому вигляді, у якому їх створювала версія 1.11.0.
        const auto downgrade = [] {
            QSqlQuery q(QSqlDatabase::database());
            for (const char *sql : {
                     "PRAGMA foreign_keys = OFF", "DROP TABLE schedule", "DROP TABLE teacher_busy_times",
                     R"(CREATE TABLE schedule (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            group_id INTEGER NOT NULL, subject_id INTEGER NOT NULL, teacher_id INTEGER NOT NULL, classroom_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 5),
            pair_number INTEGER NOT NULL CHECK(pair_number > 0),
            week_type INTEGER NOT NULL DEFAULT 0 CHECK(week_type BETWEEN 0 AND 4),
            subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
            FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
            FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
            FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE))",
                     R"(CREATE TABLE teacher_busy_times (
            teacher_id INTEGER NOT NULL,
            day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 5),
            pair_number INTEGER NOT NULL CHECK(pair_number >= 0),
            PRIMARY KEY(teacher_id, day_of_week, pair_number),
            FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE))",
                     "CREATE UNIQUE INDEX uq_schedule_cell ON schedule(group_id, day_of_week, pair_number, week_type, subgroup)",
                     "INSERT INTO schedule VALUES (5, 1, 1, 1, 1, 5, 2, 0, 0), (9, 2, 2, 2, 2, 3, 1, 2, 1)",
                     // Запис без групи лишився від старої версії: програма його не показує, але відкритися він не заважає.
                     "INSERT INTO schedule VALUES (11, 777, 2, 2, 2, 4, 1, 0, 0)",
                     "INSERT INTO teacher_busy_times VALUES (1, 1, 0), (2, 5, 3)"})
                if (!q.exec(sql)) return q.lastError().text();
            return QString();
        };
        QCOMPARE(downgrade(), QString());
        QSqlQuery q(QSqlDatabase::database());
        QVERIFY(!q.exec("INSERT INTO schedule VALUES (20, 1, 1, 1, 1, 6, 1, 0, 0)"));
        const QString before = dump();
        QVERIFY(before.contains("schedule|9|9|2|2|2|2|3|1|2|1"));
        q.finish();
        QString err;
        const QString backup = m_dir.filePath("v1110-backup.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));

        // Оновлені таблиці мають ще стовпці закріплення, типу заняття й рівня побажання, для всіх рядків нульові.
        const QString after = QString(before).replace(QRegularExpression("^((schedule|teacher_busy_times)\\|.*)$", QRegularExpression::MultilineOption), "\\1|0")
                                  .replace(QRegularExpression("^(schedule\\|.*)$", QRegularExpression::MultilineOption), "\\1|0");
        const auto check = [&] {
            QCOMPARE(dump(), after);
            QCOMPARE(count("PRAGMA foreign_keys"), 1);
            QCOMPARE(count("SELECT COUNT(*) FROM sqlite_master WHERE type = 'index' AND name LIKE 'idx_schedule_%'"), 4);
            QCOMPARE(count("SELECT COUNT(*) FROM sqlite_master WHERE name = 'uq_schedule_cell'"), 1);
            QCOMPARE(count("SELECT COUNT(*) FROM sqlite_master WHERE name LIKE '%_new'"), 0);
            QCOMPARE(db.studyDays(), 5);
            QVERIFY2(db.addScheduleRecord(rec(1, 1, 1, 6, 1), err), qPrintable(err));
            QCOMPARE(count("SELECT MAX(id) FROM schedule"), 12);
            QCOMPARE(db.studyDays(), 6);
            QVERIFY2(db.saveTeacherWishes(1, {{{6, 0}}, {}}, err), qPrintable(err));
            QVERIFY(!db.addScheduleRecord(rec(1, 1, 1, 7, 1), err));
            QVERIFY(!db.addScheduleRecord(rec(2, 1, 2, 6, 1), err));
            QVERIFY(db.deleteEntity(Entity::Teacher, 1, err));
            QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 2);
        };
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        check();
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        check();
    }
    void T94_saturdayInScheduleAndFiles() {
        QString err;
        QCOMPARE(db.studyDays(), 5);
        QVERIFY(db.saveSaturday(true));
        QCOMPARE(db.studyDays(), 6);
        QVERIFY(db.saveSaturday(false));
        QCOMPARE(db.countLessonsOnDay(6), 0);
        QVERIFY(db.saveLesson(rec(0, 1, 1, 6, 2), {1, 2}, {}, err));
        QCOMPARE(db.countLessonsOnDay(6), 1);
        QCOMPARE(db.studyDays(), 6);

        const auto records = db.getAllScheduleRecords();
        QCOMPARE(lessonSummary(records.first()), QString("Системне програмування, КІ-106, КН-223, субота, 2 пара"));
        const auto bells = db.getBellSchedule();
        const QString html = ScheduleHtml::page("Розклад", "", bells, records, ViewMode::Group, 6);
        QVERIFY(html.contains("<th>Субота</th>") && html.contains("Системне програмування"));
        QVERIFY(!ScheduleHtml::page("Розклад", "", bells, {}, ViewMode::Group).contains("Субота"));

        const auto rows = ScheduleImporter::toRows(records);
        QCOMPARE(rows[1][1], QString("Субота"));
        auto parsed = ScheduleImporter::parse(rows);
        QCOMPARE(parsed.first().record.dayOfWeek, 6);
        ImportOptions options;
        options.replaceGroups = true;
        const auto report = ScheduleImporter::run(parsed, options);
        QCOMPARE(report.imported, 2);
        QCOMPARE(db.countLessonsOnDay(6), 1);
        auto byNumber = ScheduleImporter::parse({{"КІ-106", "6", "1", "", "Бази даних", "Геник М. С.", "204"},
                                                 {"КІ-106", "7", "1", "", "Бази даних", "Геник М. С.", "204"}});
        QVERIFY(byNumber[0].error.isEmpty());
        QVERIFY(byNumber[1].error.contains("день"));

        // Одна зайнята пара з 25 або з 30 можливих.
        const auto room = db.getScheduleForClassroom(1);
        QCOMPARE(ScheduleAnalyzer::computeRoomLoad(room, 5, 0, 1).percent, 4.0);
        QCOMPARE(qRound(ScheduleAnalyzer::computeRoomLoad(room, 5, 0, 1, 6).percent * 100), 333);

        // Шість днів щільного розкладу все одно вміщаються на аркуш.
        QList<ScheduleRecord> full;
        for (int day = 1; day <= 6; ++day) {
            for (int pair = 1; pair <= 5; ++pair) {
                ScheduleRecord r = records.first();
                r.dayOfWeek = day; r.pairNumber = pair;
                r.subjectName = "Об'єктно-орієнтоване програмування";
                full << r;
            }
        }
        QCOMPARE(pdfPages({ScheduleHtml::page("Розклад", "Усі тижні", bells, full, ViewMode::Group, 6)}), 1);
    }
    void T95_everyChangeCanBeUndone() {
        QString err;
        const QString name = QString("О'Ніл \"Рядок\"; DROP -- ?1 :id") + kNewLine + "друга частина";
        const QList<std::function<bool()>> actions = {
            [&] { return db.saveGroup(0, name, 25, err); },
            [&] { return db.saveGroup(1, "КІ-106/1", 12, err); },
            [&] { return db.saveSubject(2, "Основи C#", "#112233", err); },
            [&] { return db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2, 3}, {}, err); },
            [&] { return db.saveLesson(rec(0, 2, 2, 6, 2, 1), {4}, {}, err); },
            [&] { const auto old = db.getScheduleForGroup(1); QList<int> ids;
                  for (const auto &r : db.getLessonRecords(old.first())) ids << r.id;
                  return db.saveLesson(rec(0, 1, 3, 2, 3), {1, 2, 3}, ids, err); },
            [&] { return db.saveTeacherWishes(1, {{{1, 1}, {2, 0}}, {}}, err); },
            [&] { return db.saveTeacherWishes(1, {{{1, 1}, {3, 0}}, {}}, err); },
            [&] { auto bells = db.getBellSchedule(); bells.append(BellItem{6, "16:40", "18:00"}); bells[0].startTime = "08:00";
                  return db.updateBellSchedule(bells, err); },
            [&] { return db.deleteEntity(Entity::Teacher, 1, err); },
            [&] { auto rows = ScheduleImporter::parse({{"КН-223", "Субота", "1", "", "Новий предмет", "Новий Н. Н.", "777", "2"}});
                  ImportOptions options; options.createMissing = true; options.replaceGroups = true;
                  return ScheduleImporter::run(rows, options).imported == 1; },
            [&] { return db.deleteEntity(Entity::Group, 4, err); },
            [&] { return db.deleteEntity(Entity::Classroom, 2, err); }};

        auto &log = db.undoLog();
        QVERIFY(log.undoName().isEmpty() && log.redoName().isEmpty());
        QCOMPARE(log.undo(err), UndoLog::Result::Nothing);
        QStringList states{dump()};
        for (int i = 0; i < actions.size(); ++i) {
            {
                const UndoStep step(QString("дія %1").arg(i));
                QVERIFY2(actions[i](), qPrintable(QString("%1: %2").arg(i).arg(err)));
            }
            states << dump();
            QVERIFY(states[i] != states[i + 1]);
            QCOMPARE(log.undoName(), QString("дія %1").arg(i));
        }
        // Двічі туди й назад: повернення теж записує обернені команди.
        for (int round = 0; round < 2; ++round) {
            for (int i = static_cast<int>(actions.size()) - 1; i >= 0; --i) {
                QVERIFY2(log.undo(err) == UndoLog::Result::Done, qPrintable(err));
                QCOMPARE(dump(), states[i]);
                QCOMPARE(log.redoName(), QString("дія %1").arg(i));
            }
            QVERIFY(log.undoName().isEmpty());
            for (int i = 0; i < actions.size(); ++i) {
                QVERIFY2(log.redo(err) == UndoLog::Result::Done, qPrintable(err));
                QCOMPARE(dump(), states[i + 1]);
            }
            QVERIFY(log.redoName().isEmpty());
        }
        QCOMPARE(count("SELECT COUNT(*) FROM pragma_foreign_key_check"), 0);

        // Після нової дії повертати скасоване вже не можна.
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
        const QString state = dump();
        { const UndoStep step("нова"); QVERIFY(db.saveGroup(0, "Нова", 0, err)); }
        QVERIFY(log.redoName().isEmpty());
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), state);
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), states[states.size() - 4]);
    }
    void T96_undoHistoryIsSafe() {
        QString err;
        auto &log = db.undoLog();
        // Невдала дія не стає кроком, а вкладені кроки скасовуються разом.
        { const UndoStep step("дублікат"); QVERIFY(!db.saveGroup(0, "КІ-106", 0, err)); }
        { const UndoStep step("порожня"); QVERIFY(!db.saveLesson(rec(0, 1, 1, 1, 1), {1, 777}, {}, err)); }
        QVERIFY(log.undoName().isEmpty());
        const QString start = dump();
        {
            const UndoStep outer("разом");
            { const UndoStep inner("перша"); QVERIFY(db.saveGroup(0, "А-1", 0, err)); }
            { const UndoStep inner("друга"); QVERIFY(db.saveGroup(0, "А-2", 0, err)); }
        }
        QCOMPARE(log.undoName(), QString("разом"));
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), start);

        // Пам'ятаємо останні сто дій.
        for (int i = 0; i < 105; ++i) {
            const UndoStep step(QString::number(i));
            QVERIFY(db.saveGroup(1, QString("Назва %1").arg(i), i, err));
        }
        int undone = 0;
        while (log.undo(err) == UndoLog::Result::Done) ++undone;
        QCOMPARE(undone, 100);
        QCOMPARE(db.getGroups().last().name, QString("Назва 4"));

        // Зміна повз журнал робить попередні кроки непридатними.
        { const UndoStep step("до"); QVERIFY(db.saveGroup(1, "До", 0, err)); }
        QVERIFY(db.saveGroup(2, "Без кроку", 0, err));
        QCOMPARE(log.undo(err), UndoLog::Result::Outdated);
        QCOMPARE(log.undo(err), UndoLog::Result::Nothing);
        QCOMPARE(count("SELECT COUNT(*) FROM groups WHERE name IN ('До', 'Без кроку')"), 2);

        // Друга копія програми змінила базу: обернені команди могли б зіпсувати її зміни.
        { const UndoStep step("видалення"); QVERIFY(db.deleteEntity(Entity::Teacher, 1, err)); }
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "other");
            other.setDatabaseName(m_path);
            QVERIFY(other.open());
            QVERIFY(QSqlQuery(other).exec("INSERT INTO groups (name) VALUES ('Чужа')"));
            other.close();
        }
        QSqlDatabase::removeDatabase("other");
        QCOMPARE(log.undo(err), UndoLog::Result::Outdated);
        QVERIFY(log.undoName().isEmpty());
        { const UndoStep step("далі"); QVERIFY(db.saveGroup(0, "Далі", 0, err)); }
        QCOMPARE(log.undo(err), UndoLog::Result::Done);

        // Поки база зайнята, крок не губиться.
        { const UndoStep step("зайнято"); QVERIFY(db.saveGroup(0, "Зайнято", 0, err)); }
        {
            QSqlQuery(QSqlDatabase::database()).exec("PRAGMA busy_timeout = 50");
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "other");
            other.setDatabaseName(m_path);
            QVERIFY(other.open());
            QVERIFY(QSqlQuery(other).exec("BEGIN IMMEDIATE"));
            QCOMPARE(log.undo(err), UndoLog::Result::Failed);
            QVERIFY(QSqlQuery(other).exec("ROLLBACK"));
            other.close();
        }
        QSqlDatabase::removeDatabase("other");
        QCOMPARE(log.undoName(), QString("зайнято"));
        QCOMPARE(log.undo(err), UndoLog::Result::Done);

        // У копії бази журналу немає, а після відновлення історія починається заново.
        { const UndoStep step("перед копією"); QVERIFY(db.saveGroup(0, "Копія", 0, err)); }
        const QString backup = m_dir.filePath("undo-backup.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY(!readAll(backup).contains("undo_log"));
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QVERIFY(log.undoName().isEmpty());
        { const UndoStep step("після"); QVERIFY(db.saveGroup(0, "Після", 0, err)); }
        QCOMPARE(log.undo(err), UndoLog::Result::Done);
    }
    void T97_freeTimeMatchesDatabase() {
        QString err;
        // Потік, пари двох підгруп, чисельник і заняття інших груп із тими самими викладачем та аудиторією.
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err), qPrintable(err));
        ScheduleRecord half = rec(0, 2, 2, 1, 2);
        half.subgroup = 1;
        QVERIFY2(db.saveLesson(half, {1}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(0, 1, 3, 2, 1, 1), {3}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(0, 2, 1, 2, 2, 2), {3}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 3, 1), {3}, {}, err), qPrintable(err));

        const auto all = db.getAllScheduleRecords();
        int free = 0, busy = 0;
        for (const auto &found : all) {
            const auto lesson = db.getLessonRecords(found);
            QList<int> ids, groups;
            for (const auto &r : lesson) { ids << r.id; groups << r.groupId; }
            auto others = all;
            others.removeIf([&ids](const ScheduleRecord &r) { return ids.contains(r.id); });
            for (int day = 1; day <= 6; ++day) {
                for (int pair = 1; pair <= 3; ++pair) {
                    const QString reason = ScheduleAnalyzer::busyReason(lesson, others, day, pair);
                    ScheduleRecord moved = lesson.first();
                    moved.dayOfWeek = day; moved.pairNumber = pair;
                    // Пробуємо записати насправді й повертаємо все назад.
                    bool saved = false;
                    { const UndoStep step("проба"); saved = db.saveLesson(moved, groups, ids, err); }
                    QVERIFY2(saved == reason.isEmpty(), qPrintable(QString("%1/%2: %3 | %4").arg(day).arg(pair).arg(reason, err)));
                    saved ? ++free : ++busy;
                    if (saved) QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
                }
            }
        }
        QVERIFY(free > 20 && busy > 10);
        QCOMPARE(ScheduleAnalyzer::busyReason({all.first(), all[1]}, {rec(2, 3, 3, 4, 4)}, 4, 4), QString("зайнята ") + all[1].groupName);
    }
    void T98_lessonIsDraggedInGrid() {
        QString err;
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1, 1), {1}, {}, err));
        QVERIFY(db.saveLesson(rec(0, 2, 2, 1, 1, 2), {1}, {}, err));
        const auto records = db.getScheduleForGroup(1);

        ScheduleGrid grid;
        grid.setAttribute(Qt::WA_DontShowOnScreen);
        grid.resize(900, 600);
        grid.setBells(db.getBellSchedule(), 6);
        grid.showRecords(records, ViewMode::Group, ScheduleFilter(), false, 0);
        grid.show();
        QCOMPARE(grid.columnCount(), 6);
        QSignalSpy picked(&grid, &ScheduleGrid::lessonPicked);
        QSignalSpy dropped(&grid, &ScheduleGrid::lessonDropped);
        QWidget *view = grid.viewport();
        const auto cell = [&grid](int row, int column) { return grid.visualRect(grid.model()->index(row, column)); };
        const QPoint upper = cell(0, 0).center() - QPoint(0, cell(0, 0).height() / 4);
        const QPoint lower = cell(0, 0).center() + QPoint(0, cell(0, 0).height() / 4);
        const auto drag = [&](const QPoint &from, const QPoint &to) {
            sendMouse(view, QEvent::MouseButtonPress, from);
            sendMouse(view, QEvent::MouseMove, (from + to) / 2);
            sendMouse(view, QEvent::MouseMove, to);
            sendMouse(view, QEvent::MouseButtonRelease, to);
            QCoreApplication::processEvents();
        };

        // Без дозволу таблиця лише показує розклад.
        drag(upper, cell(2, 3).center());
        QVERIFY(picked.isEmpty() && dropped.isEmpty());

        // Береться саме та картка, на яку натиснули.
        grid.setMovable(true);
        drag(upper, cell(2, 3).center());
        QCOMPARE(picked.size(), 1);
        QCOMPARE(dropped.size(), 1);
        QCOMPARE(dropped[0], QVariantList({records[0].id, 4, 3}));
        drag(lower, cell(4, 5).center());
        QCOMPARE(dropped[1], QVariantList({records[1].id, 6, 5}));

        // Клік, порожня клітинка, та сама клітинка, місце поза таблицею та Esc нічого не переносять.
        sendMouse(view, QEvent::MouseButtonPress, upper);
        sendMouse(view, QEvent::MouseMove, upper + QPoint(2, 1));
        sendMouse(view, QEvent::MouseButtonRelease, upper + QPoint(2, 1));
        drag(cell(3, 3).center(), cell(1, 1).center());
        drag(upper, lower);
        drag(upper, QPoint(-40, -40));
        sendMouse(view, QEvent::MouseButtonPress, upper);
        sendMouse(view, QEvent::MouseMove, cell(2, 2).center());
        QTest::keyClick(&grid, Qt::Key_Escape);
        sendMouse(view, QEvent::MouseButtonRelease, cell(2, 2).center());
        QCoreApplication::processEvents();
        QCOMPARE(dropped.size(), 2);
        QCOMPARE(picked.size(), 5);
    }
    void T99_planIsStoredAndUndone() {
        QString err;
        QVERIFY(db.getPlanItems().isEmpty());
        const QString empty = dump();
        {
            const UndoStep step("план");
            QVERIFY2(db.savePlanItem(planItem({2, 1}, 1, 1, 3, 2), err), qPrintable(err));
            QVERIFY2(db.savePlanItem(planItem({1}, 1, 1, 2, 0, 1), err), qPrintable(err));
            QVERIFY2(db.savePlanItem(planItem({3}, 2, 2, 1), err), qPrintable(err));
        }
        auto plan = db.getPlanItems();
        QCOMPARE(plan.size(), 3);
        QCOMPARE(plan[0].groupNames, QStringList({"КІ-106"}));
        QCOMPARE(plan[1].groupNames, QStringList({"КІ-106", "КН-223"}));
        QCOMPARE(plan[1].groupIds, QList<int>({1, 2}));
        QCOMPARE(plan[1].roomNumber, QString("204"));
        QCOMPARE(plan[1].pairsPerTwoWeeks, 3);
        QCOMPARE(plan[2].classroomId, 0);

        // Той самий рядок удруге не додається, а з іншою аудиторією чи підгрупою - це інший рядок.
        QVERIFY(!db.savePlanItem(planItem({1, 2}, 1, 1, 4, 2), err));
        QVERIFY(err.contains("вже є"));
        QVERIFY(!db.savePlanItem(planItem({}, 1, 1, 4), err));
        QVERIFY(!db.savePlanItem(planItem({1, 777}, 1, 1, 4), err));
        QCOMPARE(count("SELECT COUNT(*) FROM plan_items"), 3);
        const QString filled = dump();
        {
            const UndoStep step("зміна");
            PlanItem changed = plan[1];
            changed.groupIds = {2, 3};
            changed.classroomId = 0;
            QVERIFY2(db.savePlanItem(changed, err), qPrintable(err));
        }
        QCOMPARE(db.countPlanItems(Entity::Group, 1), 1);
        QCOMPARE(db.countPlanItems(Entity::Group, 3), 2);
        QCOMPARE(db.countPlanItems(Entity::Teacher, 1), 2);
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), filled);

        // Видалена група зникає з потоку, а рядок лише для неї видаляється; аудиторія стає довільною.
        {
            const UndoStep step("видалення");
            QVERIFY(db.deleteEntity(Entity::Group, 1, err));
            QVERIFY(db.deleteEntity(Entity::Classroom, 2, err));
        }
        plan = db.getPlanItems();
        QCOMPARE(plan.size(), 2);
        QCOMPARE(plan[0].groupNames, QStringList({"КІ-405"}));
        QCOMPARE(plan[1].groupNames, QStringList({"КН-223"}));
        QCOMPARE(plan[1].classroomId, 0);
        QCOMPARE(count("SELECT COUNT(*) FROM plan_items"), 2);
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), filled);
        QVERIFY(db.deletePlanItem(plan[0].id, err));
        QVERIFY(!db.deletePlanItem(plan[0].id, err));
        QVERIFY(db.undoLog().undo(err) == UndoLog::Result::Outdated);
        QCOMPARE(count("SELECT COUNT(*) FROM plan_groups"), 3);
        QVERIFY(empty != filled);
    }
    void T100_planIsComparedWithSchedule() {
        QString err;
        const auto add = [&](ScheduleRecord lesson, const QList<int> &groups) { QVERIFY2(db.saveLesson(lesson, groups, {}, err), qPrintable(err)); };
        // Лекція потоку в 204, лабораторна КІ-106 в 312 і пара підгрупи через тиждень.
        add([this] { auto r = rec(0, 1, 2, 1, 1); return r; }(), {1, 2});
        add(rec(0, 1, 3, 2, 1), {1});
        ScheduleRecord half = rec(0, 1, 1, 3, 1, 1);
        half.subgroup = 1;
        add(half, {1});
        const auto records = db.getAllScheduleRecords();

        QList<PlanItem> plan = {planItem({1}, 1, 1, 4), planItem({1}, 1, 1, 2, 3), planItem({1, 2}, 1, 1, 2), planItem({1}, 1, 1, 2, 0, 1), planItem({2}, 1, 1, 2)};
        for (int i = 0; i < plan.size(); ++i) plan[i].id = i + 1;
        auto coverage = Curriculum::cover(plan, records);
        QCOMPARE(coverage.placed.value(1), 0);  // лабораторну вже зараховано рядкові з аудиторією 312
        QCOMPARE(coverage.placed.value(2), 4);
        QCOMPARE(coverage.placed.value(3), 4);
        QCOMPARE(coverage.placed.value(4), 2);
        QCOMPARE(coverage.placed.value(5), 0);  // лекцію КН-223 уже зараховано потокові
        QCOMPARE(coverage.recordIds.size(), 4);

        // Без рядка потоку та сама лекція зараховується кожній групі окремо, а перенесена в іншу аудиторію пара не губиться.
        plan = {planItem({2}, 1, 1, 2), planItem({1}, 1, 1, 4, 1)};
        plan[0].id = 1; plan[1].id = 2;
        coverage = Curriculum::cover(plan, records);
        QCOMPARE(coverage.placed.value(1), 4);
        QCOMPARE(coverage.placed.value(2), 8);

        const auto taken = Curriculum::fromSchedule({}, records);
        QCOMPARE(taken.size(), 3);
        for (const auto &item : taken) QCOMPARE(item.pairsPerTwoWeeks, item.subgroup > 0 ? 1 : 2);
        for (const auto &item : taken) QVERIFY2(db.savePlanItem(item, err), qPrintable(err));
        QVERIFY(Curriculum::fromSchedule(db.getPlanItems(), records).isEmpty());
        coverage = Curriculum::cover(db.getPlanItems(), records);
        for (const auto &item : db.getPlanItems()) QCOMPARE(coverage.placed.value(item.id), Curriculum::neededPerFourWeeks(item));

        // Коли є пари 3-го тижня, чисельник буває раз на чотири тижні.
        add(rec(0, 2, 2, 4, 1, 3), {3});
        coverage = Curriculum::cover(db.getPlanItems(), db.getAllScheduleRecords());
        int halves = 0;
        for (const auto &item : db.getPlanItems()) halves += item.subgroup > 0 ? coverage.placed.value(item.id) : 0;
        QCOMPARE(halves, 1);
    }
    void T101_planIsExchangedThroughFiles() {
        QString err;
        QVERIFY(db.savePlanItem(planItem({1, 2}, 1, 1, 3, 2), err));
        QVERIFY(db.savePlanItem(planItem({3}, 2, 2, 2, 0, 1), err));
        const auto plan = db.getPlanItems();
        for (const QString &name : {QString("plan.xlsx"), QString("plan.csv")}) {
            const QString path = m_dir.filePath(name);
            QVERIFY2(TableFile::write(path, Curriculum::toRows(plan), err), qPrintable(err));
            QCOMPARE(TableFile::read(path, err), Curriculum::toRows(plan));
        }
        QCOMPARE(Curriculum::toRows(plan)[1], QStringList({"КІ-106, КН-223", "", "Системне програмування", "Марцюк О. В.", "1,5", "204", "", ""}));

        // Наявний рядок змінюється, новий додається разом із тим, чого немає в довідниках; хибні пропускаються.
        const QList<QStringList> rows = {
            Curriculum::header(),
            {"кн-223; КІ-106", "", "Системне програмування", "Марцюк О. В.", "2.5", "204"},
            {"КІ-106,НОВА-1 , НОВА-1", "2", "Новий предмет", "Новий Н. Н.", "0,5", ""},
            {},
            {"КІ-106", "", "Бази даних", "", "1", ""},
            {"КІ-106", "", "Бази даних", "Геник М. С.", "0,7", ""},
            {"КІ-106", "1-3", "Бази даних", "Геник М. С.", "1", ""},
            {"нова-1", "Уся група", "новий ПРЕДМЕТ", "Новий Н. Н.", "30", "777"}};
        const auto parsed = Curriculum::parse(rows);
        QCOMPARE(parsed.size(), 6);
        QCOMPARE(Curriculum::missingNames(parsed), QStringList({"група «НОВА-1»", "предмет «Новий предмет»", "викладач «Новий Н. Н.»", "аудиторія «777»"}));
        const QString before = dump();
        {
            const UndoStep step("імпорт плану");
            const auto report = Curriculum::import(parsed);
            QCOMPARE(report.failure, QString());
            QCOMPARE(report.saved, 3);
            QCOMPARE(report.errors.size(), 3);
            QVERIFY(report.errors[0].startsWith("Рядок 5:"));
        }
        const auto changed = db.getPlanItems();
        QCOMPARE(changed.size(), 4);
        QCOMPARE(count("SELECT pairs_per_two_weeks FROM plan_items WHERE id = 1"), 5);
        QCOMPARE(count("SELECT COUNT(*) FROM groups"), 4);
        QCOMPARE(count("SELECT COUNT(*) FROM subjects"), 4);
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), before);

        // Назва групи з комою не ділиться, а файл із нею читається назад.
        QVERIFY(db.saveGroup(0, "КІ-1, денна", 0, err));
        const int comma = count("SELECT MAX(id) FROM groups");
        QVERIFY(db.savePlanItem(planItem({1, comma}, 3, 2, 2), err));
        QVERIFY(db.savePlanItem(planItem({comma}, 3, 2, 2), err));
        const auto again = Curriculum::parse(Curriculum::toRows(db.getPlanItems()));
        QVERIFY(Curriculum::missingNames(again).isEmpty());
        QCOMPARE(Curriculum::import(again).saved, 4);
        QCOMPARE(db.getPlanItems().size(), 4);
        QCOMPARE(count("SELECT COUNT(*) FROM groups"), 4);
    }
    void T102_generatedScheduleHasNoConflicts() {
        QString err;
        QVERIFY(db.saveGroup(1, "КІ-106", 24, err) && db.saveGroup(2, "КН-223", 14, err) && db.saveGroup(3, "КІ-405", 20, err));
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", "", err));
        // Викладач 2 просить вільний понеділок і перші пари вівторка.
        QVERIFY(db.saveTeacherWishes(2, {{{1, 0}, {2, 1}}, {}}, err));
        QVERIFY(db.saveLesson(rec(0, 1, 1, 2, 2), {1}, {}, err));  // пара поза планом лишається на місці
        const QList<PlanItem> plan = {
            planItem({1, 2}, 1, 1, 4), planItem({1}, 1, 1, 2, 3, 1), planItem({1}, 1, 1, 2, 3, 2), planItem({3}, 1, 1, 3),
            planItem({1}, 2, 2, 4), planItem({2}, 2, 2, 5), planItem({3}, 2, 2, 4), planItem({1, 2, 3}, 3, 3, 2),
            planItem({1}, 3, 3, 1, 0, 1), planItem({1}, 3, 3, 1, 0, 2), planItem({2}, 3, 3, 4), planItem({3}, 3, 3, 4)};
        for (const auto &item : plan) QVERIFY2(db.savePlanItem(item, err), qPrintable(err));

        // На потік із 58 студентів місць немає ніде, і саме про це каже результат.
        GeneratorInput input = generatorInput();
        GeneratorResult result = ScheduleGenerator(input).run();
        QCOMPARE(result.unplaced.size(), 1);
        QVERIFY2(result.unplaced[0].reason.contains("58"), qPrintable(result.unplaced[0].reason));
        QVERIFY(db.saveClassroom(0, "Актова зала", 120, err));

        input = generatorInput();
        for (quint32 seed = 1; seed <= 5; ++seed) {
            input.seed = seed;
            result = ScheduleGenerator(input).run();
            QVERIFY2(result.unplaced.isEmpty(), qPrintable(QString("%1: %2").arg(seed).arg(result.unplaced.value(0).reason)));
            QCOMPARE(scheduleProblem(input, result), QString());
            const auto coverage = Curriculum::cover(input.plan, result.kept + result.lessons);
            for (const auto &item : input.plan) QCOMPARE(coverage.placed.value(item.id), Curriculum::neededPerFourWeeks(item));
        }

        // Записуємо й переконуємося, що база приймає всі пари, друге складання нічого не додає, а скасування все прибирає.
        const QString before = dump();
        {
            const UndoStep step("складання розкладу");
            QVERIFY2(db.replaceRecords(result.removedIds, result.lessons, err), qPrintable(err));
        }
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), static_cast<int>(result.lessons.size()) + 1);
        const GeneratorResult second = ScheduleGenerator(generatorInput()).run();
        QVERIFY(second.lessons.isEmpty() && second.unplaced.isEmpty() && second.removedIds.isEmpty());

        // Перескладання замінює пари плану й не чіпає решти.
        input = generatorInput();
        input.rebuild = true;
        input.seed = 77;
        const GeneratorResult rebuilt = ScheduleGenerator(input).run();
        QCOMPARE(rebuilt.kept.size(), 1);
        QCOMPARE(rebuilt.removedIds.size(), result.lessons.size());
        QVERIFY(rebuilt.unplaced.isEmpty());
        QCOMPARE(scheduleProblem(input, rebuilt), QString());
        QVERIFY2(db.replaceRecords(rebuilt.removedIds, rebuilt.lessons, err), qPrintable(err));
        QVERIFY(ScheduleGenerator(generatorInput()).run().lessons.isEmpty());
        QVERIFY(before != dump());
    }
    void T103_generatorExplainsWhatDoesNotFit() {
        QString err;
        const auto reasonOf = [&](GeneratorInput input) {
            const auto result = ScheduleGenerator(input).run();
            if (!scheduleProblem(input, result).isEmpty()) return scheduleProblem(input, result);
            return result.unplaced.isEmpty() ? QString() : QString("%1 | %2").arg(result.unplaced[0].pairsPerWeek).arg(result.unplaced[0].reason);
        };
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 44), err));  // 22 пари на тиждень, а можна 20
        GeneratorInput input = generatorInput();
        QCOMPARE(reasonOf(input), QString("2 | у вільні дні групи вже досягнуто найбільшої кількості пар на день (4)"));
        input.maxPairsPerDay = 5;
        QCOMPARE(reasonOf(input), QString());
        input.days = 6;
        input.maxPairsPerDay = 4;
        QCOMPARE(reasonOf(input), QString());

        input = generatorInput();
        BusyTimes all;
        for (int day = 1; day <= 5; ++day) all.insert({day, 0});
        input.wishes[1] = {all, {}};
        QCOMPARE(reasonOf(input), QString("22 | за побажаннями викладач не може вести пари в жоден час"));
        input.maxPairsPerDay = 5;
        input.wishes[1] = {{}, all};
        QCOMPARE(reasonOf(input), QString());

        // Один викладач на дві групи: 26 пар на 25 місць.
        QVERIFY(db.deletePlanItem(1, err));
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 26), err) && db.savePlanItem(planItem({2}, 1, 1, 26), err));
        QCOMPARE(reasonOf(generatorInput()), QString("1 | у викладача не лишилося вільного часу"));

        // Одна аудиторія на двох викладачів.
        QVERIFY(db.deletePlanItem(2, err) && db.deletePlanItem(3, err));
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 26, 1), err) && db.savePlanItem(planItem({2}, 2, 2, 26, 1), err));
        QCOMPARE(reasonOf(generatorInput()), QString("1 | у спільний вільний час немає вільної аудиторії"));

        // Непосильний план: пара потоку важливіша за пару однієї групи.
        QVERIFY(db.deletePlanItem(4, err) && db.deletePlanItem(5, err));
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 44), err) && db.savePlanItem(planItem({1, 2, 3}, 1, 1, 6), err));
        for (quint32 seed = 1; seed <= 5; ++seed) {
            input = generatorInput();
            input.seed = seed;
            const auto result = ScheduleGenerator(input).run();
            QCOMPARE(scheduleProblem(input, result), QString());
            QCOMPARE(result.unplaced.size(), 1);
            QCOMPARE(result.unplaced[0].planId, input.plan[input.plan[0].groupIds.size() == 1 ? 0 : 1].id);
            QCOMPARE(result.unplaced[0].pairsPerWeek, 5.0);
        }

        input = generatorInput();
        input.pairs.clear();
        QVERIFY(reasonOf(input).endsWith("розклад дзвінків порожній"));
        input = generatorInput();
        input.plan.clear();
        QCOMPARE(reasonOf(input), QString());
    }
    void T104_generatorSolvesTightPlan() {
        // Сітка заповнена без жодної вільної пари: три групи, три викладачі, три аудиторії по 25 пар.
        // Кожна пара має певну аудиторію, тож поставити все можна, лише витісняючи вже поставлене.
        GeneratorInput input;
        input.maxPairsPerDay = 5;
        for (int pair = 1; pair <= 5; ++pair) input.pairs << pair;
        for (int i = 1; i <= 3; ++i) {
            input.groups << GroupItem{i, QString("Г%1").arg(i), 20, 0};
            input.rooms << ClassroomItem{i, QString::number(i), 30};
        }
        // Викладач t веде в групи g стільки пар, щоб суми за рядками й стовпцями дорівнювали 25.
        const int pairs[3][3] = {{10, 8, 7}, {9, 7, 9}, {6, 10, 9}};
        for (int group = 0; group < 3; ++group) {
            for (int teacher = 0; teacher < 3; ++teacher) {
                PlanItem item = planItem({group + 1}, 1, teacher + 1, pairs[group][teacher] * 2, teacher + 1);
                item.id = static_cast<int>(input.plan.size()) + 1;
                item.groupNames = QStringList{input.groups[group].name};
                input.plan << item;
            }
        }
        for (quint32 seed = 1; seed <= 3; ++seed) {
            input.seed = seed;
            const auto result = ScheduleGenerator(input).run();
            QCOMPARE(result.placedPairs, 75.0);
            QCOMPARE(scheduleProblem(input, result), QString());
        }
    }
    void T105_generatorIsRepeatableAndStops() {
        QString err;
        for (int group = 1; group <= 3; ++group) {
            for (int subject = 1; subject <= 3; ++subject)
                QVERIFY2(db.savePlanItem(planItem({group}, subject, 1 + (group + subject) % 2, 4 + subject % 2), err), qPrintable(err));
        }
        GeneratorInput input = generatorInput();
        const auto text = [](const GeneratorResult &result) {
            QStringList lines;
            for (const auto &row : ScheduleImporter::toRows(result.lessons)) lines << row.join('|');
            return lines.join(kNewLine);
        };
        const QString first = text(ScheduleGenerator(input).run());
        QCOMPARE(text(ScheduleGenerator(input).run()), first);
        input.seed = 2;
        QVERIFY(text(ScheduleGenerator(input).run()) != first);

        // Перестановки прибирають вікна: у вільному розкладі їх бути не повинно.
        const auto result = ScheduleGenerator(input).run();
        for (const auto &group : input.groups) {
            QList<ScheduleRecord> own;
            for (const auto &r : result.lessons) {
                if (r.groupId == group.id) own << r;
            }
            for (int week = 1; week <= 2; ++week) QCOMPARE(ScheduleAnalyzer::findGroupWindows(own, week).size(), 0);
        }

        // Зупинений до початку генератор нічого не псує, а зупинений посередині повертає те, що встиг.
        ScheduleGenerator stopped(input);
        stopped.stop();
        QCOMPARE(scheduleProblem(input, stopped.run()), QString());
        QCOMPARE(stopped.progress(), 100);
        ScheduleGenerator generator(input);
        GeneratorResult partial;
        std::unique_ptr<QThread> thread(QThread::create([&] { partial = generator.run(); }));
        thread->start();
        QTRY_VERIFY(generator.progress() > 40);
        generator.stop();
        QVERIFY(thread->wait(5000));
        QCOMPARE(scheduleProblem(input, partial), QString());
        QVERIFY(partial.unplaced.isEmpty());
    }
    void T106_generatorHandlesWholeFaculty() {
        // 20 груп, 30 викладачів, 25 аудиторій: лекції потоків, лабораторні підгруп і пари через тиждень.
        GeneratorInput input;
        for (int pair = 1; pair <= 5; ++pair) input.pairs << pair;
        for (int i = 1; i <= 20; ++i) input.groups << GroupItem{i, QString("Група %1").arg(i), 18 + i % 10, 0};
        for (int i = 1; i <= 25; ++i) input.rooms << ClassroomItem{i, QString::number(100 + i), i <= 5 ? 120 : i <= 10 ? 15 : 30};
        for (int i = 1; i <= 30; ++i) input.wishes.insert(i, TeacherWishes{{{1 + i % 5, 0}}, {}});
        const auto add = [&input](const QList<int> &groups, int subject, int pairs, int subgroup) {
            PlanItem item = planItem(groups, subject, 1 + (subject * 7 + groups.first()) % 30, pairs, 0, subgroup);
            item.id = static_cast<int>(input.plan.size()) + 1;
            for (int id : groups) item.groupNames << QString("Група %1").arg(id);
            input.plan << item;
        };
        for (int stream = 0; stream < 5; ++stream) {
            QList<int> groups;
            for (int i = 1; i <= 4; ++i) groups << stream * 4 + i;
            for (int subject = 1; subject <= 4; ++subject) add(groups, stream * 10 + subject, subject % 2 + 1, 0);
            for (int group : groups) {
                for (int subject = 1; subject <= 4; ++subject) add({group}, stream * 10 + subject, 4, 0);
                for (int part = 1; part <= 2; ++part) add({group}, stream * 10 + 5, 3, part);
            }
        }
        QElapsedTimer timer;
        timer.start();
        const auto result = ScheduleGenerator(input).run();
        qInfo("%lld мс, пар на тиждень: %g, не поставлено рядків: %d", timer.elapsed(), result.placedPairs, static_cast<int>(result.unplaced.size()));
        QCOMPARE(scheduleProblem(input, result), QString());
        QVERIFY2(result.unplaced.isEmpty(), qPrintable(result.unplaced.value(0).reason));
        QVERIFY(timer.elapsed() < 30000);
    }
    void T107_saturdayPeriodIsStoredInDatabase() {
        const SaturdayPeriod autumn{QDate(2026, 9, 14), QDate(2026, 11, 28)};
        QCOMPARE(autumn.saturdays().size(), 11);
        QCOMPARE(autumn.saturdays().first(), QDate(2026, 9, 19));
        QCOMPARE(autumn.saturdays().last(), QDate(2026, 11, 28));
        QCOMPARE(autumn.text(), QString("14.09 - 28.11"));
        QCOMPARE((SaturdayPeriod{QDate(2026, 12, 5), QDate(2027, 1, 16)}).text(), QString("05.12.2026 - 16.01.2027"));
        QCOMPARE((SaturdayPeriod{QDate(2026, 9, 12), QDate(2026, 9, 12)}).saturdays().size(), 1);
        QCOMPARE((SaturdayPeriod{QDate(2026, 9, 13), QDate(2026, 9, 19)}).saturdays().size(), 1);
        QVERIFY((SaturdayPeriod{QDate(2026, 9, 13), QDate(2026, 9, 18)}).saturdays().isEmpty());

        // База версії 1.12.0: субота ввімкнена, періоду немає.
        QVERIFY(db.saveSetting("saturday", "1"));
        QVERIFY(!db.saturdayPeriod().isLimited());
        QVERIFY(db.saturdayPeriod().text().isEmpty());

        QString err;
        QVERIFY(db.saveSaturday(true, autumn));
        QCOMPARE(db.studyDays(), 6);
        const QString backup = m_dir.filePath("saturday-backup.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY(db.saveSaturday(true));
        QVERIFY(!db.saturdayPeriod().isLimited());
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QCOMPARE(db.saturdayPeriod().from, autumn.from);
        QCOMPARE(db.saturdayPeriod().to, autumn.to);

        QVERIFY(db.saveSaturday(false, autumn));
        QCOMPARE(db.studyDays(), 5);
        QVERIFY(!db.saturdayPeriod().isLimited());

        db.clearReadError();  // помилка могла лишитися від попереднього тесту
        for (const char *broken : {"", "/", "2026-09-14", "2026-09-14/", "2026-11-28/2026-09-14", "2026-09-14/2026-09-18", "2026-02-30/2026-11-28"}) {
            QVERIFY(db.saveSetting("saturdayPeriod", broken));
            QVERIFY2(!db.saturdayPeriod().isLimited(), broken);
        }
        QVERIFY(db.readError().isEmpty());
    }
    void T108_saturdayPeriodInSchedule() {
        const SaturdayPeriod autumn{QDate(2025, 9, 15), QDate(2025, 11, 29)};
        const auto column = [&](const QDate &date, int days = 6) { return ScheduleGrid::todayColumn(date, days, autumn); };
        QCOMPARE(column(QDate(2025, 9, 13)), -1);
        QCOMPARE(column(QDate(2025, 9, 20)), 5);
        QCOMPARE(column(QDate(2025, 11, 29)), 5);
        QCOMPARE(column(QDate(2025, 12, 6)), -1);
        QCOMPARE(column(QDate(2025, 9, 20), 5), -1);
        QCOMPARE(column(QDate(2025, 9, 21)), -1);
        QCOMPARE(column(QDate(2025, 12, 5)), 4);
        QCOMPARE(ScheduleGrid::todayColumn(QDate(2025, 12, 6), 6, {}), 5);

        const auto bells = db.getBellSchedule();
        ScheduleGrid grid;
        grid.setBells(bells, 6, autumn);
        QCOMPARE(grid.horizontalHeaderItem(5)->text(), QString("Субота") + kNewLine + "15.09 - 29.11");
        QVERIFY(!grid.horizontalHeaderItem(4)->text().contains("15.09"));
        grid.setBells(bells, 5, autumn);
        QVERIFY(!grid.horizontalHeaderItem(4)->text().contains("15.09"));

        // Пара в суботу лишається в розкладі незалежно від дат, а файл для імпорту дат не містить.
        QString err;
        QVERIFY(db.saveSaturday(true, autumn));
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 6, 2), {1}, {}, err), qPrintable(err));
        QCOMPARE(db.studyDays(), 6);
        const auto records = db.getAllScheduleRecords();
        QCOMPARE(ScheduleImporter::toRows(records)[1][1], QString("Субота"));
        const QString html = ScheduleHtml::page("Розклад", "", bells, records, ViewMode::Group, 6, autumn);
        QVERIFY(html.contains("<th>Субота (15.09 - 29.11)</th>") && html.contains("Системне програмування"));
        QVERIFY(!ScheduleHtml::page("Розклад", "", bells, records, ViewMode::Group, 5, autumn).contains("Субота"));

        QList<ScheduleRecord> full;
        for (int day = 1; day <= 6; ++day) {
            for (int pair = 1; pair <= 5; ++pair) {
                ScheduleRecord r = records.first();
                r.dayOfWeek = day; r.pairNumber = pair;
                r.subjectName = "Об'єктно-орієнтоване програмування";
                full << r;
            }
        }
        const SaturdayPeriod winter{QDate(2026, 12, 5), QDate(2027, 1, 16)};
        QCOMPARE(pdfPages({ScheduleHtml::page("Розклад", "Усі тижні", bells, full, ViewMode::Group, 6, winter)}), 1);
    }
    void T109_groupSubjectsAreStoredAndUndone() {
        QString err;
        QVERIFY(db.getGroupSubjects().isEmpty());
        const QString empty = dump();
        {
            const UndoStep step("предмети");
            QVERIFY2(db.saveGroupSubjects({{1, {1, 2}}, {2, {3}}}, err), qPrintable(err));
        }
        const GroupSubjects saved = {{1, {1, 2}}, {2, {3}}};
        QCOMPARE(db.getGroupSubjects(), saved);
        const QString filled = dump();
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), empty);
        QCOMPARE(db.undoLog().redo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), filled);

        // Змінюються списки лише названих груп; невідомий предмет не дає зберегти нічого.
        QVERIFY(db.saveGroupSubjects({{1, {2, 3}}}, err));
        QCOMPARE(db.getGroupSubjects(), (GroupSubjects{{1, {2, 3}}, {2, {3}}}));
        QVERIFY(!db.saveGroupSubjects({{1, {1}}, {2, {777}}}, err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(db.getGroupSubjects(), (GroupSubjects{{1, {2, 3}}, {2, {3}}}));
        QVERIFY(db.saveGroupSubjects({{2, {}}}, err));
        QCOMPARE(db.getGroupSubjects(), (GroupSubjects{{1, {2, 3}}}));

        // Разом із групою чи предметом зникають і позначки, а скасування їх повертає.
        const QString before = dump();
        {
            const UndoStep step("видалення");
            QVERIFY(db.deleteEntity(Entity::Subject, 3, err));
        }
        QCOMPARE(db.getGroupSubjects(), (GroupSubjects{{1, {2}}}));
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), before);
        QVERIFY(db.deleteEntity(Entity::Group, 1, err));
        QVERIFY(db.getGroupSubjects().isEmpty());

        // Копія бази версії 1.13.0, де цієї таблиці ще немає.
        const QString backup = m_dir.filePath("subjects-backup.db");
        QCOMPARE(count("SELECT COUNT(*) FROM groups"), 2);
        QSqlQuery query(QSqlDatabase::database());
        QVERIFY(query.exec("DROP TABLE group_subjects"));
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QVERIFY(db.saveGroupSubjects({{2, {1}}}, err));
        QCOMPARE(db.getGroupSubjects(), (GroupSubjects{{2, {1}}}));
        QCOMPARE(count("SELECT COUNT(*) FROM groups"), 2);
    }
    void T110_groupSubjectsAndPlan() {
        const GroupSubjects marked = {{1, {1, 2}}, {2, {2, 3}}};
        const QList<PlanItem> plan = {planItem({1, 3}, 1, 1, 2), planItem({2}, 2, 1, 2), planItem({2}, 3, 1, 2)};

        const GroupSubjects all = Curriculum::subjectsWithPlan(marked, plan);
        QCOMPARE(all, (GroupSubjects{{1, {1, 2}}, {2, {2, 3}}, {3, {1}}}));
        QCOMPARE(Curriculum::commonSubjects(all, {1}), QSet<int>({1, 2}));
        QCOMPARE(Curriculum::commonSubjects(all, {1, 2}), QSet<int>({2}));
        QCOMPARE(Curriculum::commonSubjects(all, {1, 777}), QSet<int>({1, 2}));  // для другої групи нічого не вказано
        QVERIFY(Curriculum::commonSubjects(all, {2, 3}).isEmpty());
        QVERIFY(Curriculum::commonSubjects(all, {}).isEmpty());

        QCOMPARE(Curriculum::missingInPlan(marked, plan), (GroupSubjects{{1, {2}}}));
        QCOMPARE(Curriculum::missingInPlan(marked, {}), marked);
        QVERIFY(Curriculum::missingInPlan({}, plan).isEmpty());
    }
    void T111_groupSubjectsComeFirst() {
        const QList<SubjectItem> subjects = {{1, "Алгебра", ""}, {2, "Бази даних", ""}, {3, "Фізика", ""}};
        const auto names = [](const QComboBox &combo) {
            QStringList list;
            for (int i = 0; i < combo.count(); ++i) list << (combo.itemData(i).isValid() ? combo.itemText(i) : QString("-"));
            return list.join(",");
        };
        SubjectCombo combo;
        combo.setSubjects(subjects, {{1, {3}}, {2, {2, 3}}, {4, {1, 2, 3}}});
        QCOMPARE(names(combo), QString("Алгебра,Бази даних,Фізика"));
        combo.setGroups({1});
        QCOMPARE(names(combo), QString("Фізика,-,Алгебра,Бази даних"));
        QCOMPARE(combo.currentData().toInt(), 3);
        combo.setGroups({2});
        QCOMPARE(names(combo), QString("Бази даних,Фізика,-,Алгебра"));
        QCOMPARE(combo.currentData().toInt(), 2);
        combo.setGroups({4});  // усі предмети належать групі, тому ділити нічого
        QCOMPARE(names(combo), QString("Алгебра,Бази даних,Фізика"));

        // Вибраний предмет лишається, навіть якщо він не з переліку групи.
        combo.choose(1);
        combo.setGroups({1, 2});
        QCOMPARE(names(combo), QString("Фізика,-,Алгебра,Бази даних"));
        QCOMPARE(combo.currentData().toInt(), 1);
        combo.setGroups({777});
        QCOMPARE(names(combo), QString("Алгебра,Бази даних,Фізика"));
        QCOMPARE(combo.currentData().toInt(), 1);
        combo.choose(777);
        QCOMPARE(combo.currentData().toInt(), 1);
    }
    void T112_schemaScriptMatchesProgram() {
        // Описи таблиць та індексів без пробілів: оформлення у скрипті й у програмі різне.
        const auto schema = [](const QSqlDatabase &base) {
            QMap<QString, QString> objects;
            QSqlQuery q("SELECT name, sql FROM sqlite_master WHERE sql IS NOT NULL AND name NOT LIKE 'sqlite_%';", base);
            while (q.next()) objects.insert(q.value(0).toString(), q.value(1).toString().remove(QRegularExpression("\\s+")));
            return objects;
        };

        QFile file(SCHEMA_SQL);
        QVERIFY2(file.open(QIODevice::ReadOnly), SCHEMA_SQL);
        const QString script = QString::fromUtf8(file.readAll()).remove(QRegularExpression("--[^\n]*"));
        const QString connection = "schema_script";
        QMap<QString, QString> expected, actual = schema(QSqlDatabase::database());
        {
            QSqlDatabase base = QSqlDatabase::addDatabase("QSQLITE", connection);
            base.setDatabaseName(":memory:");
            QVERIFY(base.open());
            QSqlQuery q(base);
            // Удруге скрипт нічого не змінює і не дає помилок.
            for (const QString &statement : script.split(';') + script.split(';')) {
                if (!statement.trimmed().isEmpty()) QVERIFY2(q.exec(statement), qPrintable(q.lastError().text() + statement));
            }
            expected = schema(base);
            QVERIFY(q.exec("SELECT (SELECT COUNT(*) FROM groups), (SELECT COUNT(*) FROM bells)") && q.next());
            QCOMPARE(q.value(0).toInt(), 1);
            QCOMPARE(q.value(1).toInt(), 5);
        }
        QSqlDatabase::removeDatabase(connection);

        QVERIFY(expected.contains("group_subjects"));
        QCOMPARE(actual.keys(), expected.keys());
        for (auto it = expected.cbegin(); it != expected.cend(); ++it) QCOMPARE(actual.value(it.key()), it.value());
    }
    void T113_cycleChangeIsExplained() {
        QCOMPARE(ScheduleAnalyzer::weekFrequency(0, 4), QString("щотижня"));
        QCOMPARE(ScheduleAnalyzer::weekFrequency(1, 2), QString("через тиждень"));
        QCOMPARE(ScheduleAnalyzer::weekFrequency(2, 4), QString("раз на чотири тижні"));
        QCOMPARE(ScheduleAnalyzer::weekFrequency(3, 4), QString("раз на чотири тижні"));

        // Потік із двох груп на чисельнику, пара знаменника й щотижнева: зміниться частота двох пар.
        QString err;
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1, 1), {1, 2}, {}, err));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 2), err));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 2, 1), err));
        const auto twoWeeks = db.getAllScheduleRecords();
        QVERIFY(db.addScheduleRecord(rec(3, 2, 2, 3, 1, 3), err));
        const auto fourWeeks = db.getAllScheduleRecords();

        const QString longer = ScheduleAnalyzer::cycleChange(twoWeeks, fourWeeks);
        QVERIFY2(longer.contains("чотиритижневим") && longer.contains("(їх 2)"), qPrintable(longer));
        const QString shorter = ScheduleAnalyzer::cycleChange(fourWeeks, twoWeeks);
        QVERIFY2(shorter.contains("двотижневим") && shorter.contains("(їх 2)"), qPrintable(shorter));

        // Попереджати немає про що, коли цикл той самий або пар чисельника й знаменника ще немає.
        QVERIFY(ScheduleAnalyzer::cycleChange(fourWeeks, fourWeeks + QList<ScheduleRecord>{rec(1, 1, 1, 5, 1, 4)}).isEmpty());
        QVERIFY(ScheduleAnalyzer::cycleChange({}, twoWeeks).isEmpty());
        QVERIFY(ScheduleAnalyzer::cycleChange({}, {rec(1, 1, 1, 1, 1, 3), rec(1, 1, 1, 1, 1, 1)}).isEmpty());
    }
    void T114_pinSurvivesChanges() {
        QString err;
        const auto pins = [this] { return count("SELECT COUNT(*) FROM schedule WHERE pinned = 1"); };
        ScheduleRecord lesson = rec(0, 1, 1, 1, 1);
        QVERIFY(db.saveLesson(lesson, {1, 2}, {}, err));
        QVERIFY(db.addScheduleRecord(rec(1, 2, 2, 2, 2), err));
        QCOMPARE(pins(), 0);
        const QString before = dump();
        {
            const UndoStep step("закріплення");
            QVERIFY2(db.setLessonPinned(lesson, true, err), qPrintable(err));
        }
        // Позначка спільна для потоку й не зачіпає інших пар.
        QCOMPARE(pins(), 2);
        for (const auto &r : db.getAllScheduleRecords()) QCOMPARE(r.pinned, r.teacherId == 1);
        const QString pinned = dump();
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), before);
        QCOMPARE(db.undoLog().redo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), pinned);

        // Група, що приєдналася до потоку, теж закріплена, а перенесена пара закріплює потік, до якого потрапила.
        QVERIFY(db.addScheduleRecord(rec(3, 1, 1, 1, 1), err));
        QCOMPARE(pins(), 3);
        auto moved = db.getLessonRecords(lesson);
        QList<int> ids;
        for (auto &r : moved) {
            ids << r.id;
            r.dayOfWeek = 4;
        }
        QVERIFY2(db.saveLesson(moved.first(), {1, 2, 3}, ids, err), qPrintable(err));
        QCOMPARE(pins(), 3);
        QVERIFY(db.deleteScheduleRecords({db.getScheduleForGroup(3).first().id}));
        ScheduleRecord other = rec(3, 1, 1, 5, 1);
        QVERIFY(db.addScheduleRecord(other, err));
        QCOMPARE(pins(), 2);
        moved = db.getScheduleForGroup(1);
        moved.removeIf([](const ScheduleRecord &r) { return !r.pinned; });
        moved.first().dayOfWeek = 5;
        QVERIFY2(db.replaceRecords({moved.first().id}, moved, err), qPrintable(err));
        QCOMPARE(db.getScheduleForGroup(3).first().pinned, true);
        ScheduleRecord found;
        QVERIFY(db.getScheduleRecord(db.getScheduleForGroup(3).first().id, found) && found.pinned);
        QVERIFY(db.setLessonPinned(found, false, err));
        QCOMPARE(pins(), 1);
    }
    void T115_pinInFiles() {
        QString err;
        ScheduleRecord lesson = rec(1, 1, 1, 1, 1);
        lesson.pinned = true;
        QVERIFY(db.addScheduleRecord(lesson, err));
        QVERIFY(db.addScheduleRecord(rec(1, 2, 2, 2, 2), err));
        auto file = ScheduleImporter::toRows(db.getAllScheduleRecords());
        QCOMPARE(file[1][8], QString("так"));
        QCOMPARE(file[2][8], QString());

        // Файл повертає позначку разом із парою.
        auto rows = ScheduleImporter::parse(file);
        ImportOptions options;
        options.replaceGroups = true;
        QCOMPARE(ScheduleImporter::run(rows, options).imported, 2);
        const auto again = db.getAllScheduleRecords();
        QVERIFY(again[0].pinned && !again[1].pinned);

        file[2][8] = "може";
        QVERIFY(ScheduleImporter::parse(file)[1].error.contains("може"));
        file[2][8] = "Ні";
        QVERIFY(ScheduleImporter::parse(file)[1].error.isEmpty() && !ScheduleImporter::parse(file)[1].record.pinned);
        // У файлі без цього стовпця на його місці можуть стояти власні нотатки.
        file[0][8] = "Примітка";
        file[2][8] = "перевірити";
        for (const auto &row : ScheduleImporter::parse(file)) QVERIFY(row.error.isEmpty() && !row.record.pinned);
        for (const auto &row : ScheduleImporter::parse(file.mid(1))) QVERIFY(row.error.isEmpty() && !row.record.pinned);

        // База версії 1.14.0, де стовпця ще немає: пари лишаються, закріплених немає.
        const QString backup = m_dir.filePath("pins-backup.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        {
            QSqlDatabase old = QSqlDatabase::addDatabase("QSQLITE", "old_pins");
            old.setDatabaseName(backup);
            QVERIFY(old.open());
            QSqlQuery query(old);
            QVERIFY2(query.exec("ALTER TABLE schedule DROP COLUMN pinned"), qPrintable(query.lastError().text()));
        }
        QSqlDatabase::removeDatabase("old_pins");
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        const auto old = db.getAllScheduleRecords();
        QCOMPARE(old.size(), 2);
        QVERIFY(!old[0].pinned && !old[1].pinned);
        QVERIFY2(db.setLessonPinned(old[0], true, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule WHERE pinned = 1"), 1);
        QCOMPARE(count("UPDATE schedule SET pinned = 2"), -1);
    }
    void T116_rebuildKeepsPinnedLessons() {
        QString err;
        // План: лекція потоку двічі на тиждень, практика групи раз на тиждень і лабораторні через тиждень.
        QVERIFY(db.savePlanItem(planItem({1, 2}, 1, 1, 4), err));
        QVERIFY(db.savePlanItem(planItem({1}, 2, 2, 2), err));
        QVERIFY(db.savePlanItem(planItem({2}, 3, 2, 1), err));
        const auto first = ScheduleGenerator(generatorInput()).run();
        QVERIFY(first.unplaced.isEmpty());
        QVERIFY2(db.replaceRecords({}, first.lessons, err), qPrintable(err));

        // Закріплюємо одну з двох лекцій у незручний час, куди генератор її сам не поставив би.
        auto lecture = db.getScheduleForTeacher(1);
        const ScheduleRecord source = lecture.first();
        ScheduleRecord late = source;
        late.dayOfWeek = 5;
        late.pairNumber = 5;
        late.pinned = true;
        QList<int> ids;
        for (const auto &r : db.getLessonRecords(source)) ids << r.id;
        QVERIFY2(db.saveLesson(late, {1, 2}, ids, err), qPrintable(err));

        GeneratorInput input = generatorInput();
        input.rebuild = true;
        for (quint32 seed = 1; seed <= 5; ++seed) {
            input.seed = seed;
            const auto result = ScheduleGenerator(input).run();
            QCOMPARE(scheduleProblem(input, result), QString());
            QVERIFY(result.unplaced.isEmpty());
            QCOMPARE(result.kept.size(), 2);
            for (const auto &r : result.kept) QVERIFY(r.pinned && r.dayOfWeek == 5 && r.pairNumber == 5);
            QCOMPARE(result.placedPairs, 2.5);  // без закріпленої лекції
            for (const auto &r : result.lessons) QVERIFY(!r.pinned);
        }

        // Усе закріплено: складати нічого.
        for (const auto &r : db.getAllScheduleRecords()) QVERIFY(db.setLessonPinned(r, true, err));
        input.schedule = db.getAllScheduleRecords();
        const auto fixed = ScheduleGenerator(input).run();
        QVERIFY(fixed.lessons.isEmpty() && fixed.removedIds.isEmpty() && fixed.unplaced.isEmpty());
        QCOMPARE(fixed.kept.size(), input.schedule.size());
    }
    void T117_pinnedLessonWhenCycleGetsShorter() {
        QString err;
        // Пара 3-го тижня робить цикл чотиритижневим, і закріплений чисельник тоді дає лише чверть. Без неї він знову
        // через тиждень, тобто рівно стільки, скільки в плані, і другої такої пари складати не треба.
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 1), err));
        QVERIFY(db.savePlanItem(planItem({1}, 2, 2, 1), err));
        ScheduleRecord numerator = rec(1, 1, 1, 1, 1, 1);
        numerator.pinned = true;
        ScheduleRecord third = rec(1, 2, 2, 2, 1, 3);
        third.subjectId = 2;
        QVERIFY(db.addScheduleRecord(numerator, err));
        QVERIFY(db.addScheduleRecord(third, err));

        GeneratorInput input = generatorInput();
        input.rebuild = true;
        const auto result = ScheduleGenerator(input).run();
        QCOMPARE(result.removedIds.size(), 1);
        QCOMPARE(scheduleProblem(input, result), QString());
        QCOMPARE(result.lessons.size(), 1);
        QCOMPARE(result.lessons.first().subjectId, 2);
        QVERIFY(ScheduleAnalyzer::cycleChange(input.schedule, result.kept + result.lessons).contains("двотижневим"));

        // Серед однакових пар до плану зараховується закріплена, тому рядок плану не складається вдруге, а зайва лишається.
        QVERIFY(db.deleteScheduleForGroup(1));
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1, 1), err));
        numerator.dayOfWeek = 3;
        QVERIFY(db.addScheduleRecord(numerator, err));
        const auto coverage = Curriculum::cover(input.plan, db.getAllScheduleRecords(), 0, true);
        QCOMPARE(coverage.recordIds.size(), 1);
        for (const auto &r : db.getAllScheduleRecords()) QCOMPARE(coverage.recordIds.contains(r.id), r.pinned);

        // Поруч зі щотижневою парою закріплено ще й чисельник: після складання разом їх рівно стільки, скільки в плані.
        QVERIFY(db.deleteScheduleForGroup(1));
        QVERIFY(db.savePlanItem(planItem({1}, 3, 2, 2), err));
        ScheduleRecord weekly = rec(1, 2, 2, 1, 1);
        weekly.subjectId = 3;
        numerator = rec(1, 2, 2, 2, 2, 1);
        numerator.subjectId = 3;
        numerator.pinned = true;
        QVERIFY(db.addScheduleRecord(weekly, err));
        QVERIFY(db.addScheduleRecord(numerator, err));
        input = generatorInput();
        input.rebuild = true;
        const auto exact = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, exact), QString());
        QCOMPARE(exact.kept.size(), 1);
        int halves = 0;
        for (const auto &r : exact.lessons) {
            if (r.subjectId != 3) continue;
            QVERIFY(r.weekType != 0);
            ++halves;
        }
        QCOMPARE(halves, 1);

        // Закріплена пара не в тій аудиторії, що в плані, теж його виконує: інша, зайва, лишається на місці.
        QVERIFY(db.deleteScheduleForGroup(1));
        for (const auto &item : db.getPlanItems()) QVERIFY(db.deletePlanItem(item.id, err));
        PlanItem inRoom = planItem({1}, 3, 2, 2);
        inRoom.classroomId = 2;
        QVERIFY2(db.savePlanItem(inRoom, err), qPrintable(err));
        ScheduleRecord elsewhere = weekly;
        elsewhere.classroomId = 1;
        elsewhere.dayOfWeek = 4;
        elsewhere.pinned = true;
        QVERIFY(db.addScheduleRecord(weekly, err));
        QVERIFY(db.addScheduleRecord(elsewhere, err));
        input = generatorInput();
        input.rebuild = true;
        const auto kept = ScheduleGenerator(input).run();
        QVERIFY(kept.removedIds.isEmpty() && kept.lessons.isEmpty() && kept.unplaced.isEmpty());
        QCOMPARE(kept.kept.size(), 2);
    }
    void T118_substitutionsAreStoredAndUndone() {
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate day(2026, 9, 14);
        const auto substitution = [](const QDate &date, int pair, int teacher, int substitute) {
            return Substitution{date, pair, teacher, substitute, QString(), QString()};
        };
        const auto text = [this] {
            QStringList lines;
            for (const auto &s : db.getSubstitutions())
                lines << QString("%1|%2|%3>%4").arg(s.date.toString(Qt::ISODate)).arg(s.pairNumber).arg(s.teacherId).arg(s.substituteId);
            return lines;
        };
        const QString before = dump();
        {
            const UndoStep step("заміна");
            QVERIFY2(db.changeSubstitutions({substitution(day, 2, 1, 2), substitution(day, 1, 1, 3)}, {}, err), qPrintable(err));
        }
        QCOMPARE(text(), QStringList({"2026-09-14|1|1>3", "2026-09-14|2|1>2"}));
        QHash<int, QString> names;
        for (const auto &teacher : db.getTeachers()) names.insert(teacher.id, teacher.name);
        QCOMPARE(db.getSubstitutions().first().teacherName, names.value(1));
        QCOMPARE(db.getSubstitutions().first().substituteName, names.value(3));

        // Нова заміна тієї самої пари стає на місце старої.
        QVERIFY2(db.changeSubstitutions({substitution(day, 2, 1, 3)}, {substitution(day, 1, 1, 3)}, err), qPrintable(err));
        QCOMPARE(text(), QStringList({"2026-09-14|2|1>3"}));

        // Один викладач не замінює двох водночас, і тоді не записується жодна зміна.
        const QString saved = dump();
        QVERIFY(!db.changeSubstitutions({substitution(day, 1, 1, 2), substitution(day, 2, 2, 3)}, {}, err));
        QVERIFY2(err.contains("уже замінює"), qPrintable(err));
        QCOMPARE(dump(), saved);
        QVERIFY(!db.changeSubstitutions({substitution(day, 3, 1, 1)}, {}, err));  // сам себе
        QVERIFY(!db.changeSubstitutions({substitution(day, 3, 1, 777)}, {}, err));
        QCOMPARE(dump(), saved);
        // Обмін: двоє викладачів проводять пари одне одного.
        QVERIFY2(db.changeSubstitutions({substitution(day, 4, 1, 2), substitution(day, 4, 2, 1)}, {}, err), qPrintable(err));
        QVERIFY2(db.changeSubstitutions({substitution(day, 4, 1, 3), substitution(day, 4, 2, 1)}, {}, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM substitutions"), 3);

        // Заміна зникає разом із будь-яким із двох викладачів, а скасування її повертає.
        QCOMPARE(db.countSubstitutions(1), 3);
        QCOMPARE(db.countSubstitutions(2), 1);
        const QString full = dump();
        {
            const UndoStep step("видалення викладача");
            QVERIFY2(db.deleteEntity(Entity::Teacher, 3, err), qPrintable(err));
        }
        QCOMPARE(text(), QStringList({"2026-09-14|4|2>1"}));
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), full);

        QVERIFY(db.changeSubstitutions({}, db.getSubstitutions(), err));
        QCOMPARE(dump(), before);

        const QString backup = m_dir.filePath("substitutions.db");
        QVERIFY(db.changeSubstitutions({substitution(day, 1, 1, 2)}, {}, err));
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY(db.changeSubstitutions({}, db.getSubstitutions(), err));
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QCOMPARE(text(), QStringList({"2026-09-14|1|1>2"}));
    }
    void T119_lessonsByDate() {
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate start(2026, 9, 7);  // понеділок
        // Щотижня, чисельник, потік через тиждень і субота.
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));
        QVERIFY(db.addScheduleRecord(rec(2, 2, 2, 1, 1, 1), err));
        ScheduleRecord stream = rec(0, 3, 3, 1, 2, 2);
        QVERIFY(db.saveLesson(stream, {1, 2}, {}, err));
        QVERIFY(db.addScheduleRecord(rec(3, 1, 1, 6, 1), err));
        const auto schedule = db.getAllScheduleRecords();
        const SaturdayPeriod saturdays{QDate(2026, 9, 19), QDate(2026, 9, 26)};
        const auto teachers = [](const QList<DatedLesson> &lessons) {
            QStringList list;
            for (const auto &l : lessons)
                list << QString("%1:%2%3").arg(l.record.pairNumber).arg(l.teacherId()).arg(l.substituteId > 0 ? "*" : "") + (l.groupIds.size() > 1 ? "+" : "");
            return list;
        };

        StudyCalendar calendar(start, saturdays, schedule, {});
        QCOMPARE(calendar.cycle(), 2);
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 7))), QStringList({"1:1", "1:2"}));
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 14))), QStringList({"1:1", "2:3+"}));
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 8))), QStringList());
        QCOMPARE(calendar.emptyReason(QDate(2026, 9, 8)), QString("Цього дня пар немає."));
        // Семестр ще не почався, субота поза періодом, неділя.
        QVERIFY(calendar.lessonsOn(QDate(2026, 8, 31)).isEmpty() && calendar.emptyReason(QDate(2026, 8, 31)).contains("07.09.2026"));
        QVERIFY(calendar.lessonsOn(QDate(2026, 9, 12)).isEmpty() && calendar.emptyReason(QDate(2026, 9, 12)).contains("субота"));
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 19))), QStringList({"1:1"}));
        QVERIFY(calendar.lessonsOn(QDate(2026, 9, 20)).isEmpty() && calendar.emptyReason(QDate(2026, 9, 20)).contains("неділя"));

        // Найближча дата: сама пара, за два тижні, після кінця субот.
        QCOMPARE(calendar.nextDate(schedule.first(), QDate(2026, 9, 1)), start);
        QCOMPARE(calendar.nextLessonDate(3, start), QDate(2026, 9, 14));
        QCOMPARE(calendar.nextLessonDate(3, QDate(2026, 9, 15)), QDate(2026, 9, 28));
        ScheduleRecord saturday = rec(3, 1, 1, 6, 1);
        QCOMPARE(calendar.nextDate(saturday, start), QDate(2026, 9, 19));
        QVERIFY(!calendar.nextDate(saturday, QDate(2026, 9, 27)).isValid());

        // Заміна діє лише того дня, а викладач, якого замінюють, не вважається вільним.
        const Substitution one{QDate(2026, 9, 14), 1, 1, 2, "Перший", "Другий"};
        calendar.setSubstitutions({one});
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 14))), QStringList({"1:2*", "2:3+"}));
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 21))), QStringList({"1:1", "1:2"}));
        QVERIFY(calendar.busyReason(1, one.date, 1).contains("має заміну"));
        QVERIFY(calendar.busyReason(2, one.date, 1).contains("уже замінює"));
        QVERIFY(calendar.busyReason(3, one.date, 2).contains("веде пару"));
        QVERIFY(calendar.busyReason(3, one.date, 1).isEmpty());
        QVERIFY(calendar.busyReason(3, QDate(2026, 9, 21), 2).isEmpty());  // потік лише в знаменнику
        QCOMPARE(calendar.problem(one), QString());

        // Зміна самої пари створює новий запис у базі, а заміна лишається при ній.
        QVERIFY2(db.changeSubstitutions({one}, {}, err), qPrintable(err));
        ScheduleRecord edited = schedule.first();
        edited.classroomId = 3;
        QVERIFY2(db.saveLesson(edited, {1}, {edited.id}, err), qPrintable(err));
        QCOMPARE(teachers(StudyCalendar(start, saturdays, db.getAllScheduleRecords(), db.getSubstitutions()).lessonsOn(one.date)),
                 QStringList({"1:2*", "2:3+"}));

        // Після заміни розклад змінили: пари вже немає, або той, хто замінює, має тепер свою.
        const Substitution gone{QDate(2026, 9, 15), 1, 1, 2, "Перший", "Другий"};
        const Substitution clash{QDate(2026, 9, 21), 1, 1, 2, "Перший", "Другий"};
        calendar.setSubstitutions({gone, clash});
        QVERIFY(calendar.problem(gone).contains("вже немає"));
        QVERIFY(calendar.lessonsOf(gone).isEmpty());
        QVERIFY(calendar.problem(clash).contains("свою пару"));
        QVERIFY(calendar.busyReason(2, gone.date, 1).contains("уже замінює"));  // база другої не прийме

        // Пара 3-го тижня в іншої групи робить чисельник рідшим і тут.
        QVERIFY(db.addScheduleRecord(rec(3, 3, 3, 5, 5, 3), err));
        calendar = StudyCalendar(start, saturdays, db.getAllScheduleRecords(), {});
        QCOMPARE(calendar.cycle(), 4);
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 9, 21))), QStringList({"1:1"}));
        QCOMPARE(teachers(calendar.lessonsOn(QDate(2026, 10, 5))), QStringList({"1:1", "1:2"}));
    }
    void T120_calendarFile() {
        QString err;
        const QTimeZone zone = ICalendar::zone();
        QVERIFY(zone.isValid() && (zone.id() == "Europe/Kyiv" || zone.id() == "Europe/Kiev"));
        const QDate start(2026, 9, 7);
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err));  // потік щопонеділка
        ScheduleRecord half = rec(1, 2, 2, 1, 2, 1);
        half.subgroup = 2;
        QVERIFY(db.addScheduleRecord(half, err));
        QVERIFY(db.addScheduleRecord(rec(1, 3, 3, 1, 90), err));      // пари 90 у дзвінках немає
        const Substitution one{QDate(2026, 9, 14), 1, 1, 3, "Перший", "Третій; Т., Т."};
        const StudyCalendar calendar(start, {}, db.getAllScheduleRecords(), {one});
        const QDateTime now(QDate(2026, 9, 1), QTime(12, 0), QTimeZone::utc());
        const auto build = [&](ViewMode mode, int id, const QDate &from, const QDate &to, int subgroup = 0) {
            return ICalendar::build(calendar, {mode, id, "КІ-106", subgroup}, from, to, db.getBellSchedule(), zone, now);
        };
        // Рядки файлу без перенесень.
        const auto lines = [](const ICalendar::Result &result, const QString &prefix) {
            QStringList list = QString::fromUtf8(QByteArray(result.data).replace("\r\n ", "")).split("\r\n");
            list.removeIf([&prefix](const QString &line) { return !line.startsWith(prefix); });
            for (QString &line : list) line.remove(0, prefix.size());
            return list;
        };

        const auto group = build(ViewMode::Group, 1, start, QDate(2026, 9, 20));
        QCOMPARE(group.lessons, 3);
        QCOMPARE(group.substitutions, 1);
        QCOMPARE(group.withoutTime, 2);
        QVERIFY(group.data.startsWith("BEGIN:VCALENDAR\r\nVERSION:2.0\r\n") && group.data.endsWith("END:VCALENDAR\r\n"));
        QCOMPARE(lines(group, "BEGIN:VEVENT").size(), 3);
        // Літній час: 08:30 у Києві це 05:30 UTC. Після 25 жовтня вже зимовий.
        QCOMPARE(lines(group, "DTSTART:"), QStringList({"20260907T053000Z", "20260907T071000Z", "20260914T053000Z"}));
        QCOMPARE(lines(group, "DTEND:").first(), QString("20260907T065000Z"));
        QCOMPARE(lines(build(ViewMode::Group, 2, QDate(2026, 10, 19), QDate(2026, 10, 26)), "DTSTART:"),
                 QStringList({"20261019T053000Z", "20261026T063000Z"}));
        QVERIFY(lines(group, "SUMMARY:")[1].endsWith("(2 підгрупа)"));
        QVERIFY(lines(group, "SUMMARY:")[2].endsWith("(заміна)"));
        QVERIFY(lines(group, "DESCRIPTION:")[2].contains("Викладач: Третій\\; Т.\\, Т.\\nЗаміна\\, за розкладом: "));

        // Перша підгрупа не бачить пари другої.
        QCOMPARE(build(ViewMode::Group, 1, start, QDate(2026, 9, 13), 1).lessons, 1);
        QCOMPARE(build(ViewMode::Group, 1, start, QDate(2026, 9, 13), 2).lessons, 2);

        // Заміна зникає з календаря викладача за розкладом і з'являється в того, хто замінює; потік - одна подія.
        const QDate end(2026, 9, 27);
        QCOMPARE(lines(build(ViewMode::Teacher, 1, start, end), "DTSTART:"), QStringList({"20260907T053000Z", "20260921T053000Z"}));
        const auto cover = build(ViewMode::Teacher, 3, start, end);
        QCOMPARE(cover.lessons, 1);
        QVERIFY(lines(cover, "SUMMARY:").first().contains("\\, КН-223 (заміна)"));

        // Мітки не повторюються, лишаються тими самими й після зміни аудиторії.
        const auto uids = lines(group, "UID:");
        QCOMPARE(QSet<QString>(uids.cbegin(), uids.cend()).size(), 3);
        auto moved = db.getAllScheduleRecords();
        for (auto &r : moved) r.roomNumber = "999";
        const auto again = ICalendar::build(StudyCalendar(start, {}, moved, {}), {ViewMode::Group, 1, "КІ-106", 0}, start, QDate(2026, 9, 20),
                                            db.getBellSchedule(), zone, now.addDays(30));
        QCOMPARE(lines(again, "UID:"), uids);
        QCOMPARE(lines(again, "LOCATION:").first(), QString("ауд. 999"));

        QVERIFY(build(ViewMode::Group, 1, QDate(2026, 8, 1), QDate(2026, 8, 31)).lessons == 0);
    }
    void T121_calendarTextIsEscapedAndFolded() {
        QCOMPARE(ICalendar::escaped("a\\b;c,d\r\ne\rf\tg"), QString("a\\\\b\\;c\\,d\\ne\\nfg"));
        // Назва предмета не може додати до файлу власних рядків.
        QVERIFY(!ICalendar::escaped("Хімія\nEND:VCALENDAR").contains('\n'));

        for (const QString &text : {QString("SUMMARY:") + QString("ї").repeated(200), QString("DESCRIPTION:a") + QString("ї").repeated(200),
                                    "SUMMARY:" + QString::fromUtf8("\xF0\x9F\x93\x85").repeated(60), QString("X").repeated(75), QString("X").repeated(76), QString()}) {
            const QByteArray folded = ICalendar::folded(text.toUtf8());
            QVERIFY(folded.endsWith("\r\n"));
            for (const QByteArray &line : folded.chopped(2).split('\n')) {
                const QByteArray clean = line.endsWith('\r') ? line.chopped(1) : line;
                QVERIFY(clean.size() <= 75);
                QStringDecoder decoder(QStringDecoder::Utf8);
                const QString decoded = decoder(clean);
                QVERIFY(!decoder.hasError() && !decoded.contains(QChar::ReplacementCharacter));
            }
            QCOMPARE(QByteArray(folded.chopped(2)).replace("\r\n ", ""), text.toUtf8());
        }
        QCOMPARE(ICalendar::folded(QByteArray(75, 'X')).count('\n'), 1);
        QCOMPARE(ICalendar::folded(QByteArray(76, 'X')).count('\n'), 2);

        QString err;
        const QString path = m_dir.filePath("calendar.ics");
        QVERIFY2(ICalendar::save(path, "BEGIN:VCALENDAR\r\n", err), qPrintable(err));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("BEGIN:VCALENDAR\r\n"));
        QVERIFY(!ICalendar::save(m_dir.filePath("немає/calendar.ics"), "x", err));
        QVERIFY(!err.isEmpty());
    }
    void T122_fileDialogsOpenInLastFolder() {
        QSettings store(m_dir.filePath("folders.ini"), QSettings::IniFormat);
        const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString initial = QFileInfo(documents).isDir() ? documents : QDir::homePath();

        // Робочу теку програми не пропонуємо ніколи: після оновлення це тека із завантаженим інсталятором.
        const QString previous = QDir::currentPath();
        const QString working = m_dir.filePath("update folder");
        QVERIFY(QDir().mkpath(working) && QDir::setCurrent(working));
        QCOMPARE(FileDialogs::startFolder(store), initial);
        QVERIFY(QDir::setCurrent(previous));

        // Запам'ятовується тека файлу, навіть якщо його ще немає, або вибрана тека.
        const QString exports = m_dir.filePath("Експорт");
        QVERIFY(QDir().mkpath(exports + "/Групи"));
        FileDialogs::rememberFolder(store, exports + "/КІ-405.pdf");
        QCOMPARE(FileDialogs::startFolder(store), exports);
        FileDialogs::rememberFolder(store, exports + "/Групи");
        QCOMPARE(FileDialogs::startFolder(store), exports + "/Групи");
        // Скасований вибір нічого не змінює.
        FileDialogs::rememberFolder(store, QString());
        QCOMPARE(FileDialogs::startFolder(store), exports + "/Групи");

        // Вилучена флешка або видалена тека.
        QVERIFY(QDir(exports).removeRecursively());
        QCOMPARE(FileDialogs::startFolder(store), initial);
    }
    void T123_daysOffAreStoredAndUndone() {
        QString err;
        const DayOff holiday{QDate(2026, 12, 25), QDate(2026, 12, 25), "Різдво"};
        const DayOff vacation{QDate(2026, 12, 28), QDate(2027, 1, 10), "Зимові канікули"};
        const QString before = dump();
        {
            const UndoStep step("свята");
            QVERIFY2(db.saveDaysOff({vacation, holiday}, err), qPrintable(err));
        }
        QCOMPARE(db.getDaysOff(), QList<DayOff>({holiday, vacation}));
        const QString saved = dump();
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), before);
        QCOMPARE(db.undoLog().redo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), saved);

        // Один хибний рядок, і попередній список лишається цілим.
        for (const DayOff &wrong : {DayOff{holiday.to, holiday.from.addDays(-1), "Навпаки"}, DayOff{holiday.from, holiday.to, "  "},
                                    DayOff{QDate(), holiday.to, "Без дати"}}) {
            err.clear();
            QVERIFY(!db.saveDaysOff({vacation, wrong}, err));
            QVERIFY(!err.isEmpty());
            QCOMPARE(dump(), saved);
        }

        // Дати семестру та свята переносяться разом із резервною копією.
        QVERIFY(db.saveSetting("semesterStart", "2026-09-07"));
        QVERIFY(!db.studyBreaks().semesterEnd.isValid());
        QVERIFY(db.saveSetting("semesterEnd", "2026-12-27"));
        const QString backup = m_dir.filePath("days-off.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY(db.saveSetting("semesterEnd", ""));
        QVERIFY(db.saveDaysOff({}, err));
        QVERIFY(!db.studyBreaks().semesterEnd.isValid() && db.studyBreaks().daysOff.isEmpty());
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QCOMPARE(db.studyBreaks().semesterEnd, QDate(2026, 12, 27));
        QCOMPARE(db.studyBreaks().daysOff.size(), 2);

        // Новий початок, записаний попередньою версією: старий кінець не діє.
        QVERIFY(db.saveSetting("semesterStart", "2027-02-01"));
        QVERIFY(!db.studyBreaks().semesterEnd.isValid());

        // База попередньої версії цієї таблиці не має, і програма її додає.
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("DROP TABLE days_off;"));
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        db.clearReadError();
        QVERIFY(db.getDaysOff().isEmpty() && db.readError().isEmpty());
    }
    void T124_noLessonsOnDaysOff() {
        QString err;
        const QDate start(2026, 9, 7);  // понеділок
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));     // щопонеділка
        QVERIFY(db.addScheduleRecord(rec(2, 2, 2, 1, 1, 1), err));  // понеділок чисельника
        const auto schedule = db.getAllScheduleRecords();
        const Substitution lost{QDate(2026, 9, 14), 1, 1, 2, "Перший", "Другий"};
        const StudyBreaks breaks{QDate(2026, 10, 11), {{QDate(2026, 9, 14), QDate(2026, 9, 14), "Свято"},
                                                       {QDate(2026, 9, 21), QDate(2026, 9, 27), "Канікули"}}};
        const StudyCalendar calendar(start, {}, schedule, {lost}, breaks);
        const auto lessons = [&calendar](int month, int day) { return calendar.lessonsOn(QDate(2026, month, day)).size(); };

        QCOMPARE(lessons(9, 7), 2);
        QCOMPARE(lessons(9, 14), 0);
        QCOMPARE(lessons(9, 21), 0);
        QCOMPARE(lessons(9, 28), 1);  // знаменник: канікули не зсувають тижнів
        QCOMPARE(lessons(10, 5), 2);
        QCOMPARE(lessons(10, 12), 0);
        QVERIFY(calendar.emptyReason(QDate(2026, 9, 14)).contains("Свято (14.09.2026)"));
        QVERIFY(calendar.emptyReason(QDate(2026, 9, 27)).contains("Канікули (21.09.2026 - 27.09.2026)"));
        QVERIFY(calendar.emptyReason(QDate(2026, 10, 12)).contains("закінчився 11.10.2026"));
        QCOMPARE(calendar.emptyReason(QDate(2026, 9, 8)), QString("Цього дня пар немає."));

        // Найближча пара минає свято й канікули, а після кінця семестру її немає.
        QCOMPARE(calendar.nextLessonDate(1, QDate(2026, 9, 8)), QDate(2026, 9, 28));
        QCOMPARE(calendar.nextLessonDate(2, QDate(2026, 9, 8)), QDate(2026, 10, 5));
        QVERIFY(!calendar.nextLessonDate(1, QDate(2026, 10, 6)).isValid());

        // Заміна, призначена раніше, ніж день став вихідним.
        QVERIFY(calendar.lessonsOf(lost).isEmpty());
        QVERIFY(calendar.problem(lost).contains("Свято"));

        const auto file = [&](const StudyCalendar &source) {
            return ICalendar::build(source, {ViewMode::Group, 1, "КІ-106", 0}, start, QDate(2026, 12, 27), db.getBellSchedule(), ICalendar::zone(),
                                    QDateTime(start, QTime(12, 0), QTimeZone::utc()));
        };
        QCOMPARE(file(StudyCalendar(start, {}, schedule, {})).lessons, 16);
        QCOMPARE(file(calendar).lessons, 3);
        QVERIFY(!file(calendar).data.contains("DTSTART:20260914"));

        // У вихідний сьогоднішній стовпець не підсвічується.
        QCOMPARE(ScheduleGrid::todayColumn(QDate(2026, 9, 14), 5, {}), 0);
        QCOMPARE(ScheduleGrid::todayColumn(QDate(2026, 9, 14), 5, {}, breaks), -1);
        QCOMPARE(ScheduleGrid::todayColumn(QDate(2026, 9, 28), 5, {}, breaks), 0);
        QCOMPARE(ScheduleGrid::todayColumn(QDate(2026, 10, 12), 5, {}, breaks), -1);

        // Кінець для полів із датами: вказаний або типовий, 16 тижнів.
        QCOMPARE(WeekCycle::lastDay(start, breaks), QDate(2026, 10, 11));
        QCOMPARE(WeekCycle::lastDay(start, {}), QDate(2026, 12, 27));
    }
    void T125_dailyCopiesAreRotated() {
        QString err;
        const QString folder = m_dir.filePath("daily/backups");
        const QDate day(2026, 12, 23);
        const auto run = [&](int offset, int keep = 3) { return AutoBackup::run(folder, keep, day.addDays(offset), err); };
        const auto days = [&] {
            QStringList list;
            for (const auto &copy : AutoBackup::copies(folder)) list << copy.date.toString("dd.MM");
            return list;
        };
        const auto change = [&](int pair) { return db.addScheduleRecord(rec(1, 1, 1, 1 + pair / 5, 1 + pair % 5), err); };

        QVERIFY(AutoBackup::copies(folder).isEmpty());
        QCOMPARE(run(0), AutoBackup::Result::Created);
        QVERIFY(change(0));
        QCOMPARE(run(0), AutoBackup::Result::NotNeeded);  // сьогоднішня вже є
        QCOMPARE(run(1), AutoBackup::Result::Created);
        // Дані ті самі: нової копії немає, навіть після закриття бази.
        QCOMPARE(run(2), AutoBackup::Result::NotNeeded);
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        QCOMPARE(run(3), AutoBackup::Result::NotNeeded);
        QCOMPARE(days(), QStringList({"24.12", "23.12"}));

        // Чужі файли в теці, зокрема перейменовані копії, не рахуються й не зникають.
        const QStringList foreign = {"schedule-auto-2026-01-01 потрібна.db", "schedule-auto-2026-13-01.db", "schedule-auto-.db", "нотатки.txt"};
        for (const QString &name : foreign) {
            QFile file(QDir(folder).filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        }
        for (int i = 4; i <= 6; ++i) {
            QVERIFY(change(i));
            QCOMPARE(run(i), AutoBackup::Result::Created);
        }
        QCOMPARE(days(), QStringList({"29.12", "28.12", "27.12"}));
        for (const QString &name : foreign) QVERIFY2(QFile::exists(QDir(folder).filePath(name)), qPrintable(name));
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 3 + foreign.size());  // тимчасових файлів не лишилося

        // Копія містить дані того дня.
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 4);
        QVERIFY2(db.restoreFrom(AutoBackup::copies(folder).last().path, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule"), 2);

        // Годинник переведено назад: щойно створена копія лишається.
        QCOMPARE(run(-30, 1), AutoBackup::Result::Created);
        QCOMPARE(days(), QStringList({"23.11"}));
    }
    void T126_badCopyKeepsGoodOnes() {
        QString err;
        const QString folder = m_dir.filePath("bad/backups");
        const QDate day(2026, 12, 23);
        QCOMPARE(AutoBackup::run(folder, 1, day, err), AutoBackup::Result::Created);
        const QByteArray good = readAll(AutoBackup::copies(folder).first().path);
        // Бракує таблиці: така копія не витісняє справної.
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("DROP TABLE bells;"));
        QCOMPARE(AutoBackup::run(folder, 1, day.addDays(1), err), AutoBackup::Result::Failed);
        QVERIFY(!err.isEmpty());
        QCOMPARE(AutoBackup::copies(folder).size(), 1);
        QCOMPARE(readAll(AutoBackup::copies(folder).first().path), good);

        // На місці теки лежить файл.
        QFile file(m_dir.filePath("occupied"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        err.clear();
        QCOMPARE(AutoBackup::run(file.fileName(), 1, day, err), AutoBackup::Result::Failed);
        QVERIFY(!err.isEmpty());

        QCOMPARE(AutoBackup::folder(), QFileInfo(m_path).absoluteDir().filePath("backups"));

        QSettings store(m_dir.filePath("copies.ini"), QSettings::IniFormat);
        QVERIFY(AutoBackup::Settings::load(store).enabled);
        QCOMPARE(AutoBackup::Settings::load(store).keep, 10);
        AutoBackup::Settings{false, 25}.save(store);
        QVERIFY(!AutoBackup::Settings::load(store).enabled);
        QCOMPARE(AutoBackup::Settings::load(store).keep, 25);
        for (const auto &[saved, expected] : {std::pair<QVariant, int>{0, 1}, {-5, 1}, {100000, AutoBackup::kMaxKeep}, {"багато", 1}}) {
            store.setValue("autoBackup/keep", saved);
            QCOMPARE(AutoBackup::Settings::load(store).keep, expected);
        }
    }
    void T127_reportTableAndFiles() {
        QString err;
        Report report;
        report.title = "Звіт <script>";
        report.subtitle = "A & B";
        report.headers = QStringList{"Назва", "Години", "Пара"};
        report.rows = {{"<img src=x>", "12.5", "2"}, {"=1+1", "4.0", "10"}};
        report.centered = {1};
        report.decimals = {1};
        report.note = "Примітка";
        const QString html = report.html();
        QVERIFY(!html.contains("<script>") && !html.contains("<img") && html.contains("A &amp; B"));
        QVERIFY(html.contains("<td align='center'>12.5</td>") && html.contains("Примітка"));

        // В Excel дробові числа лишаються числами, а в CSV мають кому: 12.5 український Excel читає як дату.
        const QString xlsx = m_dir.filePath("report.xlsx"), csv = m_dir.filePath("report.csv"), pdf = m_dir.filePath("report.PDF");
        QVERIFY2(report.save(xlsx, err), qPrintable(err));
        QXlsx::Document doc(xlsx);
        QVERIFY(doc.load());
        QCOMPARE(doc.read(2, 2).typeId(), int(QMetaType::Double));
        QCOMPARE(doc.read(2, 2).toDouble(), 12.5);
        QCOMPARE(doc.read(3, 1).toString(), QString("=1+1"));
        QVERIFY2(report.save(csv, err), qPrintable(err));
        QCOMPARE(Csv::read(csv, err), (QList<QStringList>{report.headers, {"<img src=x>", "12,5", "2"}, {"=1+1", "4,0", "10"}}));
        QVERIFY2(report.save(pdf, err), qPrintable(err));
        QVERIFY(readAll(pdf).startsWith("%PDF"));
        for (const char *suffix : {".pdf", ".xlsx", ".csv"}) {
            err.clear();
            QVERIFY(!report.save(m_dir.filePath(QString("немає/звіт") + suffix), err));
            QVERIFY(!err.isEmpty());
        }

        // Формат, вибраний у вікні, важливіший за розширення запропонованої назви, але не за введене вручну.
        const QString filters = "PDF (*.pdf);;Excel (*.xlsx);;CSV (*.csv)";
        const auto suffix = [&filters](const QString &path, const QString &chosen) { return FileDialogs::withChosenSuffix(path, "Звіт.pdf", filters, chosen); };
        QCOMPARE(suffix("C:/a.b/Звіт.pdf", "Excel (*.xlsx)"), QString("C:/a.b/Звіт.xlsx"));
        QCOMPARE(suffix("C:/Звіт.PDF", "PDF (*.pdf)"), QString("C:/Звіт.PDF"));
        QCOMPARE(suffix("C:/Звіт.csv", "PDF (*.pdf)"), QString("C:/Звіт.csv"));
        QCOMPARE(suffix("C:/a.b/Звіт 23.12", "CSV (*.csv)"), QString("C:/a.b/Звіт 23.12.csv"));

        // Довгий звіт переходить на наступні сторінки, а не зменшується, доки його можна прочитати.
        QCOMPARE(pdfPages({report.html()}, report.minScale()), 1);
        for (int i = 0; i < 120; ++i) report.rows << QStringList{QString("Викладач %1").arg(i), "1.0", "1"};
        QCOMPARE(report.minScale(), 1.0);
        const int full = pdfPages({report.html()}, report.minScale());
        QVERIFY2(full > pdfPages({report.html()}), qPrintable(QString::number(full)));
        report.fontSize = 14;
        QVERIFY(report.minScale() < 0.72 && report.minScale() > 0.71);
    }
    void T128_substitutionSheet() {
        const auto lesson = [this](int group, const QString &name, const QStringList &names, int teacher, int day, int pair, int week = 0) {
            ScheduleRecord r = rec(group, teacher, 1, day, pair, week);
            r.groupName = name; r.groupNames = names; r.subjectName = "Бази даних"; r.roomNumber = "201";
            r.teacherName = QString("Викладач %1").arg(teacher);
            return r;
        };
        const QStringList stream{"КІ-106", "КІ-107"};
        QList<ScheduleRecord> schedule = {lesson(1, "КІ-106", stream, 1, 1, 2), lesson(2, "КІ-107", stream, 1, 1, 2),
                                          lesson(1, "КІ-106", {"КІ-106"}, 1, 1, 1, 2), lesson(3, "КІ-108", {"КІ-108"}, 3, 5, 1)};
        schedule[2].subgroup = 1;
        const QDate start(2026, 9, 7), monday(2026, 9, 14), friday(2026, 9, 18), holiday(2026, 9, 21);  // monday - 2-й тиждень
        const QList<Substitution> list = {{monday, 1, 1, 2, "Викладач 1", "Викладач 2"}, {monday, 2, 1, 2, "Викладач 1", "Викладач 2"},
                                          {monday, 4, 1, 2, "Викладач 1", "Викладач 2"}, {holiday, 2, 1, 2, "Викладач 1", "Викладач 2"}};
        const StudyBreaks breaks{QDate(), {{holiday, holiday, "Свято"}}};
        const StudyCalendar calendar(start, {}, schedule, list, breaks);
        BellItem bell;
        bell.pairNumber = 2; bell.startTime = "10:10"; bell.endTime = "11:30";

        // Потік - один рядок; заміна без пари в розкладі на аркуш не потрапляє.
        const Report sheet = SubstitutionReport::forDay(calendar, {bell}, monday);
        QCOMPARE(sheet.title, QString("Заміни на 14.09.2026"));
        QCOMPARE(sheet.subtitle, QString("Понеділок, 2-й тиждень (Знаменник)"));
        QCOMPARE(sheet.rows, (QList<QStringList>{{"1", "КІ-106 (1 підгр.)", "Бази даних", "201", "Викладач 1", "Викладач 2"},
                                                 {"2 (10:10 - 11:30)", "КІ-106, КІ-107", "Бази даних", "201", "Викладач 1", "Викладач 2"}}));
        for (const auto &row : sheet.rows) QCOMPARE(row.size(), sheet.headers.size());
        QCOMPARE(pdfPages({sheet.html()}, sheet.minScale()), 1);
        QVERIFY(SubstitutionReport::forDay(calendar, {bell}, holiday).rows.isEmpty());
        QVERIFY(SubstitutionReport::forDay(calendar, {bell}, friday).rows.isEmpty());

        // У списку є всі, а причина розбіжності - в окремому стовпці.
        const Report all = SubstitutionReport::forList(calendar, {bell}, list);
        QCOMPARE(all.rows.size(), 4);
        QCOMPARE(all.subtitle, QString("14.09.2026 - 21.09.2026"));
        QCOMPARE(all.headers.last(), QString("Зауваження"));
        for (const auto &row : all.rows) QCOMPARE(row.size(), all.headers.size());
        QVERIFY(all.rows[0].last().isEmpty() && all.rows[2].last().contains("немає") && all.rows[3].last().contains("Свято"));
        QCOMPARE(SubstitutionReport::forList(calendar, {bell}, list.mid(0, 2)).headers.size(), 7);
        QVERIFY(SubstitutionReport::forList(calendar, {bell}, {}).rows.isEmpty());

        // Аркуш потрібен на найближчий день із замінами: після вихідних це понеділок, а не субота.
        QCOMPARE(SubstitutionReport::suggestedDay(calendar, monday.addDays(-3)), monday);
        QCOMPARE(SubstitutionReport::suggestedDay(calendar, monday), monday.addDays(1));
    }
    void T129_sitePage() {
        QString err;
        ScheduleRecord every = rec(1, 1, 1, 1, 1), second = rec(1, 1, 1, 3, 2, 2), late = rec(1, 1, 1, 5, 9);
        for (auto *r : {&every, &second, &late}) {
            r->subjectName = "Бази <b>&даних"; r->teacherName = "О'Ніл \"Т\""; r->roomNumber = "201"; r->groupName = "КІ-106";
            r->groupNames = QStringList{"КІ-106"}; r->colorHex = "red;}</style><script>alert(1)</script>";
        }
        ScheduleSite::Page page;
        page.title = "Розклад </title><script>";
        page.created = QDate(2026, 12, 23);
        page.bells = db.getBellSchedule();
        page.days = 5;
        GroupItem first, empty;
        first.id = 1; first.name = "КІ-106";
        empty.id = 7; empty.name = "\"><img src=x>";
        page.groups = {{first, {every, second, late}}, {empty, {}}};
        const StudyCalendar calendar(QDate(2026, 9, 9), {}, {every, second, late}, {}, {QDate(2027, 1, 24), {}});
        const QString html = ScheduleSite::html(page, calendar);

        // Назви з бази не стають розміткою, а сторінка не звертається до мережі.
        QCOMPARE(html.count("<script"), 1);
        QCOMPARE(html.count("</style>"), 1);
        QVERIFY(!html.contains("<img") && !html.contains("alert(1)"));
        QVERIFY(!html.contains("http:") && !html.contains("https:") && !html.contains("src=\"") && !html.contains("url("));
        QVERIFY(html.contains("Content-Security-Policy"));

        QCOMPARE(html.count("<section id="), 2);
        QCOMPARE(html.count("<option"), 2);
        QVERIFY(html.contains("<section id=\"g1\">") && html.contains("<option value=\"g7\">"));
        QCOMPARE(html.count("class=\"lesson\""), 3);  // разом із парою, для якої немає дзвінка
        QCOMPARE(html.count("class=\"tag\""), 1);
        QVERIFY(html.contains("знам.") && html.contains("9 пара") && html.contains("Пар у розкладі ще немає."));
        // Відлік іде від понеділка першого тижня.
        QVERIFY(html.contains("data-monday=\"2026-09-07\"") && html.contains("data-end=\"2027-01-24\"") && html.contains("23.12.2026"));

        const QString path = m_dir.filePath("site.html");
        QVERIFY2(ScheduleSite::save(path, html, err), qPrintable(err));
        QCOMPARE(QString::fromUtf8(readAll(path)), html);
        QVERIFY(!ScheduleSite::save(m_dir.filePath("немає/site.html"), html, err));
        QVERIFY(!err.isEmpty());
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
    void T130_lessonChangesAreStoredAndUndone() {
        QString err;
        const QDate day(2026, 9, 14);
        const auto change = [](const QDate &date, int pair, int teacher, const QDate &newDate, int newPair, int room) {
            LessonChange c;
            c.date = date; c.pairNumber = pair; c.teacherId = teacher; c.newDate = newDate; c.newPair = newPair; c.classroomId = room;
            return c;
        };
        const auto text = [this] {
            QStringList lines;
            for (const auto &c : db.getLessonChanges())
                lines << QString("%1|%2|%3>%4|%5|%6").arg(c.date.toString(Qt::ISODate)).arg(c.pairNumber).arg(c.teacherId)
                             .arg(c.isCancelled() ? "-" : c.newDate.toString(Qt::ISODate)).arg(c.newPair).arg(c.roomNumber);
            return lines;
        };
        const LessonChange cancelled = change(day, 2, 1, QDate(), 0, 0), moved = change(day, 1, 1, day.addDays(1), 3, 0), room = change(day, 1, 2, day, 1, 3);
        QVERIFY(cancelled.isCancelled() && !cancelled.isMoved());
        QVERIFY(moved.isMoved() && !moved.isCancelled() && !room.isMoved() && !room.isCancelled());
        QVERIFY(!LessonChange().isCancelled() && !LessonChange().isMoved());

        const QString before = dump();
        {
            const UndoStep step("зміни");
            QVERIFY2(db.saveLessonChanges({cancelled, moved, room}, {}, err), qPrintable(err));
        }
        const QStringList all = {"2026-09-14|1|2>2026-09-14|1|312", "2026-09-14|1|1>2026-09-15|3|", "2026-09-14|2|1>-|0|"};
        QCOMPARE(text(), all);
        const QString full = dump();
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), before);
        QCOMPARE(db.undoLog().redo(err), UndoLog::Result::Done);
        QCOMPARE(dump(), full);

        // Нова зміна тієї самої пари стає на місце старої, а невдалий запис не лишає жодної.
        QVERIFY(db.saveLessonChanges({change(day, 1, 1, day, 4, 2)}, {cancelled}, err));
        QCOMPARE(text(), QStringList({"2026-09-14|1|2>2026-09-14|1|312", "2026-09-14|1|1>2026-09-14|4|204"}));
        const QString saved = dump();
        QVERIFY(!db.saveLessonChanges({cancelled, change(day, 5, 777, QDate(), 0, 0)}, {}, err));
        QVERIFY(!db.saveLessonChanges({cancelled, change(day, 5, 1, day, 0, 0)}, {}, err));  // дата без пари
        QVERIFY(!db.saveLessonChanges({change(day, 5, 1, QDate(), 0, 2)}, {}, err));         // скасовано, але з аудиторією
        QCOMPARE(dump(), saved);

        // Зміна зникає разом із викладачем або новою аудиторією, і про це можна сказати заздалегідь.
        QCOMPARE(db.countLessonChanges(Entity::Teacher, 1), 1);
        QCOMPARE(db.countLessonChanges(Entity::Classroom, 3), 1);
        QCOMPARE(db.countLessonChanges(Entity::Classroom, 1), 0);
        QCOMPARE(db.countLessonChanges(Entity::Group, 1), 0);
        QVERIFY(db.deleteEntity(Entity::Classroom, 3, err) && db.deleteEntity(Entity::Teacher, 1, err));
        QVERIFY(db.getLessonChanges().isEmpty());

        const QString backup = m_dir.filePath("changes.db");
        QVERIFY(db.saveLessonChanges({change(day, 2, 2, QDate(), 0, 0)}, {}, err));
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        QVERIFY(db.saveLessonChanges({}, db.getLessonChanges(), err));
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QCOMPARE(text(), QStringList({"2026-09-14|2|2>-|0|"}));

        QCOMPARE(count("DROP TABLE lesson_changes"), -1);
        db.clearReadError();
        db.getLessonChanges();
        QVERIFY(!db.readError().isEmpty());
        QCOMPARE(db.countLessonChanges(Entity::Teacher, 1), -1);
    }
    void T131_changedLessonsByDate() {
        QString err;
        QVERIFY(db.saveGroup(1, "КІ-106", 24, err) && db.saveGroup(2, "КН-223", 14, err));
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate start(2026, 9, 7), monday(2026, 9, 14), tuesday(2026, 9, 15), holiday(2026, 9, 17), sunday(2026, 9, 20);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err));          // понеділок, 1 пара
        QVERIFY(db.saveLesson(rec(0, 2, 2, 1, 2), {1, 2}, {}, err));     // потік, 2 пара
        QVERIFY(db.addScheduleRecord(rec(2, 1, 1, 2, 3), err));          // вівторок, 3 пара
        QVERIFY(db.addScheduleRecord(rec(3, 3, 1, 2, 4), err));          // вівторок, 4 пара
        QVERIFY(db.addScheduleRecord(rec(1, 3, 3, 4, 1), err));          // четвер, свято
        const StudyBreaks breaks{QDate(2026, 12, 20), {{holiday, holiday, "Свято"}}};
        const auto change = [this](const QDate &date, int pair, int teacher, const QDate &newDate = QDate(), int newPair = 0, int room = 0) {
            LessonChange c;
            c.date = date; c.pairNumber = pair; c.teacherId = teacher; c.newDate = newDate; c.newPair = newPair; c.classroomId = room;
            c.teacherName = QString("Викладач %1").arg(teacher);
            for (const auto &item : db.getClassrooms()) {
                if (item.id != room) continue;
                c.roomNumber = item.roomNumber;
                c.roomCapacity = item.capacity;
            }
            return c;
        };
        StudyCalendar calendar(start, {}, db.getAllScheduleRecords(), {}, breaks);
        const auto lessons = [&calendar](const QDate &date) {
            QStringList list;
            for (const auto &l : calendar.lessonsOn(date))
                list << QString("%1:%2@%3").arg(l.record.pairNumber).arg(l.teacherId()).arg(l.record.roomNumber) + (l.groupIds.size() > 1 ? "+" : "");
            return list;
        };
        QCOMPARE(lessons(monday), QStringList({"1:1@201", "2:2@204+"}));
        QCOMPARE(calendar.lessonsOn(monday)[1].students, 38);

        // Скасована пара зникає лише цього дня.
        calendar.setChanges({change(monday, 1, 1)});
        QCOMPARE(lessons(monday), QStringList({"2:2@204+"}));
        QCOMPARE(lessons(monday.addDays(7)), QStringList({"1:1@201", "2:2@204+"}));
        QVERIFY(calendar.busyReason(1, monday, 1).isEmpty());
        QCOMPARE(calendar.nextDate(db.getScheduleForTeacher(1).first(), monday), monday.addDays(7));
        QCOMPARE(calendar.problem(calendar.changes().first()), QString());

        // Перенесена разом із заміною: заміну записано за місцем у розкладі, а веде пару замінник у новий час.
        const LessonChange moved = change(monday, 1, 1, tuesday, 1, 3);
        const Substitution cover{monday, 1, 1, 3, "Перший", "Третій"};
        calendar.setChanges({moved});
        calendar.setSubstitutions({cover});
        QCOMPARE(lessons(monday), QStringList({"2:2@204+"}));
        QCOMPARE(lessons(tuesday), QStringList({"1:3@312", "3:1@201", "4:3@201"}));
        const DatedLesson lesson = calendar.lessonsOn(tuesday).first();
        QVERIFY(lesson.isMoved() && lesson.hasOtherRoom() && lesson.plannedDate() == monday && lesson.plannedPair() == 1);
        QCOMPARE(lesson.record.dayOfWeek, 2);
        QCOMPARE(lesson.plannedRoom, QString("201"));
        QCOMPARE(calendar.problem(moved) + calendar.problem(cover), QString());
        QCOMPARE(calendar.lessonsOf(cover).size(), 1);
        QVERIFY(calendar.busyReason(3, tuesday, 1).contains("замінює"));
        QVERIFY(calendar.busyReason(2, tuesday, 1).isEmpty() && calendar.busyReason(2, lesson).isEmpty());
        QCOMPARE(calendar.nextLessonDate(1, monday), tuesday);
        // Замінник у новий час веде свою пару.
        calendar.setChanges({change(monday, 1, 1, tuesday, 4, 3)});
        QVERIFY(calendar.problem(cover).contains("свою пару"));
        QVERIFY(calendar.problem(calendar.changes().first()).contains("Третій у цей час веде іншу пару"));
        calendar.setChanges({change(monday, 1, 1)});
        QVERIFY(calendar.problem(cover).contains("скасовано"));
        calendar.setSubstitutions({});

        // Накладки: викладач, група з потоку, аудиторія; замала аудиторія та інша підгрупа не заважають.
        const auto problem = [&calendar](const LessonChange &c) {
            calendar.setChanges({c});
            return calendar.problem(c);
        };
        QVERIFY(problem(change(monday, 1, 1, tuesday, 3)).contains("веде іншу пару"));
        QVERIFY(problem(change(monday, 1, 1, monday, 2)).contains("КІ-106 у цей час має іншу пару"));
        QVERIFY(problem(change(monday, 2, 2, monday, 1)).contains("Група потоку"));
        QVERIFY(problem(change(monday, 1, 1, tuesday, 4)).contains("Аудиторія 201"));
        QCOMPARE(problem(change(monday, 1, 1, tuesday, 4, 2)), QString());
        QCOMPARE(problem(change(monday, 1, 1, monday, 1, 2)), QString());
        // Дати, коли пар не буває. Суботу для відпрацювання вибрати можна.
        QVERIFY(problem(change(monday, 1, 1, sunday, 1)).contains("неділя"));
        QVERIFY(problem(change(monday, 1, 1, holiday, 1)).contains("Свято"));
        QVERIFY(problem(change(monday, 1, 1, QDate(2026, 12, 21), 1)).contains("закінчився"));
        QVERIFY(problem(change(monday, 1, 1, start.addDays(-1), 1)).contains("починається"));
        QCOMPARE(problem(change(monday, 1, 1, sunday.addDays(-1), 1)), QString());
        QCOMPARE(lessons(sunday.addDays(-1)), QStringList({"1:1@201"}));
        // Пари, якої в розкладі вже немає, не буде й у новий час.
        QVERIFY(problem(change(monday, 5, 1, tuesday, 1)).contains("вже немає"));
        QCOMPARE(lessons(tuesday), QStringList({"3:1@201", "4:3@201"}));

        // Пару, що випала на свято, можна перенести, хоч того дня пар і немає.
        QVERIFY(calendar.lessonsOn(holiday).isEmpty());
        QCOMPARE(calendar.scheduledOn(holiday).size(), 1);
        QCOMPARE(problem(change(holiday, 1, 3, sunday.addDays(-1), 2)), QString());
        QCOMPARE(lessons(sunday.addDays(-1)), QStringList({"2:3@312"}));

        // Звільнений час зайняла інша пара: без першої зміни вони збіглися б.
        const LessonChange away = change(monday, 1, 1, sunday.addDays(-1), 1), instead = change(monday, 2, 2, monday, 1);
        calendar.setChanges({away, instead});
        QCOMPARE(calendar.problem(away) + calendar.problem(instead), QString());
        calendar.setChanges({instead});
        QVERIFY(!calendar.clash(calendar.heldLessons(away).first()).isEmpty());
    }
    void T132_changedLessonsInReportsAndCalendar() {
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate start(2026, 9, 7), monday(2026, 9, 14), tuesday(2026, 9, 15);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err) && db.addScheduleRecord(rec(1, 2, 2, 1, 2), err) && db.addScheduleRecord(rec(1, 3, 1, 1, 3), err));
        LessonChange cancelled, moved, room;
        cancelled.date = moved.date = room.date = monday;
        cancelled.pairNumber = 1; cancelled.teacherId = 1;
        moved.pairNumber = 2; moved.teacherId = 2; moved.newDate = tuesday; moved.newPair = 4;
        room.pairNumber = 3; room.teacherId = 3; room.newDate = monday; room.newPair = 3; room.classroomId = 3; room.roomNumber = "312";
        const StudyCalendar calendar(start, {}, db.getAllScheduleRecords(), {}, {}, {cancelled, moved, room});

        const auto bells = db.getBellSchedule();
        const Report sheet = SubstitutionReport::forDay(calendar, bells, monday);
        QCOMPARE(sheet.title, QString("Зміни в розкладі на 14.09.2026"));
        QCOMPARE(sheet.headers.last(), QString("Зміна"));
        QStringList changes;
        for (const auto &row : sheet.rows) {
            QCOMPARE(row.size(), sheet.headers.size());
            changes << row[3] + ": " + row.last();
        }
        QCOMPARE(changes, QStringList({"201: скасовано", "204: перенесено на 15.09.2026, 4 пара", "312: замість ауд. 201"}));
        const Report next = SubstitutionReport::forDay(calendar, bells, tuesday);
        QCOMPARE(next.rows.size(), 1);
        QCOMPARE(next.rows.first().last(), QString("перенесено з 14.09.2026, 2 пара"));
        QCOMPARE(SubstitutionReport::suggestedDay(calendar, monday), tuesday);
        QCOMPARE(SubstitutionReport::suggestedDay(calendar, start), monday);

        LessonChange lost = cancelled;
        lost.pairNumber = 5;
        const Report list = SubstitutionReport::forChanges(calendar, bells, {cancelled, moved, room, lost});
        QCOMPARE(list.rows.size(), 4);
        QCOMPARE(list.headers.last(), QString("Зауваження"));
        QCOMPARE(list.rows[2][5], QString("в ауд. 312 замість 201"));
        QVERIFY(list.rows[0].last().isEmpty() && list.rows[3].last().contains("вже немає"));
        QCOMPARE(SubstitutionReport::forChanges(calendar, bells, {cancelled}).headers.size(), 6);
        QVERIFY(SubstitutionReport::forChanges(calendar, bells, {}).rows.isEmpty());

        // У календарі скасованої пари немає, а перенесена зберігає мітку: повторний імпорт пересуває ту саму подію.
        const QDateTime now(QDate(2026, 9, 1), QTime(12, 0), QTimeZone::utc());
        const auto uids = [&](const StudyCalendar &source) {
            const QString text = QString::fromUtf8(QByteArray(ICalendar::build(source, {ViewMode::Group, 1, "КІ-106", 0}, monday, tuesday, bells,
                                                                               ICalendar::zone(), now).data).replace("\r\n ", ""));
            QStringList list = text.split("\r\n");
            list.removeIf([](const QString &line) { return !line.startsWith("UID:"); });
            std::sort(list.begin(), list.end());
            return list;
        };
        auto plain = uids(StudyCalendar(start, {}, db.getAllScheduleRecords(), {}));
        QCOMPARE(plain.size(), 3);
        plain.removeFirst();
        QCOMPARE(uids(calendar), plain);
        const auto result = ICalendar::build(calendar, {ViewMode::Group, 1, "КІ-106", 0}, monday, tuesday, bells, ICalendar::zone(), now);
        QCOMPARE(result.lessons, 2);
        QCOMPARE(result.changed, 2);
        const QString text = QString::fromUtf8(QByteArray(result.data).replace("\r\n ", ""));
        QVERIFY(text.contains("(перенесено)") && text.contains("Перенесено з 14.09.2026\\, 2 пара") && text.contains("DTSTART:20260915T103000Z"));
        QVERIFY(text.contains("LOCATION:ауд. 312") && text.contains("За розкладом: ауд. 201"));
    }
    void T133_weekByDates() {
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate start(2026, 9, 7), monday(2026, 9, 14), tuesday(2026, 9, 15), holiday(2026, 9, 16);
        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err) && db.addScheduleRecord(rec(1, 2, 2, 1, 2), err) && db.addScheduleRecord(rec(1, 1, 1, 1, 3, 2), err)
                && db.addScheduleRecord(rec(1, 1, 1, 3, 1), err));
        const auto change = [](int pair, int teacher, const QDate &date = QDate(), int newPair = 0, int room = 0) {
            LessonChange c;
            c.date = QDate(2026, 9, 14); c.pairNumber = pair; c.teacherId = teacher; c.newDate = date; c.newPair = newPair; c.classroomId = room;
            if (room > 0) c.roomNumber = "312";
            return c;
        };
        StudyCalendar calendar(start, {}, db.getAllScheduleRecords(), {{monday, 1, 1, 3, "Перший", "Третій"}}, {QDate(), {{holiday, holiday, "Свято"}}},
                               {change(2, 2), change(3, 1, tuesday, 4, 3)});
        const auto shown = [&calendar](const QDate &date, Entity entity, int id) {
            QStringList list;
            for (const auto &item : calendar.shownOn(date, entity, id)) {
                const auto &r = item.record;
                list << QString("%1%2 %3 %4 [%5] %6").arg(r.dropped ? "-" : "").arg(r.pairNumber).arg(r.teacherId).arg(r.roomNumber, r.note, r.noteDetails);
            }
            return list;
        };
        QCOMPARE(shown(monday, Entity::Group, 1), QStringList({"1 3 201 [заміна] заміна, за розкладом Марцюк О. В.", "-2 2 204 [скасовано] скасовано",
                                                               "-3 1 201 [перенесено] перенесено на 15.09.2026, 4 пара, ауд. 312"}));
        QCOMPARE(shown(tuesday, Entity::Group, 1), QStringList({"4 1 312 [перенесено, інша ауд.] перенесено з 14.09, 3 пара; за розкладом ауд. 201"}));
        QVERIFY(shown(monday, Entity::Group, 2).isEmpty());
        // Викладач бачить і пару, яку веде замість нього інший, а той - її ж як свою.
        QCOMPARE(shown(monday, Entity::Teacher, 1), QStringList({"-1 1 201 [заміна] цього дня веде Третій", "-3 1 201 [перенесено] перенесено на 15.09.2026, 4 пара, ауд. 312"}));
        QCOMPARE(shown(monday, Entity::Teacher, 3).size(), 1);
        QCOMPARE(shown(tuesday, Entity::Classroom, 3).size(), 1);
        QCOMPARE(shown(tuesday, Entity::Classroom, 1), QStringList());
        QCOMPARE(shown(holiday, Entity::Group, 1), QStringList());

        // Інша аудиторія того самого дня: у старій пара позначена, у новій звичайна.
        calendar.setChanges({change(1, 1, monday, 1, 3)});
        QCOMPARE(shown(monday, Entity::Classroom, 1).last(), QString("-1 1 201 [інша ауд.] цього дня в ауд. 312"));
        QVERIFY(!shown(monday, Entity::Classroom, 3).first().startsWith("-"));

        // Перенесення в той самий день.
        calendar.setChanges({change(2, 2, monday, 5)});
        QCOMPARE(shown(monday, Entity::Teacher, 2), QStringList({"5 2 204 [перенесено] перенесено з 2 пари", "-2 2 204 [перенесено] перенесено на 5 пару"}));

        // Картки, підказка й друк; дати й свято в заголовках.
        ScheduleGrid grid;
        const StudyBreaks breaks{QDate(), {{holiday, holiday, "Свято"}}};
        grid.setBells(db.getBellSchedule(), 5, {}, breaks);
        grid.setWeek(monday);
        QCOMPARE(grid.horizontalHeaderItem(0)->text(), QString("Понеділок, 14.09"));
        QCOMPARE(grid.horizontalHeaderItem(2)->text(), QString("Середа, 16.09") + QChar(kNewLine) + "Свято");
        QList<ScheduleRecord> records;
        for (const auto &item : calendar.shownOn(monday, Entity::Group, 1)) {
            records << item.record;
            records.last().id = static_cast<int>(records.size());
        }
        grid.showRecords(records, ViewMode::Group, ScheduleFilter(), false, 0);
        QCOMPARE(grid.recordIdsAt(4, 0), QVariantList({3}));
        QVERIFY(grid.recordLabelsAt(4, 0).first().endsWith("| перенесено з 2 пари"));
        QCOMPARE(cardTag(records[2]), QString("перенесено"));
        const QString page = ScheduleHtml::page("Група", "Тиждень", db.getBellSchedule(), records, ViewMode::Group, 5, {}, ScheduleGrid::dayTitles(monday, 5, breaks));
        QVERIFY(page.contains("Понеділок, 14.09") && page.contains("перенесено на 5 пару") && page.contains("Свято"));
        QCOMPARE(page.count("<s>"), 1);
        QCOMPARE(page.count("bgcolor='#eeeeee'"), 1);
        QVERIFY(!page.contains("Чис. -"));
        grid.setWeek(QDate());
        QVERIFY(!grid.horizontalHeaderItem(0)->text().contains("14.09"));
    }
    void T134_actualLoad() {
        QString err;
        QVERIFY(db.saveTeacher(0, "Третій Т. Т.", QString(), err));
        const QDate start(2026, 9, 7), monday(2026, 9, 14);
        QVERIFY(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err));  // потік щопонеділка
        QVERIFY(db.addScheduleRecord(rec(1, 2, 2, 1, 2, 1), err));    // чисельник
        const auto hours = ScheduleAnalyzer::pairHours({BellItem{1, "08:00", "09:30"}, BellItem{2, "10:00", "12:00"}, BellItem{3, "13:00", "14:00"}});
        const auto text = [&](const StudyCalendar &calendar, const QDate &from, const QDate &to) {
            QStringList list;
            const auto loads = calendar.actualLoad(from, to, hours);
            for (auto it = loads.cbegin(); it != loads.cend(); ++it)
                list << QString("%1: %2 (%3) / %4 (%5)").arg(it.key()).arg(it->lessons).arg(it->hours).arg(it->plannedLessons).arg(it->plannedHours);
            return list;
        };
        const auto schedule = db.getAllScheduleRecords();
        const QDate end(2026, 10, 4);  // чотири понеділки
        QCOMPARE(text(StudyCalendar(start, {}, schedule, {}), start, end), QStringList({"1: 4 (6) / 4 (6)", "2: 2 (4) / 2 (4)"}));
        QVERIFY(text(StudyCalendar(start, {}, schedule, {}), start.addDays(-14), start.addDays(-1)).isEmpty());

        // Заміна додає години замінникові, скасована пара - нікому, перенесена рахується за новим часом і датою, свято прибирає пару звідусіль.
        LessonChange cancelled, moved;
        cancelled.date = start; cancelled.pairNumber = 2; cancelled.teacherId = 2;
        moved.date = QDate(2026, 9, 21); moved.pairNumber = 2; moved.teacherId = 2; moved.newDate = QDate(2026, 10, 6); moved.newPair = 3;
        const QDate holiday(2026, 9, 28);
        const StudyCalendar calendar(start, {}, schedule, {{monday, 1, 1, 3, "Перший", "Третій"}}, {QDate(), {{holiday, holiday, "Свято"}}}, {cancelled, moved});
        QCOMPARE(text(calendar, start, end), QStringList({"1: 2 (3) / 3 (4.5)", "2: 0 (0) / 2 (4)", "3: 1 (1.5) / 0 (0)"}));
        QCOMPARE(text(calendar, QDate(2026, 10, 6), QDate(2026, 10, 6)), QStringList({"2: 1 (1) / 0 (0)"}));
    }
    void T135_wishLevels() {
        QString err;
        // Пара, позначена суворіше за весь день, і та сама позначка двічі.
        const TeacherWishes wishes{{{1, 2}, {3, 0}}, {{1, 0}, {2, 1}, {3, 4}}};
        QCOMPARE(wishes.at(1, 2), WishLevel::Busy);
        QCOMPARE(wishes.at(1, 5), WishLevel::Unwanted);
        QCOMPARE(wishes.at(3, 4), WishLevel::Busy);
        QCOMPARE(wishes.at(2, 2), WishLevel::None);
        QVERIFY2(db.saveTeacherWishes(1, wishes, err), qPrintable(err));
        QVERIFY(db.getTeacherWishes(1) == wishes);

        QVERIFY(db.addScheduleRecord(rec(1, 1, 1, 1, 2), err) && db.addScheduleRecord(rec(1, 1, 1, 1, 3), err) && db.addScheduleRecord(rec(1, 1, 1, 2, 2), err)
                && db.addScheduleRecord(rec(1, 1, 1, 3, 4), err));
        QList<WishLevel> levels;
        for (const auto &r : db.getScheduleForGroup(1)) levels << r.wish;
        QCOMPARE(levels, QList<WishLevel>({WishLevel::Busy, WishLevel::Unwanted, WishLevel::None, WishLevel::Busy}));
        const auto found = ScheduleAnalyzer::findConflicts(db.getAllScheduleRecords(), db.getBellSchedule());
        QCOMPARE(found.size(), 3);
        QVERIFY(found[0].description.contains("не може вести") && found[1].description.contains("якщо можна"));

        // База 1.16.0 рівнів не має: позначений у ній час лишається тим, коли викладач не може.
        QSqlQuery q(QSqlDatabase::database());
        for (const QString &sql : {"DROP TABLE teacher_busy_times", "DROP TABLE lesson_changes",
                                   "CREATE TABLE teacher_busy_times (teacher_id INTEGER NOT NULL, day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6), "
                                   "pair_number INTEGER NOT NULL CHECK(pair_number >= 0), PRIMARY KEY(teacher_id, day_of_week, pair_number), "
                                   "FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE)",
                                   "INSERT INTO teacher_busy_times VALUES (1, 1, 0), (2, 5, 3)"})
            QVERIFY2(q.exec(sql), qPrintable(q.lastError().text() + sql));
        q.finish();
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_path));
        db.clearReadError();
        QVERIFY(db.getTeacherWishes(1) == (TeacherWishes{{{1, 0}}, {}}));
        QVERIFY2(db.saveTeacherWishes(2, {{{5, 3}}, {{5, 4}}}, err), qPrintable(err));
        QVERIFY(db.getTeacherWishes(2) == (TeacherWishes{{{5, 3}}, {{5, 4}}}));
        QVERIFY(db.getLessonChanges().isEmpty() && db.readError().isEmpty());
        // Запис попередньої версії програми, яка про рівні не знає.
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("INSERT INTO teacher_busy_times (teacher_id, day_of_week, pair_number) VALUES (2, 1, 1)"));
        QCOMPARE(db.getTeacherWishes(2).at(1, 1), WishLevel::Busy);
    }
    void T136_generatorKeepsWishesAndTeacherLimit() {
        QString err;
        // 10 пар на тиждень у двох груп, один викладач: разом 20 з 25 можливих.
        QVERIFY(db.savePlanItem(planItem({1}, 1, 1, 20), err) && db.savePlanItem(planItem({2}, 2, 1, 20), err));
        GeneratorInput input = generatorInput();
        input.maxTeacherPairsPerDay = 4;
        for (quint32 seed = 1; seed <= 3; ++seed) {
            input.seed = seed;
            const auto result = ScheduleGenerator(input).run();
            QCOMPARE(scheduleProblem(input, result), QString());
            QVERIFY(result.unplaced.isEmpty());
        }
        // По три пари на день уміщається лише 15.
        input.maxTeacherPairsPerDay = 3;
        auto result = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, result), QString());
        double missing = 0;
        for (const auto &entry : result.unplaced) {
            missing += entry.pairsPerWeek;
            QCOMPARE(entry.reason, QString("у вільні дні викладача вже досягнуто найбільшої кількості пар на день (3)"));
        }
        QCOMPARE(missing, 5.0);

        // Наявні пари теж рахуються: у понеділок місця вже немає.
        QVERIFY(db.addScheduleRecord(rec(3, 1, 1, 1, 1), err) && db.addScheduleRecord(rec(3, 1, 1, 1, 2), err) && db.addScheduleRecord(rec(3, 1, 1, 1, 3), err));
        input = generatorInput();
        input.maxTeacherPairsPerDay = 3;
        result = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, result), QString());
        QVERIFY(std::none_of(result.lessons.cbegin(), result.lessons.cend(), [](const ScheduleRecord &r) { return r.dayOfWeek == 1; }));

        // Небажаний час вільний, коли іншого досить із запасом, і займається, коли без нього не вийде; «не може» - ніколи.
        QVERIFY(db.deletePlanItem(2, err) && db.saveTeacherWishes(1, {{{2, 0}}, {{3, 0}, {4, 1}}}, err));
        input = generatorInput();
        input.plan.first().pairsPerTwoWeeks = 14;
        result = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, result), QString());
        QVERIFY(result.unplaced.isEmpty());
        QCOMPARE(scheduleQuality(result).unwantedPairs, 0.0);
        input.plan.first().pairsPerTwoWeeks = 20;
        input.wishes[1] = {{{2, 0}, {4, 0}, {5, 0}}, {{3, 0}}};
        input.maxPairsPerDay = 5;
        result = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, result), QString());
        QCOMPARE(result.placedPairs, 7.0);  // дві вільні пари понеділка й п'ять небажаних середи
        QCOMPARE(scheduleQuality(result).unwantedPairs, 5.0);
    }
    void T137_scheduleQuality() {
        const auto lesson = [this](int group, int teacher, int pair, int week, WishLevel wish) {
            ScheduleRecord r = rec(group, teacher, teacher, 1, pair, week);
            r.wish = wish;
            return r;
        };
        GeneratorResult result;
        // Потік рахується викладачеві один раз; пара через тиждень важить половину.
        result.kept = {lesson(1, 1, 1, 0, WishLevel::Unwanted), lesson(2, 1, 1, 0, WishLevel::Unwanted)};
        result.lessons = {lesson(1, 1, 3, 1, WishLevel::Unwanted), lesson(2, 2, 2, 0, WishLevel::Busy)};
        const ScheduleQuality quality = scheduleQuality(result);
        QCOMPARE(quality.unwantedPairs, 1.5);
        QCOMPARE(quality.groupWindows, 0.5);
        QCOMPARE(quality.teacherWindows, 0.5);
        const ScheduleQuality empty = scheduleQuality(GeneratorResult());
        QCOMPARE(empty.unwantedPairs + empty.groupWindows + empty.teacherWindows, 0.0);
    }
    void T138_userGuideOpensInProgram() {
        GuideBrowser guide;
        guide.resize(820, 600);
        guide.show();

        int sections = 0, images = 0;
        for (QTextBlock block = guide.document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextCharFormat format = it.fragment().charFormat();
                const QUrl link(format.anchorHref());
                if (link.scheme().isEmpty() && link.hasFragment()) {
                    ++sections;
                    QVERIFY2(guide.showSection(link.fragment(QUrl::FullyDecoded)), qPrintable(format.anchorHref()));
                } else if (format.isAnchor()) {
                    QCOMPARE(link.scheme(), QString("https"));
                }
                if (format.isImageFormat()) {
                    ++images;
                    const QString name = format.toImageFormat().name();
                    const auto image = guide.document()->resource(QTextDocument::ImageResource, QUrl(name)).value<QImage>();
                    QVERIFY2(!image.isNull() && image.deviceIndependentSize().width() <= guide.viewport()->width(), qPrintable(name));
                }
            }
        }
        QCOMPARE(sections, 9);
        // Встановлення описано лише на GitHub: тут програма вже є.
        QVERIFY(!guide.showSection("встановлення"));
        QVERIFY(!guide.toPlainText().contains("Windows.exe") && !guide.toPlainText().contains("<!--"));
        QCOMPARE(images, 4);
        QCOMPARE(guide.horizontalScrollBar()->maximum(), 0);
        QVERIFY(!guide.showSection("немає-такого-розділу"));

        // Клацання мишею по змісту веде туди ж.
        const QTextCursor link = guide.document()->find("Перші налаштування");
        const QString anchor = QUrl(link.charFormat().anchorHref()).fragment(QUrl::FullyDecoded);
        QVERIFY(!anchor.isEmpty() && guide.showSection(anchor));
        const int position = guide.verticalScrollBar()->value();
        QVERIFY(position > 0);
        guide.verticalScrollBar()->setValue(0);
        QTest::mouseClick(guide.viewport(), Qt::LeftButton, {}, guide.cursorRect(link).center() - QPoint(5, 0));
        QCOMPARE(guide.verticalScrollBar()->value(), position);
    }

    void T139_scheduleInExcel() {
        QString err;
        ScheduleRecord stream = rec(1, 1, 1, 1, 1), odd = rec(1, 2, 2, 2, 1, 1), even = rec(1, 3, 3, 2, 1, 2), formula = rec(1, 1, 1, 3, 2), many = rec(1, 1, 1, 6, 2);
        for (auto *r : {&stream, &odd, &even, &formula, &many}) {
            r->subjectName = "Бази даних"; r->teacherName = "Геник М. С."; r->roomNumber = "204"; r->groupName = "КІ-106"; r->groupNames = QStringList{"КІ-106"}; r->colorHex = "#2196F3";
        }
        stream.groupNames = QStringList{"КІ-106", "КН-223"};
        formula.subjectName = "=1+1";
        ScheduleXlsx::Book book;
        book.bells = db.getBellSchedule();
        book.days = 6;
        book.saturdays = {QDate(2026, 9, 15), QDate(2026, 11, 29)};
        const QList<ScheduleRecord> records = {stream, odd, even, formula, many};
        // Назви аркушів, які Excel не приймає: заборонені знаки, повтори, зайві назви «Дані», понад 31 знак.
        const QString longName = QString("Г").repeated(40);
        for (const QString &name : {QString("КІ/106"), QString("кі:106"), QString("дані"), longName, longName}) book.sheets << ScheduleXlsx::Sheet{name, "=Група", "Усі тижні", records};
        book.data = ScheduleImporter::toRows(records);
        book.filter.teacherId = 2;
        const QString path = m_dir.filePath("schedule.xlsx");
        QVERIFY2(ScheduleXlsx::save(book, path, err), qPrintable(err));

        QXlsx::Document doc(path);
        QVERIFY(doc.load());
        const QString cut = longName.left(31);
        QCOMPARE(doc.sheetNames(), QStringList({"КІ_106", "кі_106 (2)", "дані (2)", cut, cut.left(27) + " (2)", "Дані"}));
        QVERIFY(doc.selectSheet("КІ_106"));
        const auto text = [&doc](int row, int column) { return doc.read(row, column).toString().replace(QChar(QChar::Nbsp), QChar(' ')); };
        QCOMPARE(text(1, 1), QString("=Група"));
        QCOMPARE(text(3, 7), QString("Субота (15.09 - 29.11)"));
        QCOMPARE(text(4, 2), QString("Бази даних\nГеник М. С.\nауд. 204\nПотік: КІ-106, КН-223"));
        // Чисельник і знаменник у різних рядках, решта клітинок пари об'єднані на обидва.
        QVERIFY(text(4, 3).startsWith("чис.\n") && text(5, 3).startsWith("знам.\n"));
        QVERIFY(doc.currentWorksheet()->mergedCells().contains(QXlsx::CellRange("B4:B5")));
        QVERIFY(text(6, 1).startsWith("2 пара") && text(6, 4).startsWith("=1+1\n"));
        QVERIFY(!doc.cellAt(6, 4)->hasFormula());
        // Пара, яка не підходить до фільтра, сіра, інша має відтінок предмета.
        const auto fill = [&doc](int row, int column) { return doc.cellAt(row, column)->format().patternBackgroundColor().name(); };
        QCOMPARE(fill(4, 2), QString("#eeeeee"));
        QCOMPARE(fill(4, 3), ThemePalette::mix(Qt::white, QColor("#2196F3"), 0.18).name());

        // Файл імпортується назад, а розклад друкується на одному аркуші A4.
        QCOMPARE(TableFile::readSheet(path, "Дані", err), book.data);
        const QByteArray grid = sheetXml(path, 1), list = sheetXml(path, 6);
        QVERIFY(grid.contains("fitToHeight=\"1\" orientation=\"landscape\"") && grid.contains("topLeftCell=\"B4\"") && grid.contains("state=\"frozen\""));
        QVERIFY(list.contains("fitToHeight=\"0\"") && list.contains("<autoFilter ref=\"A1:J6\"/>"));
        QVERIFY(list.indexOf("<sheetPr>") < list.indexOf("<dimension") && list.indexOf("</sheetData>") < list.indexOf("<autoFilter") && list.indexOf("<autoFilter") < list.indexOf("<pageMargins"));

        // Високий розклад краще вміщається на книжкову сторінку.
        book.sheets = {{"Щільний", "Щільний", "", {}}};
        for (int pair = 1; pair <= 5; ++pair) {
            for (int week = 1; week <= 4; ++week) {
                book.sheets[0].records << rec(1, week, week, 1, pair, week);
                book.sheets[0].records.last().subjectName = "Об'єктно-орієнтоване програмування та проєктування";
            }
        }
        QVERIFY2(ScheduleXlsx::save(book, path, err), qPrintable(err));
        QVERIFY(sheetXml(path, 1).contains("orientation=\"portrait\""));
        // Назва займає три рядки, бо переноситься за словами; разом із тижнем, викладачем і аудиторією їх шість.
        QXlsx::Document dense(path);
        QVERIFY(dense.selectSheet("Щільний"));
        QVERIFY2(dense.rowHeight(4) >= 96, qPrintable(QString::number(dense.rowHeight(4))));
        QVERIFY(!ScheduleXlsx::save(book, m_dir.filePath("немає/розклад.xlsx"), err));
        QVERIFY(!err.isEmpty());
    }

    // Переклад готовий до випуску: є кожен рядок коду, збігаються %1, %2, і ніде не лишилося української.
    void T140_translationIsComplete() {
        QFile file(QString(SOURCE_DIR) + "/translations/clashless_en.ts");
        QVERIFY(file.open(QIODevice::ReadOnly));
        static const QRegularExpression placeholder("%\\d"), ukrainian("[\\x{0400}-\\x{04FF}«»]");
        const auto placeholders = [](const QString &text) {
            QStringList found;
            for (auto it = placeholder.globalMatch(text); it.hasNext();) found << it.next().captured();
            found.sort();
            return found;
        };
        QStringList sources;
        QXmlStreamReader xml(&file);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement) continue;
            if (xml.name() == QLatin1String("source")) {
                sources << xml.readElementText();
            } else if (xml.name() == QLatin1String("translation")) {
                QVERIFY2(!xml.attributes().hasAttribute("type"), qPrintable(sources.last()));
                const QString text = xml.readElementText();
                QVERIFY2(!text.isEmpty() && placeholders(text) == placeholders(sources.last()), qPrintable(sources.last()));
                QVERIFY2(!text.contains(ukrainian) || text == "Language (Мова)", qPrintable(text));
            }
        }
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));

        // Новий рядок коду, для якого не запустили update_translations.
        static const QRegularExpression call("Lang::tr\\(\\s*((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*)+)"), literal("\"((?:[^\"\\\\]|\\\\.)*)\"");
        int calls = 0;
        const QDir dir(SOURCE_DIR);
        for (const QString &name : dir.entryList({"*.cpp", "*.h"}, QDir::Files)) {
            const QString code = QString::fromUtf8(readAll(dir.filePath(name)));
            for (auto it = call.globalMatch(code); it.hasNext(); ++calls) {
                // Довгий рядок поділено в коді на частини.
                QString text;
                for (auto part = literal.globalMatch(it.next().captured(1)); part.hasNext();) text += part.next().captured(1);
                text.replace("\\n", "\n").replace("\\\"", "\"");
                QVERIFY2(sources.contains(text), qPrintable(name + ": " + text));
            }
        }
        QVERIFY2(calls > 800, qPrintable(QString::number(calls)));
    }

    void T141_languageForStart() {
        const QLocale ukrainian(QLocale::Ukrainian, QLocale::Ukraine), british(QLocale::English, QLocale::UnitedKingdom);
        QCOMPARE(Lang::initial("", false, british), QString("en"));
        QCOMPARE(Lang::initial("", false, ukrainian), QString("uk"));
        // Англійська Windows в Україні. Qt 6.5 такої пари мови й країни не знає і підставляє іншу країну.
        const QLocale englishInUkraine(QLocale::English, QLocale::Ukraine);
        if (englishInUkraine.territory() == QLocale::Ukraine) QCOMPARE(Lang::initial("", false, englishInUkraine), QString("uk"));
        // Після оновлення з версії, де була лише українська, мова не змінюється сама.
        QCOMPARE(Lang::initial("", true, british), QString("uk"));
        QCOMPARE(Lang::initial("en", true, ukrainian), QString("en"));
        QCOMPARE(Lang::initial("uk", false, british), QString("uk"));
        QCOMPARE(Lang::initial("xx", false, british), QString("en"));

        const UkrainianAgain restore;
        QCOMPARE(Lang::tr("Понеділок"), QString("Понеділок"));
        Lang::use("en");
        QCOMPARE(Lang::tr("Понеділок"), QString("Monday"));
        QCOMPARE(QLocale().dayName(1), QString("Monday"));
        Lang::use("uk");
        QCOMPARE(Lang::tr("Понеділок"), QString("Понеділок"));
    }

    // Файл, збережений однією мовою, імпортується, коли вибрано іншу.
    void T142_filesMoveBetweenLanguages() {
        const UkrainianAgain restore;
        QString err;
        QList<ScheduleRecord> lessons;
        for (int day = 1; day <= 6; ++day) lessons << rec(1, 1, 1, day, 1, day % 5);
        lessons[1].subgroup = 2;
        lessons[2].pinned = true;
        for (int i = 0; i < 4; ++i) lessons[i].lessonType = LessonTypes[i];
        for (auto &r : lessons) {
            r.groupName = "G-1"; r.groupNames = QStringList{"G-1"}; r.subjectName = "S"; r.teacherName = "T"; r.roomNumber = "R";
        }
        PlanItem item;
        item.groupIds = {1, 2}; item.groupNames = QStringList{"КІ-106", "КН-223"}; item.subjectName = "Бази даних"; item.teacherName = "Геник М. С.";
        item.pairsPerTwoWeeks = 3; item.subgroup = 1; item.lessonType = LessonType::Seminar; item.roomType = RoomType::Computer;

        for (const auto &[from, to] : {std::pair("uk", "en"), std::pair("en", "uk"), std::pair("en", "en")}) {
            Lang::use(from);
            ScheduleXlsx::Book book;
            book.bells = db.getBellSchedule();
            book.sheets << ScheduleXlsx::Sheet{"Data", "G-1", "", lessons} << ScheduleXlsx::Sheet{"Дані", "G-2", "", lessons};
            book.data = ScheduleImporter::toRows(lessons);
            const QString path = m_dir.filePath(QString("from-%1.xlsx").arg(from)), plan = m_dir.filePath(QString("plan-%1.csv").arg(from));
            QVERIFY2(ScheduleXlsx::save(book, path, err), qPrintable(err));
            QVERIFY2(TableFile::write(plan, Curriculum::toRows({item}), err), qPrintable(err));

            Lang::use(to);
            const auto rows = ScheduleImporter::parse(TableFile::readSheet(path, "Дані", err));
            QCOMPARE(rows.size(), lessons.size());
            for (int i = 0; i < rows.size(); ++i) {
                QVERIFY2(rows[i].error.isEmpty(), qPrintable(rows[i].error));
                const auto &a = rows[i].record, &b = lessons[i];
                QVERIFY(a.dayOfWeek == b.dayOfWeek && a.pairNumber == b.pairNumber && a.weekType == b.weekType && a.subgroup == b.subgroup && a.pinned == b.pinned && a.lessonType == b.lessonType);
            }
            const auto parsed = Curriculum::parse(TableFile::read(plan, err));
            QCOMPARE(parsed.size(), 1);
            QVERIFY2(parsed[0].error.isEmpty(), qPrintable(parsed[0].error));
            QVERIFY(parsed[0].pairsPerTwoWeeks == 3 && parsed[0].subgroup == 1 && parsed[0].subject == "Бази даних");
            QVERIFY(parsed[0].lessonType == LessonType::Seminar && parsed[0].roomType == RoomType::Computer);
        }
    }

    // У файлах, збережених англійською, українською лишаються тільки дані користувача.
    void T143_exportInEnglish() {
        const UkrainianAgain restore;
        Lang::use("en");
        QString err;
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_dir.filePath("export.db")));
        addSamples();
        QVERIFY2(db.saveLesson(rec(1, 1, 1, 1, 1), {1, 2}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(1, 2, 2, 2, 2, 1), {1}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(1, 1, 1, 3, 2), {1}, {}, err), qPrintable(err));
        QVERIFY2(db.saveLesson(rec(1, 1, 1, 6, 3), {1}, {}, err), qPrintable(err));
        const QDate monday(2026, 9, 7);
        QVERIFY2(db.changeSubstitutions({Substitution{monday, 1, 1, 2, {}, {}}}, {}, err), qPrintable(err));
        QVERIFY2(db.setLessonType(db.getAllScheduleRecords().first(), LessonType::Lecture, err), qPrintable(err));
        QVERIFY2(db.saveLessonChanges({LessonChange{monday.addDays(1), 2, 2, {}, 0, 0, {}, {}, 0},
                                       LessonChange{monday.addDays(2), 2, 1, monday, 4, 0, {}, {}, 0}}, {}, err), qPrintable(err));
        const auto records = db.getAllScheduleRecords();
        const auto bells = db.getBellSchedule();
        const SaturdayPeriod saturdays{monday, monday.addDays(30)};
        const StudyCalendar calendar(monday, saturdays, records, db.getSubstitutions(), {}, db.getLessonChanges());

        QStringList texts{ScheduleHtml::page("Title", "Subtitle", bells, records, ViewMode::Group, 6, saturdays)};
        ScheduleSite::Page page{"Title", monday, bells, 6, saturdays, {}};
        for (const auto &group : db.getGroups()) page.groups << ScheduleSite::Group{group, db.getScheduleForGroup(group.id)};
        texts << ScheduleSite::html(page, calendar);
        const auto ics = ICalendar::build(calendar, {ViewMode::Group, 1, "CS-106", 0}, monday, monday.addDays(20), bells, ICalendar::zone(), QDateTime::currentDateTimeUtc());
        QVERIFY(ics.lessons > 0 && ics.substitutions > 0 && ics.changed > 0);
        // Довгі рядки цього формату перенесено.
        texts << QString::fromUtf8(ics.data).remove("\r\n ");
        for (int day = 0; day < 2; ++day) texts << SubstitutionReport::forDay(calendar, bells, monday.addDays(day)).html();
        texts << SubstitutionReport::forList(calendar, bells, db.getSubstitutions()).html() << SubstitutionReport::forChanges(calendar, bells, db.getLessonChanges()).html();
        for (const auto &row : ScheduleImporter::toRows(records)) texts << row.join("|");
        for (const QString &text : std::as_const(texts)) {
            QVERIFY(!text.isEmpty());
            QVERIFY2(!hasUkrainian(text), qPrintable(text.mid(qMax(0, int(text.indexOf(ukrainianLetter())) - 60), 120)));
        }
        QVERIFY(texts.at(1).contains("<html lang=\"en\">"));
    }

    void T144_englishUserGuide() {
        const UkrainianAgain restore;
        Lang::use("en");
        GuideBrowser guide;
        guide.resize(820, 600);
        guide.show();
        int sections = 0, images = 0;
        for (QTextBlock block = guide.document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextCharFormat format = it.fragment().charFormat();
                const QUrl link(format.anchorHref());
                if (link.scheme().isEmpty() && link.hasFragment()) {
                    ++sections;
                    QVERIFY2(guide.showSection(link.fragment(QUrl::FullyDecoded)), qPrintable(format.anchorHref()));
                }
                if (format.isImageFormat()) {
                    ++images;
                    const QString name = format.toImageFormat().name();
                    QVERIFY2(name.endsWith("-en.png"), qPrintable(name));
                    QVERIFY2(!guide.document()->resource(QTextDocument::ImageResource, QUrl(name)).value<QImage>().isNull(), qPrintable(name));
                }
            }
        }
        QCOMPARE(sections, 9);
        QCOMPARE(images, 4);
        QVERIFY(!guide.showSection("installation"));
        const QString text = guide.toPlainText().remove("Language (Мова)");
        QVERIFY(!hasUkrainian(text) && !text.contains("Windows.exe") && !text.contains("<!--"));
    }

    void T145_updateCheckHasFallback() {
        struct Reply { int status; QByteArray body; };
        Reply file, api;
        QStringList requests;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QString root = QString("http://127.0.0.1:%1/").arg(server.serverPort());
        connect(&server, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const QString path = QString::fromLatin1(socket->readAll()).section(' ', 1, 1);
                requests << path;
                const Reply &reply = path == "/update.json" ? file : api;
                socket->write("HTTP/1.1 " + QByteArray::number(reply.status) + " Status\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(reply.body.size()) + "\r\n\r\n" + reply.body);
                socket->disconnectFromHost();
            });
        });

        const QString previousVersion = QCoreApplication::applicationVersion();
        QCoreApplication::setApplicationVersion("1.9.1");
        const QStringList fileOnly = {"/update.json"}, both = {"/update.json", "/api"};
        const Reply older{200, releaseJson("1.9.1", root, "installer")}, newer{200, releaseJson("1.10.0", root, "installer")};
        const Reply missing{404, "Not Found"}, damaged{200, "<html>"}, limited{403, "{}"};
        using State = Updater::State;
        struct Case { Reply file, api; State state; QStringList requests; QString error; };
        const QString limitError = Lang::tr("GitHub тимчасово обмежив кількість перевірок. Спробуйте за годину.");
        for (const Case &c : {Case{newer, limited, State::Available, fileOnly, QString()},
                              Case{older, limited, State::Latest, fileOnly, QString()},
                              Case{missing, newer, State::Available, both, QString()},
                              Case{damaged, newer, State::Available, both, QString()},
                              Case{missing, older, State::Latest, both, QString()},
                              Case{missing, limited, State::Idle, both, limitError}}) {
            file = c.file;
            api = c.api;
            requests.clear();
            Updater updater({QUrl(root + "update.json"), root, QUrl(root + "api")}, m_dir.filePath("fallback"));
            QList<State> states;
            connect(&updater, &Updater::changed, this, [&] { states << updater.state(); });
            updater.check();
            QTRY_VERIFY(updater.state() != State::Checking);
            // Про другий запит вікно не дізнається: перевірка для нього одна.
            QCOMPARE(states, (QList<State>{State::Checking, c.state}));
            QCOMPARE(requests, c.requests);
            QCOMPARE(updater.error(), c.error);
        }

        // Без інтернету другого запиту немає.
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost));
        const QUrl nowhere(QString("http://127.0.0.1:%1/update.json").arg(closed.serverPort()));
        closed.close();
        requests.clear();
        Updater updater({nowhere, root, QUrl(root + "api")}, m_dir.filePath("fallback"));
        updater.check();
        QTRY_COMPARE_WITH_TIMEOUT(updater.state(), State::Idle, 15000);
        QVERIFY(!updater.error().isEmpty());
        QVERIFY(requests.isEmpty());
        QCoreApplication::setApplicationVersion(previousVersion);
    }

    void T146_updateFileMatchesInstaller() {
        // Той самий сценарій, який CPack запускає після збирання інсталятора.
        const QString dir = m_dir.filePath("package");
        QVERIFY(QDir().mkpath(dir));
        const auto write = [&](const QString &name, const QByteArray &data) {
            QFile f(dir + "/" + name);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        QVERIFY(write("Clashless-1.10.0-Windows.exe", "installer") && write("Clashless-1.10.0-Windows.zip", "archive"));
        const auto run = [&](const QString &package) {
            QFile::remove(dir + "/update.json");
            return QProcess::execute(CMAKE_PROGRAM, {"-DCPACK_PACKAGE_VERSION=1.10.0", "-DCPACK_PACKAGE_DIRECTORY=" + dir,
                                                     "-DCPACK_PACKAGE_FILES=" + dir + "/" + package, "-P", SOURCE_DIR "/cmake/UpdateInfo.cmake"});
        };
        QCOMPARE(run("Clashless-1.10.0-Windows.zip"), 0);
        QVERIFY(!QFile::exists(dir + "/update.json"));
        QCOMPARE(run("Clashless-1.10.0-Windows.exe"), 0);

        ReleaseInfo release;
        QCOMPARE(UpdatePolicy::parseRelease(readAll(dir + "/update.json"), QVersionNumber(1, 9, 1), "https://github.com/", release),
                 UpdatePolicy::Answer::Newer);
        QCOMPARE(release.installer, QUrl("https://github.com/OJDrey/Clashless/releases/download/v1.10.0/Clashless-1.10.0-Windows.exe"));
        QCOMPARE(release.size, 9);
        QCOMPARE(release.sha256, QCryptographicHash::hash("installer", QCryptographicHash::Sha256).toHex());
    }

    void T147_newDatabaseWaitsForSetup() {
        QVERIFY(!db.needsSetup());  // у ній уже є дані
        db.closeDatabase();
        const QString path = m_dir.filePath("new.db");
        QVERIFY(db.connectToDatabase(path));
        QVERIFY(db.isEmpty() && db.needsSetup());
        QCOMPARE(db.getBellSchedule().size(), 5);

        // Програму закрили, не завершивши майстра.
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(path));
        QVERIFY(db.needsSetup());

        // Вибрано порожню базу: вона такою й лишається, а майстер більше не з'являється.
        QString err;
        QVERIFY2(db.startOver([] { return true; }, err), qPrintable(err));
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(path));
        QVERIFY(db.isEmpty() && !db.needsSetup());

        // База попередньої версії: позначки в ній немає, навіть якщо всі записи видалено.
        db.closeDatabase();
        QVERIFY(db.connectToDatabase(m_dir.filePath("previous.db")));
        QVERIFY(QSqlQuery(QSqlDatabase::database()).exec("DELETE FROM settings;"));
        QVERIFY(db.isEmpty() && !db.needsSetup());
    }

    void T148_demoData() {
        const UkrainianAgain restore;
        for (const QString &code : Lang::codes()) {
            Lang::use(code);
            QString err;
            QVERIFY2(db.startOver([&err] { return DemoData::fill(err); }, err), qPrintable(err));
            QVERIFY(!db.needsSetup());
            QCOMPARE(db.getGroups().size(), 4);
            QString names;
            for (const auto &g : db.getGroups()) names += g.name;
            for (const auto &t : db.getTeachers()) names += t.name + t.department;
            for (const auto &s : db.getSubjects()) names += s.name;
            QCOMPARE(hasUkrainian(names), code == "uk");

            // Розклад, на якому показують програму, не має ні накладок, ні вікон, ні замалих аудиторій.
            const auto records = db.getAllScheduleRecords();
            const auto conflicts = ScheduleAnalyzer::findConflicts(records, db.getBellSchedule());
            QVERIFY2(conflicts.isEmpty(), conflicts.isEmpty() ? "" : qPrintable(conflicts.first().description));
            for (const auto &g : db.getGroups()) QCOMPARE(ScheduleAnalyzer::findWindows(db.getScheduleForGroup(g.id), 0).size(), 0);
            for (const auto &r : ScheduleAnalyzer::mergeStreams(records)) {
                QVERIFY2(r.students > 0 && r.students <= r.roomCapacity, qPrintable(r.subjectName + " " + r.roomNumber));
                QVERIFY(r.wish == WishLevel::None);
            }
            // Є що показати: потік, підгрупи, чисельник і знаменник.
            QVERIFY(std::any_of(records.cbegin(), records.cend(), [](const auto &r) { return r.groupNames.size() > 1; }));
            QVERIFY(std::any_of(records.cbegin(), records.cend(), [](const auto &r) { return r.subgroup > 0; }));
            QCOMPARE(ScheduleAnalyzer::cycleLength(records), 2);

            // План трьох груп уже виконано, а для четвертої складання знаходить місце кожній парі.
            GeneratorInput input = generatorInput();
            const auto placed = Curriculum::cover(input.plan, input.schedule).placed;
            int waiting = 0;
            for (const auto &item : std::as_const(input.plan)) {
                if (placed.value(item.id) >= Curriculum::neededPerFourWeeks(item)) continue;
                ++waiting;
                QCOMPARE(item.groupNames, QStringList{code == "uk" ? "КН-124" : "SE-124"});
            }
            QCOMPARE(waiting, 5);
            const auto result = ScheduleGenerator(input).run();
            QVERIFY2(result.unplaced.isEmpty(), result.unplaced.isEmpty() ? "" : qPrintable(result.unplaced.first().reason));
            QCOMPARE(scheduleProblem(input, result), QString());
        }
    }

    void T149_startOverKeepsDataOnFailure() {
        QString err, copy, second;
        {
            const UndoStep step("Пара");
            QVERIFY2(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err), qPrintable(err));
        }
        QVERIFY(WeekCycle::saveSemester(QDate(2026, 9, 14), QDate(2026, 12, 20)));
        QVERIFY(db.saveSaturday(true));
        QVERIFY2(db.updateBellSchedule({{1, "09:00", "10:20"}}, err), qPrintable(err));
        TeacherWishes wishes;
        wishes.busy = {{2, 3}};
        QVERIFY2(db.saveTeacherWishes(1, wishes, err), qPrintable(err));
        const QString folder = m_dir.filePath("reset/backups");
        QVERIFY2(AutoBackup::saveBeforeReset(folder, copy, err), qPrintable(err));
        QVERIFY2(AutoBackup::saveBeforeReset(folder, second, err), qPrintable(err));
        QVERIFY(copy != second && QFile::exists(copy) && QFile::exists(second));
        QVERIFY(AutoBackup::copies(folder).isEmpty());  // щоденні копії їх не витісняють

        // Збій посередині нічого не змінює.
        QVERIFY(!db.startOver([&err] { DemoData::fill(err); err = "збій"; return false; }, err));
        QCOMPARE(err, QString("збій"));
        const auto unchanged = [&] {
            QCOMPARE(db.getGroups().size(), 3);
            QCOMPARE(db.getAllScheduleRecords().size(), 1);
            QCOMPARE(db.getBellSchedule().size(), 1);
            QCOMPARE(WeekCycle::semesterStart(), QDate(2026, 9, 14));
            QCOMPARE(db.studyDays(), 6);
            QVERIFY(db.getTeacherWishes(1) == wishes);
        };
        unchanged();

        QVERIFY2(db.startOver([] { return true; }, err), qPrintable(err));
        QVERIFY(db.isEmpty());
        QCOMPARE(db.getAllScheduleRecords().size(), 0);
        QCOMPARE(db.getBellSchedule().size(), 5);
        QCOMPARE(db.studyDays(), 5);
        QVERIFY(!db.studyBreaks().semesterEnd.isValid());
        QVERIFY(db.undoLog().undoName().isEmpty());

        // Копія повертає все назад.
        QVERIFY2(db.restoreFrom(copy, err), qPrintable(err));
        unchanged();
    }

    void T150_lessonTypeIsSharedAndKept() {
        QString err;
        const auto types = [this] {
            QList<int> list;
            for (const auto &r : db.getAllScheduleRecords()) list << static_cast<int>(r.shownType());
            return list;
        };
        // Тип не обов'язковий, а для груп потоку він спільний.
        QVERIFY2(db.saveLesson(rec(0, 1, 1, 1, 1), {1, 2}, {}, err), qPrintable(err));
        QCOMPARE(types(), QList<int>({0, 0}));
        ScheduleRecord third = rec(3, 1, 1, 1, 1);
        third.lessonType = LessonType::Lecture;
        QVERIFY2(db.addScheduleRecord(third, err), qPrintable(err));
        QCOMPARE(types(), QList<int>({1, 1, 1}));
        QVERIFY(db.deleteScheduleRecords({db.getAllScheduleRecords().last().id}));
        QVERIFY2(db.addScheduleRecord(rec(3, 1, 1, 1, 1), err), qPrintable(err));
        QCOMPARE(types(), QList<int>({1, 1, 1}));

        // Перенесення копіює записи, видаляє їх і додає знову. Вимкнений тип не видно, але він теж лишається.
        const auto move = [&](int day) {
            auto planned = db.getAllScheduleRecords();
            QList<int> ids;
            for (auto &r : planned) {
                ids << r.id;
                r.dayOfWeek = day;
            }
            const UndoStep step("перенесення");
            return db.saveLesson(planned.first(), {1, 2, 3}, ids, err);
        };
        QVERIFY2(move(2), qPrintable(err));
        QCOMPARE(types(), QList<int>({1, 1, 1}));
        QVERIFY(db.saveSetting("lessonTypes", "0"));
        QVERIFY2(move(3), qPrintable(err));
        QCOMPARE(types(), QList<int>({0, 0, 0}));
        ScheduleRecord hidden;
        QVERIFY(db.getScheduleRecord(db.getAllScheduleRecords().first().id, hidden));
        QVERIFY(hidden.lessonType == LessonType::Lecture && hidden.shownType() == LessonType::None);
        QCOMPARE(cardTag(db.getAllScheduleRecords().first()), QString());
        QVERIFY(db.saveSetting("lessonTypes", "1"));
        QCOMPARE(types(), QList<int>({1, 1, 1}));

        // Тип можна прибрати, а скасування його повертає.
        ScheduleRecord untyped = db.getAllScheduleRecords().first();
        untyped.lessonType = LessonType::None;
        QList<int> ids;
        for (const auto &r : db.getAllScheduleRecords()) ids << r.id;
        {
            const UndoStep step("зміна пари");
            QVERIFY2(db.saveLesson(untyped, {1, 2, 3}, ids, err), qPrintable(err));
        }
        QCOMPARE(types(), QList<int>({0, 0, 0}));
        QCOMPARE(db.undoLog().undo(err), UndoLog::Result::Done);
        QCOMPARE(types(), QList<int>({1, 1, 1}));
    }

    void T151_roomAndPlanTypes() {
        QString err;
        const auto typeOf = [this](int id) {
            for (const auto &room : db.getClassrooms()) {
                if (room.id == id) return room.type;
            }
            return RoomType::None;
        };
        QVERIFY(typeOf(1) == RoomType::None);
        QVERIFY2(db.saveClassroom(1, "201", 30, err, RoomType::Computer), qPrintable(err));
        QVERIFY2(db.saveClassroom(0, "401", 90, err, RoomType::Lecture), qPrintable(err));
        QVERIFY(typeOf(1) == RoomType::Computer && typeOf(4) == RoomType::Lecture);
        QVERIFY(db.getFreeClassrooms(1, 1, 0).last().type == RoomType::Lecture);
        // Поки типи вимкнено, зміна аудиторії їх не стирає.
        QVERIFY(db.saveSetting("roomTypes", "0"));
        QVERIFY(typeOf(1) == RoomType::None && db.getFreeClassrooms(1, 1, 0).last().type == RoomType::None);
        QVERIFY2(db.saveClassroom(1, "201-А", 32, err), qPrintable(err));
        QVERIFY(db.saveSetting("roomTypes", "1"));
        QVERIFY(typeOf(1) == RoomType::Computer);
        QVERIFY2(db.saveClassroom(1, "201-А", 32, err, RoomType::None), qPrintable(err));
        QVERIFY(typeOf(1) == RoomType::None);

        // Лекції й лабораторні того самого викладача - різні рядки плану, два однакові рядки - ні.
        PlanItem lecture = planItem({1}, 1, 1, 2), lab = lecture;
        lecture.lessonType = LessonType::Lecture;
        lab.lessonType = LessonType::Lab;
        lab.roomType = RoomType::Computer;
        QVERIFY2(db.savePlanItem(lecture, err), qPrintable(err));
        QVERIFY2(db.savePlanItem(lab, err), qPrintable(err));
        QVERIFY(!db.savePlanItem(lab, err));
        // Певна аудиторія робить тип зайвим.
        PlanItem exact = lab;
        exact.classroomId = 2;
        QVERIFY2(db.savePlanItem(exact, err), qPrintable(err));
        QCOMPARE(count("SELECT room_type FROM plan_items WHERE classroom_id = 2"), 0);

        // З вимкненими типами новий рядок, такий самий на вигляд, зайвий, а зміна наявного лишає його тип.
        QVERIFY(db.saveSetting("lessonTypes", "0") && db.saveSetting("roomTypes", "0"));
        QVERIFY(!db.savePlanItem(planItem({1}, 1, 1, 4), err));
        for (PlanItem item : db.getPlanItems()) {
            QVERIFY(item.shownType() == LessonType::None && item.neededRoomType() == RoomType::None);
            item.pairsPerTwoWeeks = 6;
            QVERIFY2(db.savePlanItem(item, err), qPrintable(err));
        }
        QCOMPARE(count("SELECT COUNT(*) FROM plan_items WHERE lesson_type = 3 AND pairs_per_two_weeks = 6"), 2);
        QCOMPARE(count("SELECT COUNT(*) FROM plan_items WHERE room_type = 3"), 1);
        QCOMPARE(count("UPDATE plan_items SET room_type = -1"), -1);

        // База версії 1.20.0, де цих стовпців ще немає.
        QVERIFY2(db.addScheduleRecord(rec(1, 1, 1, 1, 1), err), qPrintable(err));
        const QString backup = m_dir.filePath("types-backup.db");
        QVERIFY2(db.backupTo(backup, err), qPrintable(err));
        {
            QSqlDatabase old = QSqlDatabase::addDatabase("QSQLITE", "old_types");
            old.setDatabaseName(backup);
            QVERIFY(old.open());
            QSqlQuery query(old);
            for (const char *sql : {"ALTER TABLE schedule DROP COLUMN lesson_type", "ALTER TABLE plan_items DROP COLUMN lesson_type",
                                    "ALTER TABLE plan_items DROP COLUMN room_type", "ALTER TABLE classrooms DROP COLUMN room_type",
                                    "DELETE FROM settings WHERE key IN ('lessonTypes', 'roomTypes')"})
                QVERIFY2(query.exec(sql), qPrintable(query.lastError().text()));
        }
        QSqlDatabase::removeDatabase("old_types");
        QVERIFY2(db.restoreFrom(backup, err), qPrintable(err));
        QVERIFY(db.usesLessonTypes() && db.usesRoomTypes());
        QCOMPARE(db.getPlanItems().size(), 3);
        QCOMPARE(db.getAllScheduleRecords().size(), 1);
        QVERIFY2(db.setLessonType(db.getAllScheduleRecords().first(), LessonType::Seminar, err), qPrintable(err));
        QVERIFY(db.getAllScheduleRecords().first().shownType() == LessonType::Seminar);
    }

    void T152_planCountsLessonsByType() {
        QString err;
        const auto add = [&](int day, int room, LessonType type) {
            ScheduleRecord r = rec(1, 1, room, day, 1);
            r.lessonType = type;
            return db.addScheduleRecord(r, err);
        };
        const auto placed = [this] {
            const auto coverage = Curriculum::cover(db.getPlanItems(), db.getAllScheduleRecords());
            QMap<int, int> byType;
            for (const auto &item : db.getPlanItems()) byType[static_cast<int>(item.lessonType)] += coverage.placed.value(item.id) / 4;
            return byType;
        };
        PlanItem lecture = planItem({1}, 1, 1, 4), lab = lecture;
        lecture.lessonType = LessonType::Lecture;
        lab.lessonType = LessonType::Lab;
        QVERIFY(db.savePlanItem(lab, err) && db.savePlanItem(lecture, err));

        // Лекції не закривають лабораторних, а пара без типу йде туди, де бракує.
        QVERIFY(add(1, 1, LessonType::Lecture) && add(2, 1, LessonType::Lecture) && add(3, 1, LessonType::Lecture));
        QCOMPARE(placed(), (QMap<int, int>{{1, 2}, {3, 0}}));
        QVERIFY(add(4, 1, LessonType::None));
        QCOMPARE(placed(), (QMap<int, int>{{1, 2}, {3, 1}}));
        // Вимкнені типи розклад не ділять: чотири пари закривають обидва рядки.
        QVERIFY(db.saveSetting("lessonTypes", "0"));
        QCOMPARE(placed(), (QMap<int, int>{{1, 2}, {3, 2}}));
        QVERIFY(Curriculum::fromSchedule({}, db.getAllScheduleRecords()).size() == 1);
        QVERIFY(db.saveSetting("lessonTypes", "1"));

        // З розкладу в план лекції й лабораторні потрапляють окремо, а рядок без типу підходить для будь-яких.
        QVERIFY(add(5, 2, LessonType::Seminar));
        auto taken = Curriculum::fromSchedule(db.getPlanItems(), db.getAllScheduleRecords());
        QCOMPARE(taken.size(), 1);
        QVERIFY(taken[0].lessonType == LessonType::Seminar && taken[0].classroomId == 2);
        QVERIFY(Curriculum::fromSchedule({planItem({1}, 1, 1, 2)}, db.getAllScheduleRecords()).isEmpty());

        // Пари в різних аудиторіях одного типу означають, що потрібна будь-яка такого типу.
        QVERIFY(db.saveClassroom(1, "201", 30, err, RoomType::Computer) && db.saveClassroom(2, "204", 40, err, RoomType::Computer));
        QVERIFY(db.deleteScheduleForGroup(1));
        QVERIFY(add(1, 1, LessonType::Lab) && add(2, 2, LessonType::Lab) && add(3, 3, LessonType::None));
        taken = Curriculum::fromSchedule({}, db.getAllScheduleRecords());
        QCOMPARE(taken.size(), 2);
        QVERIFY(taken[1].lessonType == LessonType::Lab && taken[1].classroomId == 0 && taken[1].neededRoomType() == RoomType::Computer);
        QVERIFY(taken[0].classroomId == 3);

        // Рядок, якому потрібен комп'ютерний клас, забирає пару в ньому раніше, ніж рядок без вимог.
        PlanItem any = planItem({2}, 2, 2, 2), computer = any;
        any.id = 1;
        computer.id = 2;
        computer.roomType = RoomType::Computer;
        ScheduleRecord inComputer = rec(2, 2, 1, 1, 2);
        inComputer.subjectId = 2;
        inComputer.roomType = RoomType::Computer;
        QCOMPARE(Curriculum::cover({any, computer}, {inComputer}).placed.value(2), 4);
    }

    void T153_generatorUsesRoomTypes() {
        QString err;
        QVERIFY(db.saveClassroom(1, "201", 30, err, RoomType::Computer) && db.saveClassroom(2, "204", 40, err, RoomType::Lecture));
        QVERIFY(db.saveGroup(1, "КІ-106", 20, err));
        PlanItem lecture = planItem({1}, 1, 1, 4), lab = lecture;
        lecture.lessonType = LessonType::Lecture;
        lecture.roomType = RoomType::Lecture;
        lab.lessonType = LessonType::Lab;
        lab.roomType = RoomType::Computer;
        QVERIFY(db.savePlanItem(lecture, err) && db.savePlanItem(lab, err));

        GeneratorInput input = generatorInput();
        const auto result = ScheduleGenerator(input).run();
        QCOMPARE(scheduleProblem(input, result), QString());
        QVERIFY(result.unplaced.isEmpty());
        QCOMPARE(result.lessons.size(), 4);
        for (const auto &r : result.lessons) QCOMPARE(r.classroomId, r.lessonType == LessonType::Lecture ? 2 : 1);
        QVERIFY2(db.replaceRecords({}, result.lessons, err), qPrintable(err));
        QCOMPARE(count("SELECT COUNT(*) FROM schedule WHERE lesson_type = 3 AND classroom_id = 1"), 2);

        // Причина називає тип, якого бракує.
        const auto reason = [&](RoomType type, int students) {
            if (!db.saveGroup(2, "КН-223", students, err)) return err;
            PlanItem item = planItem({2}, 2, 2, 2);
            item.id = 99;
            item.roomType = type;
            GeneratorInput own = generatorInput();
            own.plan = {item};
            const auto unplaced = ScheduleGenerator(own).run().unplaced;
            return unplaced.isEmpty() ? QString() : unplaced.first().reason;
        };
        QCOMPARE(reason(RoomType::Gym, 10), QString("у довіднику немає аудиторії потрібного типу (спортзал)"));
        QCOMPARE(reason(RoomType::Computer, 35), QString("немає аудиторії потрібного типу (комп'ютерна) на стільки студентів: 35"));
        QCOMPARE(reason(RoomType::Computer, 10), QString());
        QCOMPARE(reason(RoomType::None, 90), QString("немає аудиторії на стільки студентів: 90"));
        // Вимкнені типи складання не обмежують.
        QVERIFY(db.saveClassroom(1, "201", 30, err, RoomType::Gym) && db.saveSetting("roomTypes", "0"));
        input = generatorInput();
        input.schedule.clear();
        QVERIFY(ScheduleGenerator(input).run().unplaced.isEmpty());
        QVERIFY(db.saveSetting("roomTypes", "1"));
        input = generatorInput();
        input.schedule.clear();
        QCOMPARE(ScheduleGenerator(input).run().unplaced.size(), 1);

        // Складання заново за планом без типів не стирає типів, указаних у самих парах, навіть вимкнених.
        for (const QString &on : {QString("1"), QString("0")}) {
            QVERIFY(db.saveSetting("lessonTypes", on));
            GeneratorInput again = generatorInput();
            again.plan = {planItem({1}, 1, 1, 8)};
            again.plan[0].id = 1;
            again.plan[0].lessonTypeHidden = on == "0";
            again.rebuild = true;
            const auto rebuilt = ScheduleGenerator(again).run();
            QCOMPARE(rebuilt.removedIds.size(), 4);
            QMap<LessonType, int> kinds;
            for (const auto &r : rebuilt.lessons) ++kinds[r.lessonType];
            QCOMPARE(kinds, (QMap<LessonType, int>{{LessonType::Lecture, 2}, {LessonType::Lab, 2}}));
        }
    }

    void T154_typesInFiles() {
        QString err;
        ScheduleRecord typed = rec(1, 1, 1, 1, 1);
        typed.lessonType = LessonType::Lab;
        QVERIFY(db.addScheduleRecord(typed, err) && db.addScheduleRecord(rec(1, 2, 2, 2, 2), err));
        auto file = ScheduleImporter::toRows(db.getAllScheduleRecords());
        QCOMPARE(file[0].last(), QString("Тип заняття"));
        QCOMPARE(file[1].last(), QString("Лабораторна"));
        QCOMPARE(file[2].last(), QString());
        auto rows = ScheduleImporter::parse(file);
        ImportOptions options;
        options.replaceGroups = true;
        QCOMPARE(ScheduleImporter::run(rows, options).imported, 2);
        QVERIFY(db.getAllScheduleRecords().first().shownType() == LessonType::Lab);

        // Тип можна дописати й від руки; невідомий - помилка, у якій названо відомі.
        const QList<QPair<QString, LessonType>> written = {{"лаб. робота", LessonType::Lab}, {"ПРАКТИЧНЕ заняття", LessonType::Practice}, {"Lecture", LessonType::Lecture},
                                                           {"сем.", LessonType::Seminar}, {"не вказано", LessonType::None}, {" ", LessonType::None}};
        for (const auto &[text, type] : written) {
            file[1].last() = text;
            const auto row = ScheduleImporter::parse(file).first();
            QVERIFY2(row.error.isEmpty() && row.record.lessonType == type, qPrintable(text));
        }
        file[1].last() = "семестрова";
        QCOMPARE(ScheduleImporter::parse(file).first().error, QString("невідомий тип заняття «семестрова»: потрібно лекція, практична, лабораторна, семінар або порожньо"));
        // У файлі без цього стовпця там можуть бути власні нотатки, а вимкнених типів програма не читає й не пише.
        auto notes = file;
        notes[0].last() = "Примітка";
        QVERIFY(ScheduleImporter::parse(notes).first().error.isEmpty());
        QVERIFY(ScheduleImporter::parse(file.mid(1)).first().error.isEmpty());
        QVERIFY(db.saveSetting("lessonTypes", "0"));
        QVERIFY(ScheduleImporter::parse(file).first().error.isEmpty());
        QCOMPARE(ScheduleImporter::toRows(db.getAllScheduleRecords())[1].size(), 9);
        QCOMPARE(Curriculum::header().size(), 7);
        QVERIFY(db.saveSetting("lessonTypes", "1"));

        // План: рядки, що відрізняються лише типом, змінюються окремо.
        PlanItem lecture = planItem({1}, 1, 1, 2), lab = lecture;
        lecture.lessonType = LessonType::Lecture;
        lab.lessonType = LessonType::Lab;
        lab.roomType = RoomType::Computer;
        QVERIFY(db.savePlanItem(lecture, err) && db.savePlanItem(lab, err));
        auto plan = Curriculum::toRows(db.getPlanItems());
        QCOMPARE(plan[2].mid(5), QStringList({"", "Лабораторна", "Комп'ютерна"}));
        const auto pairs = [this] { return QPair<int, int>(count("SELECT pairs_per_two_weeks FROM plan_items WHERE lesson_type = 1"), count("SELECT pairs_per_two_weeks FROM plan_items WHERE lesson_type = 3")); };
        plan[1][4] = "2";
        plan[2][4] = "3";
        QCOMPARE(Curriculum::import(Curriculum::parse(plan)).saved, 2);
        QCOMPARE(pairs(), qMakePair(4, 6));
        QCOMPARE(db.getPlanItems().size(), 2);
        // Файл без стовпців типу змінює ті самі рядки й типів не стирає.
        for (auto &row : plan) row = row.mid(0, 6);
        plan[1][4] = "5";
        plan[2][4] = "6";
        QCOMPARE(Curriculum::import(Curriculum::parse(plan)).saved, 2);
        QCOMPARE(pairs(), qMakePair(10, 12));
        QCOMPARE(count("SELECT COUNT(*) FROM plan_items WHERE room_type = 3"), 1);
        plan = Curriculum::toRows(db.getPlanItems());
        plan[1].last() = "космодром";
        QVERIFY(Curriculum::parse(plan).first().error.contains("космодром"));
    }

    void T155_typesOnCards() {
        ScheduleRecord r = rec(1, 1, 1, 1, 1, 1);
        r.subjectName = "Бази даних";
        r.subgroup = 2;
        r.lessonType = LessonType::Lab;
        QCOMPARE(cardTag(r), QString("лаб. · чис. · 2 підгр."));
        QCOMPARE(cardTag(r, false), QString("чис. · 2 підгр."));
        QCOMPARE(recordTitle(r), QString("[лаб., 1 тижд, 2 підгр] Бази даних"));
        QCOMPARE(typedSubject(r), QString("Бази даних (лабораторна)"));
        ScheduleFilter filter;
        filter.text = "лаборат";
        QVERIFY(filter.matches(r));
        r.typeHidden = true;
        QCOMPARE(cardTag(r), QString("чис. · 2 підгр."));
        QCOMPARE(typedSubject(r), QString("Бази даних"));
        QVERIFY(!filter.matches(r));
        QCOMPARE(roomLabel({1, "204", 40, RoomType::Computer}), QString("Ауд. 204 (комп'ютерна, місткість: 40)"));
        QCOMPARE(roomLabel({1, "204", 40}), QString("Ауд. 204 (місткість: 40)"));

        // Назви перекладено, і всі вони різні: за ними тип упізнають у файлах.
        const UkrainianAgain restore;
        for (const QString &code : Lang::codes()) {
            Lang::use(code);
            QSet<QString> lessons, rooms;
            for (const LessonType type : LessonTypes) {
                lessons << typeName(type);
                QVERIFY(!typeTag(type).isEmpty() && (code == "uk" || !hasUkrainian(typeName(type) + typeTag(type))));
                QVERIFY(NameLookup::parseType(typeName(type), LessonTypes) == type && NameLookup::parseType(typeTag(type), LessonTypes) == type);
            }
            for (const RoomType type : RoomTypes) {
                rooms << typeName(type);
                QVERIFY(code == "uk" || !hasUkrainian(typeName(type)));
                QVERIFY(NameLookup::parseType(typeName(type), RoomTypes) == type);
            }
            QCOMPARE(lessons.size(), 4);
            QCOMPARE(rooms.size(), 5);
        }
        // Тип, доданий новішою версією програми, не показуємо.
        QVERIFY(typeName(LessonType(77)).isEmpty() && typeTag(LessonType(77)).isEmpty() && typeName(RoomType(77)).isEmpty());
    }

    void T156_typeGivesWayOnNarrowCards() {
        ScheduleRecord r = rec(1, 1, 1, 1, 1, 2);
        r.id = 1;
        r.subjectName = "Англійська мова"; r.teacherName = "Ткачук Л. І."; r.roomNumber = "201"; r.groupName = "КІ-106"; r.colorHex = "#8BC34A";
        r.lessonType = LessonType::Practice;
        ScheduleGrid grid;
        grid.setAttribute(Qt::WA_DontShowOnScreen);
        grid.setBells({BellItem{1, "08:30", "09:50"}}, 5);
        grid.show();
        // Чи має картка той самий вигляд, що й без типу. lines - скільки рядків у ній вміщається: один буває, лише коли пар у клітинці дві.
        const auto sameWithoutType = [&](int lines, int width, bool pinned) {
            QFont semibold = grid.font();
            semibold.setWeight(QFont::DemiBold);
            grid.resize(width, grid.horizontalHeader()->height() + 2 * grid.frameWidth() + lines * QFontMetrics(semibold).height() + 20);
            QList<QImage> images;
            for (const bool hidden : {false, true}) {
                r.typeHidden = hidden;
                r.pinned = pinned;
                QList<ScheduleRecord> records{r};
                if (lines == 1) {
                    records << r;
                    records.last().id = 2;
                    records.last().weekType = 1;
                }
                grid.showRecords(records, ViewMode::Group, ScheduleFilter(), false, 0);
                images << grid.grab().toImage();
            }
            return images[0] == images[1];
        };
        for (const bool pinned : {false, true}) {
            QVERIFY(sameWithoutType(1, 1600, pinned));
            for (const int lines : {2, 3}) {
                QVERIFY(!sameWithoutType(lines, 1600, pinned));
                QVERIFY(sameWithoutType(lines, 600, pinned));
            }
        }
    }
};

QTEST_MAIN(TstSmartSchedule)
#include "tst_smartschedule.moc"
