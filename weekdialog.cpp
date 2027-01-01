#include "weekdialog.h"
#include "language.h"
#include "filedialogs.h"
#include "lessonchangesdialog.h"
#include "lineicon.h"
#include "messages.h"
#include "reportoutput.h"
#include "schedulehtml.h"
#include "substitutionsdialog.h"
#include "tablefile.h"
#include "theme.h"
#include "weekcycle.h"
#include <QCalendarWidget>
#include <QHBoxLayout>
#include <QMenu>
#include <QVBoxLayout>

WeekDialog::WeekDialog(ViewMode mode, int entityId, QWidget *parent) : QDialog(parent), m_preferredId(entityId) {
    setWindowTitle(Lang::tr("Розклад на тиждень за датами"));
    resize(1100, 680);

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(LineIcon::get("group"), Lang::tr("Група"), 0);
    m_modeCombo->addItem(LineIcon::get("teacher"), Lang::tr("Викладач"), 1);
    m_modeCombo->addItem(LineIcon::get("room"), Lang::tr("Аудиторія"), 2);
    m_modeCombo->setCurrentIndex(static_cast<int>(mode));
    m_previousMode = m_modeCombo->currentIndex();
    m_entityCombo = new NameCombo(this);

    const auto makeButton = [this](const QString &text, const QString &hint, const std::function<QDate()> &target) {
        auto *button = new QPushButton(text, this);
        button->setToolTip(hint);
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, [this, target] { m_dateEdit->setDate(target()); });
        return button;
    };
    auto *previousBtn = makeButton(QString(QChar(0x2190)), Lang::tr("Попередній тиждень"), [this] { return m_dateEdit->date().addDays(-7); });
    auto *nextBtn = makeButton(QString(QChar(0x2192)), Lang::tr("Наступний тиждень"), [this] { return m_dateEdit->date().addDays(7); });
    auto *todayBtn = makeButton(Lang::tr("Цей тиждень"), Lang::tr("Перейти до сьогоднішнього дня"), [] { return QDate::currentDate(); });
    previousBtn->setAccessibleName(Lang::tr("Попередній тиждень"));
    nextBtn->setAccessibleName(Lang::tr("Наступний тиждень"));
    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->calendarWidget()->setMinimumSize(300, 240);
    m_dateEdit->setDisplayFormat("dd.MM.yyyy");

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Перегляд:"), this));
    topLayout->addWidget(m_modeCombo);
    topLayout->addWidget(m_entityCombo, 1);
    topLayout->addSpacing(12);
    topLayout->addWidget(previousBtn);
    topLayout->addWidget(m_dateEdit);
    topLayout->addWidget(nextBtn);
    topLayout->addWidget(todayBtn);

    m_weekLabel = new QLabel(this);
    ThemeManager::setRole(m_weekLabel, "title");
    m_grid = new ScheduleGrid(this);
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);

    m_printBtn = new QPushButton(LineIcon::get("printer"), Lang::tr("Друк..."), this);
    m_pdfBtn = new QPushButton(LineIcon::get("export"), Lang::tr("Зберегти PDF..."), this);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    for (auto *button : {m_printBtn, m_pdfBtn, closeBtn}) button->setAutoDefault(false);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_infoLabel, 1);
    bottomLayout->addWidget(m_printBtn);
    bottomLayout->addWidget(m_pdfBtn);
    bottomLayout->addWidget(closeBtn);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(topLayout);
    layout->addWidget(m_weekLabel);
    layout->addWidget(m_grid, 1);
    layout->addLayout(bottomLayout);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_lastIds[m_previousMode] = m_entityCombo->currentData().toInt();
        m_previousMode = m_modeCombo->currentIndex();
        m_preferredId = m_lastIds[m_previousMode];
        fillEntities();
    });
    connect(m_entityCombo, &QComboBox::currentIndexChanged, this, &WeekDialog::showWeek);
    connect(m_dateEdit, &QDateEdit::dateChanged, this, &WeekDialog::showWeek);
    connect(m_grid, &QWidget::customContextMenuRequested, this, &WeekDialog::showMenu);
    connect(m_printBtn, &QPushButton::clicked, this, &WeekDialog::onPrint);
    connect(m_pdfBtn, &QPushButton::clicked, this, &WeekDialog::onSavePdf);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    fillEntities();
}

QDate WeekDialog::monday() const {
    return WeekCycle::mondayOf(m_dateEdit->date());
}

QString WeekDialog::periodText() const {
    const QDate first = monday(), last = first.addDays(m_days - 1);
    return first.toString(first.year() == last.year() ? "dd.MM" : "dd.MM.yyyy") + " - " + last.toString("dd.MM.yyyy") + ", " + weekTypeName(m_calendar.week(first));
}

void WeekDialog::fillEntities() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    {
        const QSignalBlocker blocker(m_entityCombo);
        m_entityCombo->clear();
        switch (mode()) {
        case ViewMode::Group:
            for (const auto &g : db.getGroups()) m_entityCombo->addItem(g.name, g.id);
            break;
        case ViewMode::Teacher:
            for (const auto &t : db.getTeachers()) m_entityCombo->addItem(t.name, t.id);
            break;
        case ViewMode::Classroom:
            for (const auto &r : db.getClassrooms()) m_entityCombo->addItem(Lang::tr("Ауд. ") + r.roomNumber, r.id);
            break;
        }
        if (m_entityCombo->count() > 0) m_entityCombo->setCurrentIndex(qMax(0, m_entityCombo->findData(m_preferredId)));
    }
    reload();
}

// Після заміни чи зміни пари дані в базі вже інші.
void WeekDialog::reload() {
    auto &db = DatabaseManager::instance();
    const auto calendar = StudyCalendar::load();
    const auto bells = db.getBellSchedule();
    if (!db.readError().isEmpty()) {
        // Поки вікно ще не показано, про збій повідомляє той, хто його відкриває.
        if (isVisible()) Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    m_calendar = calendar;
    m_bells = bells;
    showWeek();
}

void WeekDialog::showWeek() {
    const QDate first = monday();
    const int id = m_entityCombo->currentData().toInt();
    m_shown.clear();
    int lessons = 0, changed = 0, withoutBell = 0;
    if (id > 0) {
        for (int day = 0; day < MaxWeekDays; ++day) m_shown += m_calendar.shownOn(first.addDays(day), entityOf(mode()), id);
    }
    QList<ScheduleRecord> records;
    bool saturday = false;
    for (int i = 0; i < m_shown.size(); ++i) {
        auto &r = m_shown[i].record;
        r.id = i + 1;
        r.pinned = false;  // закріплення стосується постійного розкладу
        records << r;
        saturday = saturday || r.dayOfWeek == MaxWeekDays;
        lessons += !r.dropped;
        changed += !r.note.isEmpty();
        withoutBell += std::none_of(m_bells.cbegin(), m_bells.cend(), [&r](const BellItem &b) { return b.pairNumber == r.pairNumber; });
    }

    // Субота є, лише коли того тижня на неї щось припадає.
    m_days = saturday ? MaxWeekDays : WeekDays;
    m_grid->setBells(m_bells, m_days, {}, m_calendar.breaks());
    m_grid->setWeek(first);
    m_grid->showRecords(records, mode(), ScheduleFilter(), false, 0);
    m_weekLabel->setText(periodText());
    m_printBtn->setEnabled(!records.isEmpty());
    m_pdfBtn->setEnabled(!records.isEmpty());

    QStringList info;
    QStringList closed;
    for (int day = 0; day < WeekDays; ++day) {
        const QString reason = m_calendar.closedReason(first.addDays(day));
        if (!reason.isEmpty() && !closed.contains(reason)) closed << reason;
    }
    info << (lessons > 0 ? Lang::tr("Пар: %1.").arg(lessons) : Lang::tr("Цього тижня пар немає."));
    if (changed > 0) info << Lang::tr("Відрізняються від розкладу: %1.").arg(changed);
    info << closed;
    if (withoutBell > 0) info << Lang::tr("Не показано пар, для яких немає дзвінка: %1.").arg(withoutBell);
    if (lessons > 0) info << Lang::tr("Заміну чи зміну на один день можна внести правою кнопкою на парі.");
    ThemeManager::setRole(m_infoLabel, "secondary");
    m_infoLabel->setText(info.join(" "));
}

const ShownLesson *WeekDialog::lessonById(int id) const {
    return id > 0 && id <= m_shown.size() ? &m_shown[id - 1] : nullptr;
}

void WeekDialog::showMenu(const QPoint &pos) {
    const QModelIndex cell = m_grid->indexAt(pos);
    const auto *shown = lessonById(m_grid->recordIdAt(pos));
    if (!cell.isValid() || !shown) return;
    m_grid->setCurrentCell(cell.row(), cell.column());

    // Копія: дія перечитує список.
    const DatedLesson lesson = shown->lesson;
    QMenu menu(this);
    if (!lesson.change.isCancelled())
        menu.addAction(LineIcon::get("swap"), Lang::tr("Заміна викладача..."), this, [this, lesson] { substitute(lesson); });
    menu.addAction(LineIcon::get("calendar-once"), Lang::tr("Зміна на один день..."), this, [this, lesson] { change(lesson); });
    menu.exec(m_grid->viewport()->mapToGlobal(pos));
}

void WeekDialog::substitute(const DatedLesson &lesson) {
    if (!SubstitutionEditor::showFor(lesson.date, lesson.record.teacherId, this)) return;
    DatabaseManager::instance().clearReadError();
    reload();
}

void WeekDialog::change(const DatedLesson &lesson) {
    if (!LessonChangeEditor::showFor(lesson.plannedDate(), lesson.record.teacherId, lesson.plannedPair(), this)) return;
    DatabaseManager::instance().clearReadError();
    reload();
}

QString WeekDialog::html() const {
    QList<ScheduleRecord> records;
    for (const auto &item : m_shown) records << item.record;
    return ScheduleHtml::page(viewModeTitle(mode()) + " " + m_entityCombo->currentText(), periodText(), m_bells, records, mode(), m_days, {},
                              ScheduleGrid::dayTitles(monday(), m_days, m_calendar.breaks()));
}

void WeekDialog::onPrint() {
    ReportOutput::preview(this, {html()});
}

void WeekDialog::onSavePdf() {
    const QString name = m_entityCombo->currentText() + Lang::tr(", тиждень з ") + monday().toString("dd.MM.yyyy");
    const QString path = FileDialogs::saveFile(this, Lang::tr("Розклад на тиждень"), TableFile::safeFileName(name) + ".pdf", "PDF (*.pdf)");
    if (path.isEmpty()) return;
    if (ScheduleHtml::savePdf({html()}, path)) Messages::information(this, Lang::tr("Експорт"), Lang::tr("Розклад тижня збережено у PDF."));
    else Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося створити PDF-файл."));
}
