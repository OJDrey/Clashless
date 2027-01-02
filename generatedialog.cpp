#include "generatedialog.h"
#include "language.h"
#include "curriculum.h"
#include "lineicon.h"
#include "messages.h"
#include "theme.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

namespace {
QString allPlaced() {
    return Lang::tr("Увесь план уже є в розкладі. Щоб скласти його заново, поставте позначку вище.");
}

QTableWidget *makeTable(const QStringList &headers, QWidget *parent) {
    auto *table = new QTableWidget(0, static_cast<int>(headers.size()), parent);
    table->setHorizontalHeaderLabels(headers);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->hide();
    return table;
}

void setCell(QTableWidget *table, int row, int column, const QString &text, bool centered) {
    auto *cell = new QTableWidgetItem(text);
    if (centered) cell->setTextAlignment(Qt::AlignCenter);
    cell->setToolTip("<p>" + text.toHtmlEscaped() + "</p>");
    table->setItem(row, column, cell);
}

// Таблиця заввишки зі свої рядки, але не вища за maxHeight.
void fitHeight(QTableWidget *table, int maxHeight) {
    const int height = table->horizontalHeader()->sizeHint().height() + table->verticalHeader()->length() + 2 * table->frameWidth();
    table->setFixedHeight(qMin(maxHeight, height + 2));
}

double unplacedPairs(const GeneratorResult &result) {
    double pairs = 0;
    for (const auto &entry : result.unplaced) pairs += entry.pairsPerWeek;
    return pairs;
}

// Варіанти можна порівнювати й записувати, лише поки план і розклад, з яких їх складено, не змінилися.
bool sameSource(const GeneratorInput &a, const GeneratorInput &b) {
    return std::equal(a.schedule.cbegin(), a.schedule.cend(), b.schedule.cbegin(), b.schedule.cend(),
                      [](const ScheduleRecord &x, const ScheduleRecord &y) { return x.id == y.id && x.pinned == y.pinned && x.lessonType == y.lessonType && x.typeHidden == y.typeHidden && x.groupId == y.groupId && sameLesson(x, y); })
           && std::equal(a.plan.cbegin(), a.plan.cend(), b.plan.cbegin(), b.plan.cend(), [](const PlanItem &x, const PlanItem &y) {
                  return x.id == y.id && x.groupIds == y.groupIds && x.subjectId == y.subjectId && x.teacherId == y.teacherId
                         && x.classroomId == y.classroomId && x.subgroup == y.subgroup && x.pairsPerTwoWeeks == y.pairsPerTwoWeeks
                         && x.lessonType == y.lessonType && x.neededRoomType() == y.neededRoomType();
              });
}
}

GenerateDialog::GenerateDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Складання розкладу за планом"));
    resize(1060, 720);

    auto &db = DatabaseManager::instance();
    const int pairs = qMax(1, static_cast<int>(db.getBellSchedule().size()));

    const bool saturday = db.studyDays() == MaxWeekDays;
    const SaturdayPeriod saturdays = db.saturdayPeriod();
    QString text = Lang::tr("Програма поставить пари плану, яких ще немає в розкладі, з понеділка до %1. "
                           "Враховуються потоки, підгрупи, тижні, місця в аудиторіях і побажання викладачів: у час «не може» пар не буде, а в «небажано» лише коли інакше гірше. "
                           "У розклад нічого не потрапить, доки ви не натиснете «Записати в розклад».")
                       .arg(saturday ? Lang::tr("суботи") : Lang::tr("п'ятниці"));
    if (saturday && saturdays.isLimited()) {
        text += Lang::tr(" Суботи навчальні лише %1, а решту семестру пар, поставлених на суботу, не буде.").arg(saturdays.text());
    }
    qsizetype missing = 0;
    for (const auto &subjects : Curriculum::missingInPlan(db.getGroupSubjects(), db.getPlanItems())) missing += subjects.size();
    if (missing > 0) text += Lang::tr(" Для частини предметів груп у плані ще немає рядків (%1), тому їхніх пар програма не поставить.").arg(missing);
    auto *hint = new QLabel(text, this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    m_rebuildCheck = new QCheckBox(Lang::tr("Скласти заново й ті пари плану, що вже є в розкладі (закріплені лишаться на місці)"), this);
    m_dayLimitSpin = new QSpinBox(this);
    m_dayLimitSpin->setRange(1, pairs);
    m_dayLimitSpin->setValue(qMin(4, pairs));
    m_teacherLimitSpin = new QSpinBox(this);
    m_teacherLimitSpin->setRange(0, pairs);
    m_teacherLimitSpin->setSpecialValueText(Lang::tr("без обмеження"));
    auto *limitLayout = new QHBoxLayout();
    limitLayout->addWidget(new QLabel(Lang::tr("Найбільше пар на день для групи:"), this));
    limitLayout->addWidget(m_dayLimitSpin);
    limitLayout->addSpacing(12);
    limitLayout->addWidget(new QLabel(Lang::tr("для викладача:"), this));
    limitLayout->addWidget(m_teacherLimitSpin);
    limitLayout->addStretch(1);

    m_startBtn = new QPushButton(this);
    m_stopBtn = new QPushButton(Lang::tr("Зупинити"), this);
    m_stopBtn->setToolTip(Lang::tr("Показати найкраще зі знайденого"));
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

    m_variantsTable = makeTable({Lang::tr("Варіант"), Lang::tr("Поставлено пар"), Lang::tr("Вікон у груп"), Lang::tr("Вікон у викладачів"), Lang::tr("Пар у небажаний час"), Lang::tr("Умови")}, this);
    m_unplacedTable = makeTable({Lang::tr("Групи"), Lang::tr("Предмет"), Lang::tr("Викладач"), Lang::tr("Пар на тиждень"), Lang::tr("Чому не поставлено")}, this);

    m_groupCombo = new NameCombo(this);
    m_grid = new ScheduleGrid(this);
    auto *groupLayout = new QHBoxLayout();
    groupLayout->addWidget(new QLabel(Lang::tr("Розклад групи:"), this));
    groupLayout->addWidget(m_groupCombo);
    groupLayout->addStretch(1);

    m_writeBtn = new QPushButton(LineIcon::get("save"), Lang::tr("Записати в розклад"), this);
    m_writeBtn->setEnabled(false);
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(m_writeBtn);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(hint);
    mainLayout->addWidget(m_rebuildCheck);
    mainLayout->addLayout(limitLayout);
    mainLayout->addLayout(startLayout);
    mainLayout->addWidget(m_variantsTable);
    mainLayout->addWidget(m_summaryLabel);
    mainLayout->addWidget(m_unplacedTable);
    mainLayout->addLayout(groupLayout);
    mainLayout->addWidget(m_grid, 1);
    mainLayout->addLayout(bottomLayout);

    connect(m_startBtn, &QPushButton::clicked, this, &GenerateDialog::onStartClicked);
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { m_generator->stop(); });
    connect(m_groupCombo, &QComboBox::currentIndexChanged, this, &GenerateDialog::showGroup);
    connect(m_variantsTable, &QTableWidget::itemSelectionChanged, this, &GenerateDialog::showVariant);
    connect(m_writeBtn, &QPushButton::clicked, this, &GenerateDialog::onWriteClicked);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_timer, &QTimer::timeout, this, [this] { m_progress->setValue(m_generator->progress()); });

    // До першого складання показуємо розклад, який є зараз. Про збій читання скаже кнопка «Скласти».
    if (loadInput(m_shown.input)) {
        m_shown.result.kept = m_shown.input.schedule;
        const auto placed = Curriculum::cover(m_shown.input.plan, m_shown.input.schedule).placed;
        double missing = 0;
        QSet<int> planned;
        for (const auto &item : std::as_const(m_shown.input.plan)) {
            missing += qMax(0, Curriculum::neededPerFourWeeks(item) - placed.value(item.id)) / 4.0;
            planned.unite(QSet<int>(item.groupIds.cbegin(), item.groupIds.cend()));
        }
        for (const auto &g : std::as_const(m_shown.input.groups)) {
            if (planned.contains(g.id)) m_groupCombo->addItem(g.name, g.id);
        }
        m_summaryLabel->setText(missing > 0 ? Lang::tr("Лишилося поставити пар на тиждень: %1.").arg(Curriculum::pairsText(missing)) : allPlaced());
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
    m_startBtn->setText(first ? Lang::tr("Скласти") : Lang::tr("Ще один варіант"));
    m_startBtn->setIcon(first ? LineIcon::get("generate", QPalette::HighlightedText) : LineIcon::get("refresh"));
    ThemeManager::setRole(m_startBtn, first ? "primary" : "");
    ThemeManager::setRole(m_writeBtn, first ? "" : "primary");
    m_writeBtn->setIcon(first ? LineIcon::get("save") : LineIcon::get("save", QPalette::HighlightedText));
    for (QWidget *widget : QList<QWidget *>{m_startBtn, m_rebuildCheck, m_dayLimitSpin, m_teacherLimitSpin, m_variantsTable}) widget->setEnabled(!running);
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

bool GenerateDialog::loadInput(GeneratorInput &input) const {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    input = GeneratorInput();
    input.plan = db.getPlanItems();
    input.schedule = db.getAllScheduleRecords();
    input.groups = db.getGroups();
    input.rooms = db.getClassrooms();
    for (const auto &bell : db.getBellSchedule()) input.pairs << bell.pairNumber;
    for (const auto &teacher : db.getTeachers()) input.wishes.insert(teacher.id, db.getTeacherWishes(teacher.id));
    input.days = db.studyDays();
    return db.readError().isEmpty();
}

void GenerateDialog::onStartClicked() {
    GeneratorInput input;
    if (!loadInput(input)) {
        Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(DatabaseManager::instance().readError()));
        return;
    }
    if (!m_variants.isEmpty() && !sameSource(m_variants.last().input, input)) {
        Messages::information(this, Lang::tr("Складання розкладу"), Lang::tr("План або розклад змінили в іншому вікні програми, тому попередні варіанти вже не підходять. "
                                                          "Програма складе нові."));
        m_variants.clear();
        const QSignalBlocker blocker(m_variantsTable);
        m_variantsTable->setRowCount(0);
    }
    input.maxPairsPerDay = m_dayLimitSpin->value();
    input.maxTeacherPairsPerDay = m_teacherLimitSpin->value();
    input.rebuild = m_rebuildCheck->isChecked();
    input.seed = ++m_seed;
    m_next = Variant{input, {}};

    m_generator = std::make_unique<ScheduleGenerator>(m_next.input);
    m_thread.reset(QThread::create([this] { m_next.result = m_generator->run(); }));
    connect(m_thread.get(), &QThread::finished, this, &GenerateDialog::onFinished);
    setRunning(true);
    m_thread->start();
}

void GenerateDialog::onFinished() {
    m_thread->wait();
    m_variants << std::move(m_next);
    setRunning(false);
    addVariantRow(m_variants.last());
    m_variantsTable->selectRow(m_variantsTable->rowCount() - 1);
}

void GenerateDialog::addVariantRow(const Variant &variant) {
    const ScheduleQuality quality = scheduleQuality(variant.result);
    const double placed = variant.result.placedPairs;
    const QStringList cells = {QString::number(m_variants.size()),
                               Lang::tr("%1 з %2").arg(Curriculum::pairsText(placed), Curriculum::pairsText(placed + unplacedPairs(variant.result))),
                               Curriculum::pairsText(quality.groupWindows), Curriculum::pairsText(quality.teacherWindows), Curriculum::pairsText(quality.unwantedPairs),
                               Lang::tr("на день: групі до %1, викладачу %2").arg(variant.input.maxPairsPerDay)
                                       .arg(variant.input.maxTeacherPairsPerDay > 0 ? Lang::tr("до %1").arg(variant.input.maxTeacherPairsPerDay) : Lang::tr("без обмеження"))
                                   + (variant.input.rebuild ? Lang::tr("; складено заново") : "")};
    const QSignalBlocker blocker(m_variantsTable);
    const int row = m_variantsTable->rowCount();
    m_variantsTable->setRowCount(row + 1);
    for (int column = 0; column < cells.size(); ++column) setCell(m_variantsTable, row, column, cells[column], column < 5);
    fitHeight(m_variantsTable, 130);
    m_variantsTable->show();
}

void GenerateDialog::showVariant() {
    const auto rows = m_variantsTable->selectionModel()->selectedRows();
    if (rows.isEmpty() || rows.first().row() >= m_variants.size()) return;
    m_shown = m_variants[rows.first().row()];
    showResult();
}

void GenerateDialog::showResult() {
    const auto &result = m_shown.result;
    m_unplacedTable->setRowCount(static_cast<int>(result.unplaced.size()));
    for (int row = 0; row < result.unplaced.size(); ++row) {
        const auto &entry = result.unplaced[row];
        PlanItem item;
        for (const auto &candidate : std::as_const(m_shown.input.plan)) {
            if (candidate.id == entry.planId) item = candidate;
        }
        const QStringList cells = {groupLabel(item.groupNames.join(", "), item.subgroup), subjectWithType(item.subjectName, item.shownType()), item.teacherName,
                                   Curriculum::pairsText(entry.pairsPerWeek), entry.reason};
        for (int column = 0; column < cells.size(); ++column) setCell(m_unplacedTable, row, column, cells[column], column == 3);
    }
    m_unplacedTable->setVisible(!result.unplaced.isEmpty());
    fitHeight(m_unplacedTable, 170);

    m_writeBtn->setEnabled(!result.lessons.isEmpty());
    showGroup();
    if (result.lessons.isEmpty() && result.unplaced.isEmpty()) {
        m_summaryLabel->setText(m_shown.input.rebuild ? Lang::tr("Усі пари плану закріплено, тому складати заново нічого.") : allPlaced());
        return;
    }
    QString text = Lang::tr("Показано варіант %1 з %2. Числа в таблиці - у середньому на тиждень. У розклад потрапить вибраний варіант.")
                       .arg(m_variantsTable->currentRow() + 1).arg(m_variants.size());
    const QString cycle = ScheduleAnalyzer::cycleChange(m_shown.input.schedule, result.kept + result.lessons);
    if (!cycle.isEmpty()) text += kNewLine + cycle;
    m_summaryLabel->setText(text);
}

void GenerateDialog::showGroup() {
    auto &db = DatabaseManager::instance();
    const int groupId = m_groupCombo->currentData().toInt();
    QList<ScheduleRecord> records;
    for (const auto &r : m_shown.result.kept + m_shown.result.lessons) {
        if (r.groupId == groupId) records << r;
    }
    m_grid->setBells(db.getBellSchedule(), m_shown.input.days, db.saturdayPeriod(), db.studyBreaks());
    m_grid->showRecords(records, ViewMode::Group, ScheduleFilter(), true, 0);
}

void GenerateDialog::onWriteClicked() {
    QString error;
    bool saved = false;
    {
        const UndoStep step(Lang::tr("складання розкладу за планом"));
        saved = DatabaseManager::instance().replaceRecords(m_shown.result.removedIds, m_shown.result.lessons, error);
    }
    if (saved) {
        accept();
        return;
    }
    Messages::critical(this, Lang::tr("Розклад не записано"), error + kNewLine + Lang::tr("Розклад лишився таким, як був. Якщо його щойно змінили в іншому вікні програми, складіть варіант ще раз."));
}
