#include "generatedialog.h"
#include "curriculum.h"
#include "lineicon.h"
#include "messages.h"
#include "theme.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

namespace {
const QString kAllPlaced = "Увесь план уже є в розкладі. Щоб скласти його заново, поставте позначку вище.";
}

GenerateDialog::GenerateDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle("Складання розкладу за планом");
    resize(1060, 720);

    auto &db = DatabaseManager::instance();
    const int pairs = qMax(1, static_cast<int>(db.getBellSchedule().size()));

    const bool saturday = db.studyDays() == MaxWeekDays;
    const SaturdayPeriod saturdays = db.saturdayPeriod();
    QString text = QString("Програма поставить пари плану, яких ще немає в розкладі, з понеділка до %1. "
                           "Враховуються потоки, підгрупи, тижні, місця в аудиторіях і побажання викладачів. "
                           "У розклад нічого не потрапить, доки ви не натиснете «Записати в розклад».")
                       .arg(saturday ? "суботи" : "п'ятниці");
    if (saturday && saturdays.isLimited()) {
        text += QString(" Суботи навчальні лише %1, а решту семестру пар, поставлених на суботу, не буде.").arg(saturdays.text());
    }
    qsizetype missing = 0;
    for (const auto &subjects : Curriculum::missingInPlan(db.getGroupSubjects(), db.getPlanItems())) missing += subjects.size();
    if (missing > 0) text += QString(" Для частини предметів груп у плані ще немає рядків (%1), тому їхніх пар програма не поставить.").arg(missing);
    auto *hint = new QLabel(text, this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    m_rebuildCheck = new QCheckBox("Скласти заново й ті пари плану, що вже є в розкладі (закріплені лишаться на місці)", this);
    m_wishesCheck = new QCheckBox("Дозволити час, який викладачі просили не займати", this);
    m_dayLimitSpin = new QSpinBox(this);
    m_dayLimitSpin->setRange(1, pairs);
    m_dayLimitSpin->setValue(qMin(4, pairs));
    auto *limitLayout = new QHBoxLayout();
    limitLayout->addWidget(new QLabel("Найбільше пар на день для групи:", this));
    limitLayout->addWidget(m_dayLimitSpin);
    limitLayout->addStretch(1);

    m_startBtn = new QPushButton(this);
    m_stopBtn = new QPushButton("Зупинити", this);
    m_stopBtn->setToolTip("Показати найкраще зі знайденого");
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setTextVisible(false);
    auto *startLayout = new QHBoxLayout();
    startLayout->addWidget(m_startBtn);
    startLayout->addWidget(m_stopBtn);
    startLayout->addWidget(m_progress, 1);
    startLayout->addStretch();

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(true);
    ThemeManager::setRole(m_summaryLabel, "strong");

    const QStringList headers = {"Групи", "Предмет", "Викладач", "Пар на тиждень", "Чому не поставлено"};
    m_unplacedTable = new QTableWidget(0, headers.size(), this);
    m_unplacedTable->setHorizontalHeaderLabels(headers);
    m_unplacedTable->verticalHeader()->hide();
    m_unplacedTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_unplacedTable->horizontalHeader()->setStretchLastSection(true);
    m_unplacedTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_unplacedTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_unplacedTable->hide();

    m_groupCombo = new NameCombo(this);
    m_grid = new ScheduleGrid(this);
    auto *groupLayout = new QHBoxLayout();
    groupLayout->addWidget(new QLabel("Розклад групи:", this));
    groupLayout->addWidget(m_groupCombo);
    groupLayout->addStretch(1);

    m_writeBtn = new QPushButton(LineIcon::get("save"), "Записати в розклад", this);
    m_writeBtn->setEnabled(false);
    auto *closeBtn = new QPushButton("Закрити", this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(m_writeBtn);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(hint);
    mainLayout->addWidget(m_rebuildCheck);
    mainLayout->addWidget(m_wishesCheck);
    mainLayout->addLayout(limitLayout);
    mainLayout->addLayout(startLayout);
    mainLayout->addWidget(m_summaryLabel);
    mainLayout->addWidget(m_unplacedTable);
    mainLayout->addLayout(groupLayout);
    mainLayout->addWidget(m_grid, 1);
    mainLayout->addLayout(bottomLayout);

    connect(m_startBtn, &QPushButton::clicked, this, &GenerateDialog::onStartClicked);
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { m_generator->stop(); });
    connect(m_groupCombo, &QComboBox::currentIndexChanged, this, &GenerateDialog::showGroup);
    connect(m_writeBtn, &QPushButton::clicked, this, &GenerateDialog::onWriteClicked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_timer, &QTimer::timeout, this, [this] { m_progress->setValue(m_generator->progress()); });

    // До першого складання показуємо розклад, який є зараз. Про збій читання скаже кнопка «Скласти».
    if (loadInput()) {
        m_result.kept = m_input.schedule;
        const auto placed = Curriculum::cover(m_input.plan, m_input.schedule).placed;
        double missing = 0;
        QSet<int> planned;
        for (const auto &item : std::as_const(m_input.plan)) {
            missing += qMax(0, Curriculum::neededPerFourWeeks(item) - placed.value(item.id)) / 4.0;
            planned.unite(QSet<int>(item.groupIds.cbegin(), item.groupIds.cend()));
        }
        for (const auto &g : std::as_const(m_input.groups)) {
            if (planned.contains(g.id)) m_groupCombo->addItem(g.name, g.id);
        }
        m_summaryLabel->setText(missing > 0 ? QString("Лишилося поставити пар на тиждень: %1.").arg(Curriculum::pairsText(missing)) : kAllPlaced);
        showGroup();
    }
    setRunning(false);
}

// Вікно можна закрити, не чекаючи кінця: генератор зупиняється за частку секунди.
GenerateDialog::~GenerateDialog() {
    if (!m_thread) return;
    m_generator->stop();
    m_thread->wait();
}

void GenerateDialog::setRunning(bool running) {
    const bool first = m_seed == 0;
    m_startBtn->setText(first ? "Скласти" : "Інший варіант");
    m_startBtn->setIcon(first ? LineIcon::get("generate", QPalette::HighlightedText) : LineIcon::get("refresh"));
    ThemeManager::setRole(m_startBtn, first ? "primary" : "");
    ThemeManager::setRole(m_writeBtn, first ? "" : "primary");
    m_writeBtn->setIcon(first ? LineIcon::get("save") : LineIcon::get("save", QPalette::HighlightedText));
    for (QWidget *widget : QList<QWidget *>{m_startBtn, m_rebuildCheck, m_wishesCheck, m_dayLimitSpin}) widget->setEnabled(!running);
    m_stopBtn->setVisible(running);
    m_progress->setVisible(running);
    if (running) {
        m_writeBtn->setEnabled(false);
        m_progress->setValue(0);
        m_timer.start(100);
    } else {
        m_timer.stop();
    }
}

bool GenerateDialog::loadInput() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_input = GeneratorInput();
    m_input.plan = db.getPlanItems();
    m_input.schedule = db.getAllScheduleRecords();
    m_input.groups = db.getGroups();
    m_input.rooms = db.getClassrooms();
    for (const auto &bell : db.getBellSchedule()) m_input.pairs << bell.pairNumber;
    for (const auto &teacher : db.getTeachers()) m_input.wishes.insert(teacher.id, db.getTeacherBusyTimes(teacher.id));
    m_input.days = db.studyDays();
    return db.readError().isEmpty();
}

void GenerateDialog::onStartClicked() {
    if (!loadInput()) {
        Messages::critical(this, "Помилка", Messages::readFailure(DatabaseManager::instance().readError()));
        return;
    }
    m_input.maxPairsPerDay = m_dayLimitSpin->value();
    m_input.rebuild = m_rebuildCheck->isChecked();
    m_input.ignoreWishes = m_wishesCheck->isChecked();
    m_input.seed = ++m_seed;

    m_generator = std::make_unique<ScheduleGenerator>(m_input);
    m_thread.reset(QThread::create([this] { m_next = m_generator->run(); }));
    connect(m_thread.get(), &QThread::finished, this, &GenerateDialog::onFinished);
    setRunning(true);
    m_thread->start();
}

void GenerateDialog::onFinished() {
    m_thread->wait();
    m_result = std::move(m_next);
    setRunning(false);
    showResult();
}

// Середня кількість вікон на тиждень у всіх груп і викладачів.
QString GenerateDialog::windowsSummary() const {
    const auto records = m_result.kept + m_result.lessons;
    QHash<int, QList<ScheduleRecord>> groups, teachers;
    for (const auto &r : records) {
        groups[r.groupId] << r;
        teachers[r.teacherId] << r;
    }
    const int cycle = Curriculum::weekCycle(records);
    double groupWindows = 0, teacherWindows = 0;
    for (int week = 1; week <= cycle; ++week) {
        for (const auto &own : std::as_const(groups)) groupWindows += ScheduleAnalyzer::findGroupWindows(own, week).size();
        for (const auto &own : std::as_const(teachers)) teacherWindows += ScheduleAnalyzer::findWindows(own, week).size();
    }
    return QString("Вікон на тиждень: у груп %1, у викладачів %2.")
        .arg(Curriculum::pairsText(groupWindows / cycle), Curriculum::pairsText(teacherWindows / cycle));
}

void GenerateDialog::showResult() {
    double unplaced = 0;
    m_unplacedTable->setRowCount(static_cast<int>(m_result.unplaced.size()));
    for (int row = 0; row < m_result.unplaced.size(); ++row) {
        const auto &entry = m_result.unplaced[row];
        unplaced += entry.pairsPerWeek;
        PlanItem item;
        for (const auto &candidate : std::as_const(m_input.plan)) {
            if (candidate.id == entry.planId) item = candidate;
        }
        const QStringList cells = {groupLabel(item.groupNames.join(", "), item.subgroup), item.subjectName, item.teacherName,
                                   Curriculum::pairsText(entry.pairsPerWeek), entry.reason};
        for (int c = 0; c < cells.size(); ++c) {
            auto *cell = new QTableWidgetItem(cells[c]);
            if (c == 3) cell->setTextAlignment(Qt::AlignCenter);
            cell->setToolTip("<p>" + cells[c].toHtmlEscaped() + "</p>");
            m_unplacedTable->setItem(row, c, cell);
        }
    }
    m_unplacedTable->setVisible(!m_result.unplaced.isEmpty());
    const int tableHeight = m_unplacedTable->horizontalHeader()->sizeHint().height() + m_unplacedTable->verticalHeader()->length() + 2 * m_unplacedTable->frameWidth();
    m_unplacedTable->setFixedHeight(qMin(170, tableHeight + 2));

    m_writeBtn->setEnabled(!m_result.lessons.isEmpty());
    showGroup();
    if (m_result.lessons.isEmpty() && m_result.unplaced.isEmpty()) {
        m_summaryLabel->setText(m_input.rebuild ? QString("Усі пари плану закріплено, тому складати заново нічого.") : kAllPlaced);
        return;
    }
    m_summaryLabel->setText(QString("Поставлено пар на тиждень: %1 з %2. ").arg(Curriculum::pairsText(m_result.placedPairs),
                                                                              Curriculum::pairsText(m_result.placedPairs + unplaced))
                            + windowsSummary());
    const QString cycle = ScheduleAnalyzer::cycleChange(m_input.schedule, m_result.kept + m_result.lessons);
    if (!cycle.isEmpty()) m_summaryLabel->setText(m_summaryLabel->text() + kNewLine + cycle);
}

void GenerateDialog::showGroup() {
    auto &db = DatabaseManager::instance();
    const int groupId = m_groupCombo->currentData().toInt();
    QList<ScheduleRecord> records;
    for (const auto &r : m_result.kept + m_result.lessons) {
        if (r.groupId == groupId) records << r;
    }
    m_grid->setBells(db.getBellSchedule(), m_input.days, db.saturdayPeriod(), db.studyBreaks());
    m_grid->showRecords(records, ViewMode::Group, ScheduleFilter(), true, 0);
}

void GenerateDialog::onWriteClicked() {
    QString error;
    bool saved = false;
    {
        const UndoStep step("складання розкладу за планом");
        saved = DatabaseManager::instance().replaceRecords(m_result.removedIds, m_result.lessons, error);
    }
    if (saved) {
        accept();
        return;
    }
    Messages::critical(this, "Розклад не записано", error + kNewLine + "Розклад лишився таким, як був. Якщо його щойно змінили в іншому вікні програми, складіть варіант ще раз.");
}
