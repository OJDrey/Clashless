#include "schedulesite.h"
#include "language.h"
#include "exportstyle.h"
#include "scheduleanalysis.h"
#include "schedulefilter.h"
#include "weekcycle.h"
#include <QMap>
#include <QSaveFile>
#include <algorithm>

namespace {
const QString kDateFormat = "dd.MM.yyyy";

// Широкий екран показує сітку «пари × дні», вузький - дні один під одним, лише з наявними парами.
const char kStyle[] = R"(
:root{color-scheme:light dark;--page:#f3f5f9;--bg:#fff;--text:#1b2330;--muted:#5b6470;--line:#d3dae4;--head:#e6ecf5;--today:#d3e3fb;--accent:#1565c0;--tint:16%}
@media(prefers-color-scheme:dark){:root{--page:#121418;--bg:#1b1e23;--text:#e8eaed;--muted:#a3a9b4;--line:#363b44;--head:#262b33;--today:#2b3f5c;--accent:#8ab8f5;--tint:24%}}
*{box-sizing:border-box}
body{margin:0;padding:28px 24px;background:var(--page);color:var(--text);font:16px/1.4 system-ui,"Segoe UI",Roboto,Arial,sans-serif}
main{max-width:1320px;margin:0 auto}
h1{margin:0 0 4px;font-size:28px;line-height:1.2}
h2{margin:24px 0 12px;font-size:21px}
p{margin:4px 0;color:var(--muted)}
#now{color:var(--accent);font-weight:600}
label{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:20px 0 0;font-weight:600}
label[hidden],section[hidden]{display:none}
select{min-width:160px;max-width:100%;padding:9px 12px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--text);font:inherit}
select:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
.grid{display:grid;gap:1px;border:1px solid var(--line);border-radius:10px;overflow:clip;background:var(--line)}
.day,.time,.cell{margin:0;padding:6px;background:var(--bg);font-size:14px;overflow-wrap:anywhere}
.day{position:sticky;top:0;z-index:1;padding:10px 6px;background:var(--head);font-size:15px;font-weight:600;text-align:center}
.day.today{background:var(--today)}
.time{display:flex;flex-direction:column;justify-content:center;color:var(--muted);font-size:13px;text-align:center}
.time b{display:block;color:var(--text);font-size:15px}
.cell .time{display:none}
.lesson{padding:7px 10px;border-left:5px solid var(--c);border-radius:6px;background:var(--head);break-inside:avoid}
@supports(color:color-mix(in srgb,red,blue)){
.lesson{background:color-mix(in srgb,var(--c) var(--tint),var(--bg))}
@media screen and (prefers-color-scheme:dark){.lesson{border-left-color:color-mix(in srgb,var(--c) 70%,#fff)}}
}
.lesson+.lesson{margin-top:6px}
.lesson b,.lesson span{display:block}
.lesson b{font-size:15px;line-height:1.3}
.lesson .place{font-weight:600}
.lesson .extra{color:var(--muted);font-size:13px}
.lesson .tag{color:var(--accent);font-size:13px;font-weight:600}
footer{margin-top:28px;font-size:14px}
@media(max-width:760px){
body{padding:16px}
.grid{display:block;border:0;overflow:visible;background:none}
.corner,.grid>.time,.empty{display:none}
.day{margin:18px 0 8px;padding:8px 12px;border-radius:8px;font-size:16px;text-align:left}
.day.free{display:none}
.cell{padding:0 0 10px;background:none}
.cell .time{display:block;padding:0 0 4px;background:none;text-align:left}
.cell .time b{display:inline;margin-right:6px}
}
@page{size:A4 landscape;margin:10mm}
@media print{
:root{color-scheme:light;--page:#fff;--bg:#fff;--text:#1b2330;--muted:#5b6470;--line:#c3ccd8;--head:#e6ecf5;--today:#e6ecf5;--accent:#1565c0;--tint:16%}
body{padding:0;print-color-adjust:exact;-webkit-print-color-adjust:exact}
label{display:none}
.day{position:static}
}
)";

const char kScript[] = R"(
(function(){
var select=document.getElementById('group'),sections=document.querySelectorAll('section');
function show(){
var id=location.hash.slice(1),found=false;
sections.forEach(function(s){found=found||s.id===id});
if(!found)id=sections[0].id;
sections.forEach(function(s){s.hidden=s.id!==id});
select.value=id;
}
if(sections.length>1){
select.parentNode.hidden=false;
select.addEventListener('change',function(){location.hash=select.value});
window.addEventListener('hashchange',function(){show();window.scrollTo(0,0)});
show();
window.scrollTo(0,0);
}
var now=document.getElementById('now'),names=JSON.parse(now.dataset.weeks),d=new Date();
var today=Date.UTC(d.getFullYear(),d.getMonth(),d.getDate())/864e5;
var start=Date.parse(now.dataset.monday)/864e5,end=Date.parse(now.dataset.end)/864e5;
if(today>=start&&!(today>end)){
now.textContent=now.dataset.now+' '+names[Math.floor((today-start)/7)%names.length];
document.querySelectorAll('.day[data-day="'+d.getDay()+'"]').forEach(function(day){day.classList.add('today')});
}
})();
)";

QString escape(const QString &text) {
    return text.toHtmlEscaped().replace(kNewLine, "<br>");
}

QString timeHtml(int pair, const QMap<int, BellItem> &bells) {
    const auto bell = bells.constFind(pair);
    return "<div class=\"time\"><b>" + Lang::tr("%1 пара").arg(pair) + "</b>"
           + (bell == bells.cend() ? QString() : escape(bell->startTime + " - " + bell->endTime)) + "</div>";
}

QString lessonHtml(const ScheduleRecord &r) {
    const auto card = ExportStyle::card(r, ViewMode::Group);
    QString html = "<div class=\"lesson\" style=\"--c:" + ThemePalette::subjectColor(r.colorHex).name() + "\">";
    if (!card.tag.isEmpty()) html += "<span class=\"tag\">" + escape(card.tag) + "</span>";
    html += "<b>" + escape(card.title) + "</b><span>" + escape(card.person) + "</span><span class=\"place\">" + escape(card.place) + "</span>";
    if (!card.extra.isEmpty()) html += "<span class=\"extra\">" + escape(card.extra) + "</span>";
    return html + "</div>";
}

QString gridHtml(const ScheduleSite::Page &page, const QList<ScheduleRecord> &records) {
    QMap<int, BellItem> bells;
    for (const auto &bell : page.bells) bells.insert(bell.pairNumber, bell);
    QMap<int, QMap<int, QList<ScheduleRecord>>> lessons;  // день, пара
    QList<int> pairs = bells.keys();
    for (const auto &r : records) {
        lessons[r.dayOfWeek][r.pairNumber] << r;
        if (!pairs.contains(r.pairNumber)) pairs << r.pairNumber;
    }
    std::sort(pairs.begin(), pairs.end());

    // У розмітці пари йдуть за днями: так їх показує телефон і читає програма екранного доступу.
    const QString place = " style=\"grid-column:%1;grid-row:%2\"";
    QString html = QString("<div class=\"grid\" style=\"grid-template-columns:110px repeat(%1,minmax(0,1fr))\"><div class=\"day corner\"></div>").arg(page.days);
    for (int i = 0; i < pairs.size(); ++i) html += timeHtml(pairs[i], bells).replace("class=\"time\"", "class=\"time\" aria-hidden=\"true\"" + place.arg(1).arg(i + 2));
    for (int day = 1; day <= page.days; ++day) {
        const auto today = lessons.value(day);
        html += QString("<h3 class=\"day%1\" data-day=\"%4\"%2>%3</h3>").arg(today.isEmpty() ? " free" : "", place.arg(day + 1).arg(1), escape(scheduleDayTitle(day, page.saturdays)), QString::number(day));
        for (int i = 0; i < pairs.size(); ++i) {
            const auto list = ScheduleAnalyzer::mergeStreams(today.value(pairs[i]));
            html += QString("<div class=\"cell%1\"%2>").arg(list.isEmpty() ? " empty" : "", place.arg(day + 1).arg(i + 2));
            if (!list.isEmpty()) html += timeHtml(pairs[i], bells);
            for (const auto &r : list) html += lessonHtml(r);
            html += "</div>";
        }
    }
    return html + "</div>";
}
}

QString ScheduleSite::html(const Page &page, const StudyCalendar &calendar) {
    QStringList weeks;
    for (int week = 1; week <= calendar.cycle(); ++week) weeks << '"' + weekTypeName(week) + '"';

    QString options, sections;
    for (const auto &group : page.groups) {
        const QString name = escape(group.item.name);
        options += QString("<option value=\"g%1\">").arg(group.item.id) + name + "</option>";
        sections += QString("<section id=\"g%1\"><h2>").arg(group.item.id) + Lang::tr("Група ") + name + "</h2>"
                    + (group.records.isEmpty() ? "<p>" + Lang::tr("Пар у розкладі ще немає.") + "</p>" : gridHtml(page, group.records)) + "</section>\n";
    }

    const QString title = escape(page.title);
    const QDate end = calendar.breaks().semesterEnd;
    QString html = "<!DOCTYPE html>\n<html lang=\"" + Lang::current() + "\">\n<head>\n<meta charset=\"utf-8\">\n"
                   "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
                   // Забороняє сторінці будь-які звернення до мережі.
                   "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline'\">\n"
                   "<title>" + title + "</title>\n<style>" + QString::fromUtf8(kStyle) + "</style>\n</head>\n<body>\n<main>\n<h1>" + title + "</h1>\n";
    html += "<p>" + Lang::tr("Станом на ") + page.created.toString(kDateFormat) + "</p>\n";
    html += "<p id=\"now\" data-monday=\"" + WeekCycle::mondayOf(calendar.semesterStart()).toString(Qt::ISODate) + "\" data-end=\"" + end.toString(Qt::ISODate)
            + "\" data-now=\"" + Lang::tr("Зараз") + "\" data-weeks=\"" + escape("[" + weeks.join(",") + "]") + "\"></p>\n";
    html += "<label hidden>" + Lang::tr("Група: ") + "<select id=\"group\">" + options + "</select></label>\n" + sections;
    html += "<footer><p>" + Lang::tr("Пари без позначки тижня відбуваються щотижня. Чис. - 1-й тиждень циклу, знам. - 2-й. Перший тиждень починається ")
            + WeekCycle::mondayOf(calendar.semesterStart()).toString(kDateFormat) + ".</p>"
            + (end.isValid() ? "<p>" + Lang::tr("Останній день семестру: ") + end.toString(kDateFormat) + ".</p>" : QString())
            + "<p>" + Lang::tr("Це постійний розклад: замін викладачів, разових змін, свят і канікул на сторінці немає.") + "</p></footer>\n</main>\n";
    return html + "<script>" + QString::fromUtf8(kScript) + "</script>\n</body>\n</html>\n";
}

bool ScheduleSite::save(const QString &path, const QString &html, QString &error) {
    const QByteArray data = html.toUtf8();
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) return true;
    error = file.errorString();
    return false;
}
