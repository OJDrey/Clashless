#include "icalendar.h"
#include "language.h"
#include <QHash>
#include <QSaveFile>
#include <QSet>

namespace {
constexpr qsizetype kMaxLineBytes = 75;

bool concerns(const DatedLesson &lesson, const ICalendar::Owner &owner) {
    if (owner.mode == ViewMode::Teacher) return lesson.teacherId() == owner.id;
    return lesson.groupIds.contains(owner.id) && (owner.subgroup == 0 || lesson.record.subgroup == 0 || lesson.record.subgroup == owner.subgroup);
}

QString utc(const QDate &date, const QTime &time, const QTimeZone &zone) {
    return QDateTime(date, time, zone).toUTC().toString("yyyyMMdd'T'HHmmss'Z'");
}
}

QTimeZone ICalendar::zone() {
    // Нову назву знають не всі версії Qt і Windows.
    for (const char *id : {"Europe/Kyiv", "Europe/Kiev"}) {
        const QTimeZone zone(id);
        if (zone.isValid()) return zone;
    }
    return QTimeZone::systemTimeZone();
}

QString ICalendar::escaped(QString text) {
    text.replace("\r\n", "\n").replace('\r', '\n');
    text.replace('\\', "\\\\").replace(';', "\\;").replace(',', "\\,").replace('\n', "\\n");
    text.removeIf([](QChar ch) { return ch < QChar(' ') || ch == QChar(0x7F); });
    return text;
}

QByteArray ICalendar::folded(const QByteArray &line) {
    QByteArray result;
    qsizetype start = 0;
    qsizetype room = kMaxLineBytes;
    while (line.size() - start > room) {
        qsizetype end = start + room;
        while (end > start && (static_cast<uchar>(line[end]) & 0xC0) == 0x80) --end;  // продовження літери UTF-8
        result += line.mid(start, end - start) + "\r\n ";
        start = end;
        room = kMaxLineBytes - 1;  // пробіл на початку рядка теж рахується
    }
    return result + line.mid(start) + "\r\n";
}

ICalendar::Result ICalendar::build(const StudyCalendar &calendar, const Owner &owner, const QDate &from, const QDate &to,
                                   const QList<BellItem> &bells, const QTimeZone &zone, const QDateTime &now) {
    QHash<int, QPair<QTime, QTime>> times;
    for (const auto &bell : bells) {
        const QTime start = QTime::fromString(bell.startTime, "HH:mm"), end = QTime::fromString(bell.endTime, "HH:mm");
        if (start.isValid() && end.isValid() && start < end) times.insert(bell.pairNumber, {start, end});
    }

    Result result;
    const auto add = [&result](const QString &line) { result.data += folded(line.toUtf8()); };
    const bool ofTeacher = owner.mode == ViewMode::Teacher;
    add("BEGIN:VCALENDAR");
    add("VERSION:2.0");
    add("PRODID:-//Clashless//Clashless//" + Lang::current().toUpper());
    add("CALSCALE:GREGORIAN");
    add("METHOD:PUBLISH");
    add("X-WR-CALNAME:" + escaped(viewModeTitle(owner.mode) + " " + owner.name + (owner.subgroup > 0 ? Lang::tr(", %1 підгрупа").arg(owner.subgroup) : QString())));

    QSet<QString> used;
    for (QDate date = from; date <= to; date = date.addDays(1)) {
        for (const auto &lesson : calendar.lessonsOn(date)) {
            if (!concerns(lesson, owner)) continue;
            const auto &r = lesson.record;
            const auto time = times.constFind(r.pairNumber);
            if (time == times.cend()) {
                ++result.withoutTime;
                continue;
            }

            // Мітка не залежить від предмета й аудиторії: повторний імпорт після їх зміни оновлює подію, а не додає другу.
            // Перенесена пара теж зберігає мітку свого місця в розкладі.
            // Підгрупа в ній лише для групи: дві підгрупи можуть мати пари водночас, а викладач має одну.
            const QString base = QString("%1-%2-%3%4%5").arg(lesson.plannedDate().toString("yyyyMMdd")).arg(lesson.plannedPair()).arg(ofTeacher ? 't' : 'g').arg(owner.id)
                                     .arg(!ofTeacher && r.subgroup > 0 ? QString("-s%1").arg(r.subgroup) : QString());
            QString uid = base;
            for (int copy = 2; used.contains(uid); ++copy) uid = base + QString("-%1").arg(copy);
            used.insert(uid);

            const bool replaced = lesson.substituteId > 0;
            const QString groups = groupLabel(lessonGroups(r), r.subgroup);
            QString title = typedSubject(r);
            if (ofTeacher) title += ", " + groups;
            else if (r.subgroup > 0) title += Lang::tr(" (%1 підгрупа)").arg(r.subgroup);
            if (replaced) title += Lang::tr(" (заміна)");
            if (lesson.isMoved()) title += Lang::tr(" (перенесено)");

            QStringList details = {Lang::tr("%1 пара").arg(r.pairNumber), Lang::tr("Викладач: ") + lesson.teacherName()};
            if (replaced) details << Lang::tr("Заміна, за розкладом: ") + r.teacherName;
            if (lesson.isMoved()) details << Lang::tr("Перенесено з ") + lesson.plannedDate().toString("dd.MM.yyyy") + Lang::tr(", %1 пара").arg(lesson.plannedPair());
            if (lesson.hasOtherRoom()) details << Lang::tr("За розкладом: ауд. ") + lesson.plannedRoom;
            details << (isStream(r) ? Lang::tr("Групи: ") : Lang::tr("Група: ")) + groups;

            add("BEGIN:VEVENT");
            add("UID:" + uid + "@clashless");
            add("DTSTAMP:" + now.toUTC().toString("yyyyMMdd'T'HHmmss'Z'"));
            add("DTSTART:" + utc(date, time->first, zone));
            add("DTEND:" + utc(date, time->second, zone));
            add("SUMMARY:" + escaped(title));
            add("LOCATION:" + escaped(Lang::tr("ауд. ") + r.roomNumber));
            add("DESCRIPTION:" + escaped(details.join('\n')));
            add("END:VEVENT");
            ++result.lessons;
            if (replaced) ++result.substitutions;
            if (lesson.isChanged()) ++result.changed;
        }
    }
    add("END:VCALENDAR");
    return result;
}

bool ICalendar::save(const QString &path, const QByteArray &data, QString &error) {
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) return true;
    error = file.errorString();
    return false;
}
