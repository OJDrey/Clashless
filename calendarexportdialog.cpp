#include "calendarexportdialog.h"
#include "language.h"
#include "filedialogs.h"
#include "lineicon.h"
#include "messages.h"
#include "tablefile.h"
#include "theme.h"
#include "weekcycle.h"
#include <QCalendarWidget>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

CalendarExportDialog::CalendarExportDialog(ViewMode mode, int entityId, QWidget *parent) : QDialog(parent), m_preferredId(entityId) {
    setWindowTitle(Lang::tr("Експорт у календар"));
    setMinimumWidth(480);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_calendar = StudyCalendar::load();
    m_bells = db.getBellSchedule();
    m_groups = db.getGroups();
    m_teachers = db.getTeachers();

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(LineIcon::get("group"), Lang::tr("Група"), static_cast<int>(ViewMode::Group));
    m_modeCombo->addItem(LineIcon::get("teacher"), Lang::tr("Викладач"), static_cast<int>(ViewMode::Teacher));
    m_modeCombo->setCurrentIndex(mode == ViewMode::Teacher ? 1 : 0);
    if (mode == ViewMode::Classroom) m_preferredId = 0;
    m_entityCombo = new NameCombo(this);
    m_subgroupCombo = new QComboBox(this);

    const auto dateEdit = [this](const QDate &date) {
        auto *edit = new QDateEdit(date, this);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        return edit;
    };
    m_fromEdit = dateEdit(m_calendar.semesterStart());
    m_toEdit = dateEdit(WeekCycle::lastDay(m_calendar.semesterStart(), m_calendar.breaks()));

    auto *hint = new QLabel(Lang::tr("Файл .ics відкривають Google Календар, Outlook і календарі телефонів. Нові зміни в розкладі до нього не потрапляють: "
                            "після них збережіть файл знову. Імпортуйте його в окремий календар, тоді старі пари легко прибрати разом із ним."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");
    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setMinimumHeight(2 * fontMetrics().lineSpacing());  // вікно не змінює висоти разом із текстом

    m_saveBtn = new QPushButton(this);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Чий розклад:"), m_modeCombo);
    form->addRow(Lang::tr("Назва:"), m_entityCombo);
    form->addRow(Lang::tr("Підгрупа:"), m_subgroupCombo);
    form->addRow(Lang::tr("Від:"), m_fromEdit);
    form->addRow(Lang::tr("До:"), m_toEdit);
    auto *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    buttons->addWidget(m_saveBtn);
    buttons->addWidget(cancelBtn);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_infoLabel);
    layout->addWidget(hint);
    layout->addLayout(buttons);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, &CalendarExportDialog::fillEntities);
    connect(m_entityCombo, &QComboBox::currentIndexChanged, this, &CalendarExportDialog::fillSubgroups);
    connect(m_subgroupCombo, &QComboBox::currentIndexChanged, this, &CalendarExportDialog::updateState);
    connect(m_fromEdit, &QDateEdit::dateChanged, this, &CalendarExportDialog::updateState);
    connect(m_toEdit, &QDateEdit::dateChanged, this, &CalendarExportDialog::updateState);
    connect(m_saveBtn, &QPushButton::clicked, this, &CalendarExportDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    fillEntities();
}

void CalendarExportDialog::fillEntities() {
    {
        const QSignalBlocker blocker(m_entityCombo);
        m_entityCombo->clear();
        if (mode() == ViewMode::Group) {
            for (const auto &group : m_groups) m_entityCombo->addItem(group.name, group.id);
            if (m_groups.size() > 1) m_entityCombo->addItem(Lang::tr("Усі групи, окремими файлами"), 0);
        } else {
            for (const auto &teacher : m_teachers) m_entityCombo->addItem(teacher.name, teacher.id);
            if (m_teachers.size() > 1) m_entityCombo->addItem(Lang::tr("Усі викладачі, окремими файлами"), 0);
        }
        m_entityCombo->setCurrentIndex(m_preferredId > 0 ? qMax(0, m_entityCombo->findData(m_preferredId)) : 0);
        m_preferredId = 0;
    }
    fillSubgroups();
}

void CalendarExportDialog::fillSubgroups() {
    {
        const QSignalBlocker blocker(m_subgroupCombo);
        m_subgroupCombo->clear();
        m_subgroupCombo->addItem(Lang::tr("Уся група"), 0);
        const int id = m_entityCombo->currentData().toInt();
        for (const auto &group : m_groups) {
            if (mode() != ViewMode::Group || group.id != id) continue;
            for (int subgroup = 1; subgroup <= group.subgroups; ++subgroup) m_subgroupCombo->addItem(Lang::tr("%1 підгрупа").arg(subgroup), subgroup);
        }
        m_subgroupCombo->setEnabled(m_subgroupCombo->count() > 1);
    }
    updateState();
}

QList<ICalendar::Owner> CalendarExportDialog::owners() const {
    const int id = m_entityCombo->currentData().toInt();
    QList<ICalendar::Owner> list;
    if (m_entityCombo->count() == 0) return list;
    if (id > 0) return {{mode(), id, m_entityCombo->currentText(), m_subgroupCombo->currentData().toInt()}};
    if (mode() == ViewMode::Group) {
        for (const auto &group : m_groups) list << ICalendar::Owner{ViewMode::Group, group.id, group.name, 0};
    } else {
        for (const auto &teacher : m_teachers) list << ICalendar::Owner{ViewMode::Teacher, teacher.id, teacher.name, 0};
    }
    return list;
}

ICalendar::Result CalendarExportDialog::build(const ICalendar::Owner &owner) const {
    return ICalendar::build(m_calendar, owner, m_fromEdit->date(), m_toEdit->date(), m_bells, ICalendar::zone(), QDateTime::currentDateTimeUtc());
}

void CalendarExportDialog::updateState() {
    const auto list = owners();
    m_saveBtn->setText(list.size() > 1 ? Lang::tr("Вибрати теку...") : Lang::tr("Зберегти файл..."));

    QString error;
    QStringList info;
    const QDate from = m_fromEdit->date(), to = m_toEdit->date();
    if (list.isEmpty()) {
        error = mode() == ViewMode::Group ? Lang::tr("У довіднику ще немає груп.") : Lang::tr("У довіднику ще немає викладачів.");
    } else if (from > to) {
        error = Lang::tr("Кінець періоду раніше за початок.");
    } else if (from.addYears(1) < to) {
        error = Lang::tr("Період довший за рік.");
    } else {
        int lessons = 0, files = 0, substitutions = 0, changed = 0, withoutTime = 0;
        for (const auto &owner : list) {
            const auto result = build(owner);
            lessons += result.lessons;
            files += result.lessons > 0;
            substitutions += result.substitutions;
            changed += result.changed;
            withoutTime += result.withoutTime;
        }
        if (lessons == 0) error = Lang::tr("У цей період пар немає.");
        else info << (list.size() > 1 ? Lang::tr("Файлів: %1, пар у них: %2.").arg(files).arg(lessons) : Lang::tr("Пар у файлі: %1.").arg(lessons));
        if (substitutions > 0) info << Lang::tr("Із заміною викладача: %1.").arg(substitutions);
        if (changed > 0) info << Lang::tr("Перенесено або проведено в іншій аудиторії: %1.").arg(changed);
        int daysOff = 0;
        for (QDate date = from; date <= to; date = date.addDays(1)) daysOff += date.dayOfWeek() < Qt::Saturday && m_calendar.breaks().includes(date);
        if (daysOff > 0 && lessons > 0) info << Lang::tr("Будніх днів без пар через свята, канікули чи кінець семестру: %1.").arg(daysOff);
        if (withoutTime > 0) (lessons == 0 ? error : info.emplaceBack()) += QString(lessons == 0 ? " " : "") + Lang::tr("Пропущено пар, для яких немає дзвінка: %1.").arg(withoutTime);
    }
    ThemeManager::setRole(m_infoLabel, error.isEmpty() ? "secondary" : "error");
    m_infoLabel->setText(error.isEmpty() ? info.join(" ") : error);
    m_saveBtn->setEnabled(error.isEmpty());
}

void CalendarExportDialog::onSaveClicked() {
    const auto list = owners();
    if (list.size() > 1) {
        const QString folder = FileDialogs::chooseFolder(this, Lang::tr("Тека для файлів календаря"));
        if (!folder.isEmpty() && saveAll(list, folder)) accept();
        return;
    }
    const auto &owner = list.first();
    const QString suggested = TableFile::safeFileName(owner.name + (owner.subgroup > 0 ? Lang::tr("_%1_підгрупа").arg(owner.subgroup) : QString())) + ".ics";
    const QString path = FileDialogs::saveFile(this, Lang::tr("Експорт у календар"), suggested, Lang::tr("Календар (*.ics)"));
    if (path.isEmpty()) return;

    QString error;
    if (!ICalendar::save(path, build(owner).data, error)) {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
        return;
    }
    Messages::information(this, Lang::tr("Експорт у календар"), Lang::tr("Розклад збережено. Відкрийте файл на телефоні чи комп'ютері або імпортуйте його в Google Календар."));
    accept();
}

bool CalendarExportDialog::saveAll(const QList<ICalendar::Owner> &list, const QString &folder) {
    // Різні назви можуть дати однакове ім'я файлу: «КІ/106» і «КІ:106».
    struct File {
        QString name;
        QByteArray data;
    };
    QList<File> files;
    QStringList existing;
    for (const auto &owner : list) {
        const auto result = build(owner);
        if (result.lessons == 0) continue;
        const QString base = TableFile::safeFileName(owner.name);
        const auto taken = [&files](const QString &name) {
            return std::any_of(files.cbegin(), files.cend(), [&name](const File &f) { return f.name.compare(name, Qt::CaseInsensitive) == 0; });
        };
        QString name = base + ".ics";
        for (int copy = 2; taken(name); ++copy) name = QString("%1 (%2).ics").arg(base).arg(copy);
        files << File{name, result.data};
        if (QFile::exists(QDir(folder).filePath(name))) existing << name;
    }
    if (!existing.isEmpty()) {
        const QString names = existing.mid(0, 5).join(", ") + (existing.size() > 5 ? Lang::tr(" та ще %1").arg(existing.size() - 5) : QString());
        const QString question = Lang::tr("У цій теці вже є файли з такими назвами (%1): %2. Замінити їх?").arg(existing.size()).arg(names);
        if (Messages::question(this, Lang::tr("Експорт у календар"), question) != QMessageBox::Yes) return false;
    }
    for (int i = 0; i < files.size(); ++i) {
        QString error;
        if (ICalendar::save(QDir(folder).filePath(files[i].name), files[i].data, error)) continue;
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл «%1»: %2 Збережено файлів: %3 із %4.").arg(files[i].name, error).arg(i).arg(files.size()));
        return false;
    }
    Messages::information(this, Lang::tr("Експорт у календар"), Lang::tr("Збережено файлів: %1.").arg(files.size()));
    return true;
}
