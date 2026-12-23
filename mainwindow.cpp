#include "mainwindow.h"
#include "theme.h"
#include "lineicon.h"
#include "lessonactions.h"
#include "lessonchangesdialog.h"
#include "namecombo.h"
#include "plandialog.h"
#include "referenceconfigs.h"
#include "generatedialog.h"
#include "groupsubjectsdialog.h"
#include "conflictreportdialog.h"
#include "daysoffdialog.h"
#include "roomloaddialog.h"
#include "saturdaydialog.h"
#include "studycalendar.h"
#include "substitutionsdialog.h"
#include "workloaddialog.h"
#include "version.h"
#include "weekcycle.h"
#include "weekdialog.h"
#include <QActionGroup>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QStatusBar>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setupUi();
    loadEntities(0);
    m_grid->setFocus();

    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        DatabaseManager::instance().clearReadError();
        updateCurrentWeekInfo();
        m_grid->refreshHighlight();
        // Програму можуть не закривати кілька днів.
        if (m_copyDay.isValid() && m_copyDay != QDate::currentDate()) makeDailyCopy();
    });
    timer->start(60 * 1000);
}

void MainWindow::setupUi() {
    auto *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);
    auto *mainLayout = new QVBoxLayout(centralWidget);

    m_updates = new UpdateManager(Updater::gitHub(), this);
    setupMenus();

    m_dateLabel = new QLabel(this);
    ThemeManager::setRole(m_dateLabel, "title");
    auto *statusLayout = new QHBoxLayout();
    statusLayout->addWidget(m_dateLabel, 1);
    m_weekCaption = new QLabel(this);
    ThemeManager::setRole(m_weekCaption, "secondary");
    statusLayout->addWidget(m_weekCaption);
    for (int i = 0; i < 4; ++i) {
        m_weekLabels[i] = new QLabel(weekTypeName(i + 1), this);
        statusLayout->addWidget(m_weekLabels[i]);
    }
    m_datesBtn = new QPushButton(LineIcon::get("calendar-once"), QString(), this);
    m_datesBtn->setAccessibleName("Тиждень за датами");
    m_datesBtn->setToolTip("Розклад певного тижня із замінами, разовими змінами й святами");
    connect(m_datesBtn, &QPushButton::clicked, this, &MainWindow::onOpenWeek);
    statusLayout->addWidget(m_datesBtn);

    m_readErrorLabel = new QLabel(this);
    m_readErrorLabel->setTextFormat(Qt::PlainText);
    m_readErrorLabel->setWordWrap(true);
    m_readErrorLabel->hide();
    ThemeManager::setRole(m_readErrorLabel, "error");

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(LineIcon::get("group"), "Група", 0);
    m_modeCombo->addItem(LineIcon::get("teacher"), "Викладач", 1);
    m_modeCombo->addItem(LineIcon::get("room"), "Аудиторія", 2);

    m_entityLabel = new QLabel("Група:", this);
    m_entityCombo = new NameCombo(this);

    m_weekFilterCombo = new QComboBox(this);
    m_weekFilterCombo->addItem("Усі тижні (повний розклад)", 0);
    for (int w = 1; w <= 4; ++w) {
        m_weekFilterCombo->addItem(weekTypeName(w), w);
    }

    m_windowsCheck = new QCheckBox("Показати вікна", this);
    m_windowsLabel = new QLabel(this);
    ThemeManager::setRole(m_windowsLabel, "strong");

    m_addBtn = new QPushButton(LineIcon::get("plus", QPalette::HighlightedText), "Додати пару", this);
    ThemeManager::setRole(m_addBtn, "primary");
    m_deleteBtn = new QPushButton(LineIcon::get("trash"), "Видалити пару", this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel("Перегляд:", this));
    topLayout->addWidget(m_modeCombo);
    topLayout->addWidget(m_entityLabel);
    topLayout->addWidget(m_entityCombo, 1);
    topLayout->addWidget(new QLabel("Тиждень:", this));
    topLayout->addWidget(m_weekFilterCombo);
    topLayout->addWidget(m_windowsCheck);
    topLayout->addWidget(m_windowsLabel);
    topLayout->addWidget(m_addBtn);
    topLayout->addWidget(m_deleteBtn);

    m_filterBar = new FilterBar(this);
    m_grid = new ScheduleGrid(this);
    m_grid->setMovable(true);
    // Повідомлення про дії на кілька секунд заступають цю підказку.
    auto *gridHint = new QLabel("Подвійний клік відкриває пару, перетягування мишею переносить її в інший час, права кнопка показує меню", this);
    ThemeManager::setRole(gridHint, "secondary");
    gridHint->setContentsMargins(4, 0, 0, 0);  // повідомлення починаються з того самого місця
    statusBar()->addWidget(gridHint);
    statusBar()->setSizeGripEnabled(false);

    mainLayout->addWidget(m_updates->bar());
    mainLayout->addLayout(statusLayout);
    // Окремий рядок із переносом: довга назва свята поруч із датою розширила б вікно.
    m_breakLabel = new QLabel(this);
    m_breakLabel->setTextFormat(Qt::PlainText);
    m_breakLabel->setWordWrap(true);
    m_breakLabel->hide();
    ThemeManager::setRole(m_breakLabel, "strong");
    mainLayout->addWidget(m_breakLabel);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_filterBar);
    mainLayout->addWidget(m_readErrorLabel);
    mainLayout->addWidget(m_grid);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onModeChanged);
    connect(m_entityCombo, &QComboBox::currentIndexChanged, this, &MainWindow::refreshScheduleTable);
    connect(m_weekFilterCombo, &QComboBox::currentIndexChanged, this, &MainWindow::refreshScheduleTable);
    connect(m_windowsCheck, &QCheckBox::toggled, this, &MainWindow::refreshScheduleTable);
    connect(m_filterBar, &FilterBar::filterChanged, this, &MainWindow::refreshScheduleTable);
    connect(m_addBtn, &QPushButton::clicked, this, &MainWindow::onAddEntryClicked);
    connect(m_deleteBtn, &QPushButton::clicked, this, &MainWindow::onDeleteEntryClicked);
    connect(m_grid, &QTableWidget::cellDoubleClicked, this, &MainWindow::onCellDoubleClicked);
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_grid, &QWidget::customContextMenuRequested, this, &MainWindow::showLessonMenu);
    connect(m_grid, &ScheduleGrid::lessonPicked, this, &MainWindow::onLessonPicked);
    connect(m_grid, &ScheduleGrid::lessonDropped, this, &MainWindow::onLessonDropped);
}

void MainWindow::setupMenus() {
    QMenu *fileMenu = menuBar()->addMenu("Файл");
    fileMenu->addAction(LineIcon::get("file"), "Експорт поточного розкладу у PDF...", this, &MainWindow::onExportPdf);
    fileMenu->addAction(LineIcon::get("file"), "Експорт розкладів усіх груп в один PDF...", this, &MainWindow::onExportAllGroupsPdf);
    fileMenu->addAction(LineIcon::get("table"), "Експорт поточного розкладу в Excel / CSV...", this, &MainWindow::onExportTable);
    fileMenu->addAction(LineIcon::get("export"), "Експорт розкладу всіх груп (дані для імпорту)...", this, &MainWindow::onExportAllData);
    fileMenu->addAction(LineIcon::get("calendar-export"), "Експорт у календар (.ics)...", this, &MainWindow::onExportCalendar);
    fileMenu->addAction(LineIcon::get("globe"), "Сторінка розкладу для сайту...", this, &MainWindow::onExportSite);
    fileMenu->addAction(LineIcon::get("import"), "Імпорт розкладу з Excel / CSV...", this, &MainWindow::onImportSchedule);
    fileMenu->addSeparator();
    QAction *printAction = fileMenu->addAction(LineIcon::get("printer"), "Друк поточного розкладу...", this, &MainWindow::onPrint);
    printAction->setShortcut(QKeySequence::Print);
    fileMenu->addAction(LineIcon::get("printer"), "Друк розкладів усіх груп...", this, &MainWindow::onPrintAllGroups);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("save"), "Резервна копія бази даних...", this, &MainWindow::onBackupDatabase);
    fileMenu->addAction(LineIcon::get("restore"), "Відновити базу з копії...", this, &MainWindow::onRestoreDatabase);
    fileMenu->addAction(LineIcon::get("archive"), "Автоматичні копії...", this, &MainWindow::onOpenAutoBackups);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("exit"), "Вийти", this, &QWidget::close);

    QMenu *editMenu = menuBar()->addMenu("Правка");
    m_undoAction = editMenu->addAction(LineIcon::get("undo"), "Скасувати", this, &MainWindow::onUndo);
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction = editMenu->addAction(LineIcon::get("redo"), "Повернути", this, &MainWindow::onRedo);
    m_redoAction->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
    editMenu->addSeparator();
    QAction *pinAction = editMenu->addAction(LineIcon::get("pin"), "Закріпити або відкріпити пару", this, &MainWindow::onTogglePin);
    pinAction->setShortcut(QKeySequence("Ctrl+L"));

    QMenu *dataMenu = menuBar()->addMenu("Керування даними");
    addReferenceAction(dataMenu, "group", "Групи...", ReferenceConfigs::groups);
    addReferenceAction(dataMenu, "book", "Предмети...", ReferenceConfigs::subjects);
    addReferenceAction(dataMenu, "teacher", "Викладачі...", ReferenceConfigs::teachers);
    addReferenceAction(dataMenu, "room", "Аудиторії...", ReferenceConfigs::classrooms);
    dataMenu->addSeparator();
    dataMenu->addAction(LineIcon::get("subjects"), "Предмети груп...", this, &MainWindow::onOpenGroupSubjects);
    dataMenu->addAction(LineIcon::get("plan"), "Навчальний план...", this, &MainWindow::onOpenPlan);
    dataMenu->addAction(LineIcon::get("generate"), "Скласти розклад...", this, &MainWindow::onGenerateSchedule);
    dataMenu->addAction(LineIcon::get("swap"), "Заміни викладачів...", this, &MainWindow::onOpenSubstitutions);
    dataMenu->addAction(LineIcon::get("calendar-once"), "Разові зміни пар...", this, &MainWindow::onOpenLessonChanges);
    dataMenu->addAction(LineIcon::get("bell"), "Розклад дзвінків...", this, &MainWindow::onOpenBellsDialog);

    QMenu *reportsMenu = menuBar()->addMenu("Звіти");
    QAction *weekAction = reportsMenu->addAction(LineIcon::get("calendar-once"), "Розклад на тиждень за датами...", this, &MainWindow::onOpenWeek);
    weekAction->setShortcut(QKeySequence("Ctrl+T"));
    reportsMenu->addSeparator();
    reportsMenu->addAction(LineIcon::get("chart"), "Навантаження викладачів...", this, &MainWindow::onShowWorkload);
    reportsMenu->addAction(LineIcon::get("chart"), "Завантаженість аудиторій...", this, &MainWindow::onShowRoomLoad);
    reportsMenu->addAction(LineIcon::get("warning"), "Перевірка конфліктів розкладу...", this, &MainWindow::onShowConflicts);

    QMenu *settingsMenu = menuBar()->addMenu("Налаштування");
    QMenu *themeMenu = settingsMenu->addMenu(LineIcon::get("palette"), "Тема оформлення");
    auto *themeGroup = new QActionGroup(this);

    for (const ThemeCategory category : {ThemeCategory::Light, ThemeCategory::Dark, ThemeCategory::Other}) {
        QMenu *categoryMenu = themeMenu->addMenu(ThemePalette::categoryName(category));
        for (const auto &theme : ThemePalette::all()) {
            if (theme.category != category) continue;
            QAction *action = categoryMenu->addAction(ThemeManager::swatch(theme), theme.name);
            action->setCheckable(true);
            action->setActionGroup(themeGroup);
            // Біля значка позначку вибору майже не видно, тому поточну тему виділено жирним.
            connect(action, &QAction::toggled, action, [action](bool on) {
                QFont font = action->font();
                font.setBold(on);
                action->setFont(font);
            });
            action->setChecked(theme.id == ThemeManager::saved());
            connect(action, &QAction::triggered, this, [id = theme.id] {
                ThemeManager::save(id);
                ThemeManager::apply(id);
            });
        }
    }

    settingsMenu->addAction(LineIcon::get("calendar"), "Початок і кінець семестру...", this, &MainWindow::onSetSemester);
    settingsMenu->addAction(LineIcon::get("calendar-off"), "Свята й канікули...", this, &MainWindow::onSetDaysOff);
    settingsMenu->addAction(LineIcon::get("saturday"), "Навчальні суботи...", this, &MainWindow::onSetSaturdays);
    settingsMenu->addAction(LineIcon::get("refresh"), "Оновлення...", m_updates, &UpdateManager::openDialog);

    QMenu *helpMenu = menuBar()->addMenu("Довідка");
    QAction *guideAction = helpMenu->addAction(LineIcon::get("question"), "Інструкція", this, &MainWindow::onOpenUserGuide);
    guideAction->setShortcut(QKeySequence("F1"));
    helpMenu->addAction(LineIcon::get("info"), "Про програму...", this, &MainWindow::onOpenAboutDialog);
}

void MainWindow::addReferenceAction(QMenu *menu, const QString &icon, const QString &text, std::function<ReferenceConfig()> makeConfig) {
    menu->addAction(LineIcon::get(icon), text, this, [this, makeConfig] {
        ReferenceDialog dlg(makeConfig(), this);
        if (!readSucceeded()) return;
        dlg.exec();
        loadEntities(currentEntityId());
    });
}

ViewMode MainWindow::currentMode() const {
    return static_cast<ViewMode>(m_modeCombo->currentData().toInt());
}

int MainWindow::currentEntityId() const {
    return m_entityCombo->currentData().toInt();
}

// Вікно з непрочитаними даними не відкриваємо, а файл із них не пишемо: вони були б порожні або неповні.
bool MainWindow::readSucceeded() {
    const QString error = DatabaseManager::instance().readError();
    if (error.isEmpty()) return true;
    Messages::critical(this, "Помилка", Messages::readFailure(error));
    return false;
}

bool MainWindow::ensureEntitySelected() {
    // Перечитуємо, щоб після збою не працювати з неповним розкладом, який лишився на екрані.
    if (currentEntityId() > 0) {
        // Оновлення таблиці скидає вибір клітинки, а з неї беруться день і пара нового заняття.
        const auto selected = m_grid->selectionModel()->selectedIndexes();
        const int row = selected.isEmpty() ? -1 : selected.first().row();
        const int column = selected.isEmpty() ? -1 : selected.first().column();
        refreshScheduleTable();
        if (row >= 0) m_grid->setCurrentCell(row, column);
    } else {
        loadEntities();
    }
    if (!readSucceeded()) return false;
    if (currentEntityId() > 0) return true;
    Messages::warning(this, "Увага", "Список порожній або нічого не вибрано. Додайте записи у меню «Керування даними».");
    return false;
}

void MainWindow::onModeChanged() {
    m_lastIds[m_previousMode] = currentEntityId();
    m_previousMode = m_modeCombo->currentIndex();
    loadEntities(m_lastIds[m_previousMode]);
}

void MainWindow::loadEntities(int preferredId) {
    const ViewMode mode = currentMode();
    auto &db = DatabaseManager::instance();
    db.clearReadError();

    {
        const QSignalBlocker blocker(m_entityCombo);
        m_entityCombo->clear();

        switch (mode) {
        case ViewMode::Group:
            m_entityLabel->setText("Група:");
            for (const auto &g : db.getGroups()) m_entityCombo->addItem(g.name, g.id);
            break;
        case ViewMode::Teacher:
            m_entityLabel->setText("Викладач:");
            for (const auto &t : db.getTeachers()) m_entityCombo->addItem(t.name, t.id);
            break;
        case ViewMode::Classroom:
            m_entityLabel->setText("Аудиторія:");
            for (const auto &r : db.getClassrooms()) m_entityCombo->addItem(QString("Ауд. %1").arg(r.roomNumber), r.id);
            break;
        }

        const int index = m_entityCombo->findData(preferredId);
        if (index >= 0) m_entityCombo->setCurrentIndex(index);
    }

    m_windowsCheck->setEnabled(mode != ViewMode::Classroom);
    m_filterBar->reloadLists();
    showSchedule();
}

void MainWindow::showGroup(int groupId) {
    m_lastIds[0] = groupId;
    if (m_modeCombo->currentIndex() != 0) {
        m_modeCombo->setCurrentIndex(0);
    } else {
        loadEntities(groupId);
    }
}

void MainWindow::updateCurrentWeekInfo() {
    const QDate today = QDate::currentDate();
    const QString day = QLocale(QLocale::Ukrainian).toString(today, "dddd, d MMMM yyyy");
    m_dateLabel->setText(day.left(1).toUpper() + day.mid(1));
    m_breakLabel->setText(m_breaks.reason(today));
    m_breakLabel->setVisible(m_breaks.includes(today));

    // Пари 3-го чи 4-го тижня роблять цикл чотиритижневим; без них чергуються чисельник і знаменник.
    auto &db = DatabaseManager::instance();
    const int cycle = qMax(2, ScheduleAnalyzer::cycleLength(db.maxWeekType()));
    const int week = WeekCycle::weekNumber(today, WeekCycle::semesterStart(), cycle);
    if (!db.readError().isEmpty()) return;

    // Поруч із чотирма тижнями напис на кнопці розширив би вікно понад його звичайний розмір.
    m_datesBtn->setText(cycle > 2 ? QString() : QString("Тиждень за датами..."));
    m_weekCaption->setText(cycle > 2 ? "Поточний тиждень із чотирьох:" : "Поточний тиждень:");
    const QString hint = cycle > 2 ? "<p>У розкладі є пари 3-го чи 4-го тижня, тому цикл триває чотири тижні. Пари чисельника проходять "
                                     "лише 1-го тижня з чотирьох, а пари знаменника лише 2-го.</p>"
                                   : "<p>Чисельник і знаменник чергуються. Якщо додати пару 3-го чи 4-го тижня, цикл стане чотиритижневим "
                                     "для всього розкладу.</p>";
    m_weekCaption->setToolTip(hint);
    for (int i = 0; i < 4; ++i) {
        m_weekLabels[i]->setToolTip(hint);
        ThemeManager::setRole(m_weekLabels[i], i + 1 == week ? "weekNow" : "week");
        m_weekLabels[i]->setVisible(i < cycle);
    }
}

void MainWindow::refreshScheduleTable() {
    DatabaseManager::instance().clearReadError();
    showSchedule();
}

void MainWindow::showSchedule() {
    const ViewMode mode = currentMode();
    const int id = currentEntityId();
    const int week = m_weekFilterCombo->currentData().toInt();

    m_bells = DatabaseManager::instance().getBellSchedule();
    m_days = DatabaseManager::instance().studyDays();
    m_saturdays = DatabaseManager::instance().saturdayPeriod();
    m_breaks = DatabaseManager::instance().studyBreaks();
    m_grid->setBells(m_bells, m_days, m_saturdays, m_breaks);

    m_records = id > 0 ? DatabaseManager::instance().getScheduleForEntity(entityOf(mode), id, week)
                       : QList<ScheduleRecord>();
    const auto wishes = id > 0 && mode == ViewMode::Teacher ? DatabaseManager::instance().getTeacherWishes(id) : TeacherWishes();

    const bool windows = m_windowsCheck->isChecked() && mode != ViewMode::Classroom;
    m_grid->showRecords(m_records, mode, m_filterBar->filter(), windows, week, wishes);
    m_windowsLabel->setText(windows ? QString("Вікон: %1").arg(m_grid->windowsCount()) : QString());
    updateCurrentWeekInfo();
    updateUndoActions();

    const QString error = DatabaseManager::instance().readError();
    m_readErrorLabel->setText(Messages::readFailure(error) + " Показаний розклад може бути неповним.");
    m_readErrorLabel->setVisible(!error.isEmpty());
}

int MainWindow::pickRecordId(int row, int column, const QString &title, const QString &prompt) {
    const QVariantList ids = m_grid->recordIdsAt(row, column);
    if (ids.isEmpty()) return 0;
    if (ids.size() == 1) return ids.first().toInt();

    const QStringList labels = m_grid->recordLabelsAt(row, column);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, title, prompt, labels, 0, false, &ok);
    if (!ok) return 0;
    return ids.at(qMax(0, labels.indexOf(chosen))).toInt();
}

void MainWindow::openEntryDialog(int recordId, const EntryPreset &cell) {
    const ViewMode mode = currentMode();
    const int id = currentEntityId();

    EntryPreset preset = cell;
    if (mode == ViewMode::Teacher) preset.teacherId = id;
    if (mode == ViewMode::Classroom) preset.classroomId = id;

    DatabaseManager::instance().clearReadError();
    AddEntryDialog dlg(mode == ViewMode::Group ? id : 0, this, recordId, preset);
    if (!readSucceeded()) return;
    if (dlg.exec() == QDialog::Accepted) {
        refreshScheduleTable();
        announceChange();
    }
}

EntryPreset MainWindow::presetForCell(int row, int column) const {
    EntryPreset preset;
    preset.day = column + 1;
    preset.pair = m_grid->pairNumberAt(row);

    QList<ScheduleRecord> inCell;
    for (const auto &r : m_records) {
        if (r.dayOfWeek == preset.day && r.pairNumber == preset.pair) inCell.append(r);
    }
    // Поруч із парою підгрупи найчастіше додають паралельну пару іншої.
    const auto parallel = currentMode() == ViewMode::Group ? ScheduleAnalyzer::suggestedParallel(inCell)
                                                           : ScheduleAnalyzer::ParallelLesson();
    if (parallel.subgroup > 0) {
        preset.weekType = parallel.weekType;
        preset.subgroup = parallel.subgroup;
        return preset;
    }
    preset.weekType = ScheduleAnalyzer::suggestedWeek(inCell, m_weekFilterCombo->currentData().toInt(),
                                                      ScheduleAnalyzer::cycleLength(DatabaseManager::instance().maxWeekType()));
    return preset;
}

void MainWindow::onAddEntryClicked() {
    if (!ensureEntitySelected()) return;
    const auto selected = m_grid->selectionModel()->selectedIndexes();
    EntryPreset preset;
    preset.weekType = m_weekFilterCombo->currentData().toInt();
    if (!selected.isEmpty()) preset = presetForCell(selected.first().row(), selected.first().column());
    openEntryDialog(0, preset);
}

void MainWindow::onCellDoubleClicked(int row, int column) {
    if (currentEntityId() <= 0) return;

    int recordId = 0;
    if (!m_grid->recordIdsAt(row, column).isEmpty()) {
        recordId = pickRecordId(row, column, "Редагування", "Оберіть заняття для редагування:");
        if (recordId <= 0) return;
    }
    openEntryDialog(recordId, presetForCell(row, column));
}

void MainWindow::onDeleteEntryClicked() {
    const int row = m_grid->currentRow();
    const int column = m_grid->currentColumn();
    if (row < 0 || column < 0 || m_grid->recordIdsAt(row, column).isEmpty()) {
        Messages::information(this, "Видалення", "Будь ласка, оберіть комірку розкладу із заняттям для видалення.");
        return;
    }

    const int recordId = pickRecordId(row, column, "Видалення", "Оберіть заняття для видалення:");
    if (recordId > 0) deleteLesson(recordId);
}

void MainWindow::deleteLesson(int recordId) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    QList<int> ids = {recordId};
    ScheduleRecord lesson;
    const auto records = db.getScheduleRecord(recordId, lesson) ? db.getLessonRecords(lesson) : QList<ScheduleRecord>();
    QList<int> all;
    for (const auto &r : records) all << r.id;
    // Без останньої пари 3-го чи 4-го тижня решта пар проходитиме частіше.
    const auto before = db.getAllScheduleRecords();
    auto after = before;
    after.removeIf([&all](const ScheduleRecord &r) { return all.contains(r.id); });
    const QString cycle = ScheduleAnalyzer::cycleChange(before, after);
    if (!readSucceeded()) return;

    if (!records.isEmpty() && isStream(records.first())) {
        QStringList actions = {"В усіх груп"};
        if (currentMode() == ViewMode::Group) actions.prepend("Лише в " + m_entityCombo->currentText());
        const int action = Messages::choose(this, "Видалення",
                                            "Це потокова пара: " + lessonGroups(records.first()) + ". У кого її видалити?", actions);
        if (action < 0) return;
        if (action == actions.size() - 1) {
            ids = all;
            if (!cycle.isEmpty() && Messages::question(this, "Підтвердження", cycle + " Видалити пару?") != QMessageBox::Yes) return;
        }
    } else {
        const auto answer = Messages::question(this, "Підтвердження",
                                               "Ви дійсно бажаєте видалити обране заняття з розкладу?"
                                                   + (cycle.isEmpty() ? QString() : QString(kNewLine) + kNewLine + cycle),
                                               QMessageBox::Yes | QMessageBox::No);
        if (answer != QMessageBox::Yes) return;
    }

    ScheduleRecord deleted = lesson;
    for (const auto &r : records) {
        if (r.id == recordId) deleted = r;
    }
    if (ids.size() < records.size()) deleted.groupNames = QStringList{deleted.groupName};
    bool ok = false;
    {
        const UndoStep step("видалення пари: " + lessonSummary(deleted));
        ok = db.deleteScheduleRecords(ids);
    }
    if (ok) {
        refreshScheduleTable();
        announceChange();
    } else {
        Messages::critical(this, "Помилка", "Не вдалося видалити заняття.");
    }
}

void MainWindow::onTogglePin() {
    const int row = m_grid->currentRow();
    const int column = m_grid->currentColumn();
    if (row < 0 || column < 0 || m_grid->recordIdsAt(row, column).isEmpty()) {
        Messages::information(this, "Закріплення", "Оберіть комірку розкладу із заняттям. Закріплену пару складання розкладу за планом "
                                                   "лишає на місці, навіть коли складає все заново.");
        return;
    }
    const int recordId = pickRecordId(row, column, "Закріплення", "Оберіть заняття, яке закріпити або відкріпити:");
    if (recordId > 0) togglePin(recordId);
}

void MainWindow::togglePin(int recordId) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleRecord lesson;
    const auto records = db.getScheduleRecord(recordId, lesson) ? db.getLessonRecords(lesson) : QList<ScheduleRecord>();
    if (!readSucceeded() || records.isEmpty()) return;

    QString error;
    bool ok = false;
    {
        const UndoStep step((lesson.pinned ? "відкріплення пари: " : "закріплення пари: ") + lessonSummary(records.first()));
        ok = db.setLessonPinned(lesson, !lesson.pinned, error);
    }
    if (!ok) {
        Messages::critical(this, "Помилка", error);
        return;
    }
    const QModelIndex cell = m_grid->currentIndex();
    refreshScheduleTable();
    m_grid->setCurrentCell(cell.row(), cell.column());
    announceChange();
}

void MainWindow::showLessonMenu(const QPoint &pos) {
    const QModelIndex cell = m_grid->indexAt(pos);
    if (!cell.isValid() || currentEntityId() <= 0) return;
    m_grid->setCurrentCell(cell.row(), cell.column());

    QMenu menu(this);
    const int recordId = m_grid->recordIdAt(pos);
    if (recordId > 0) {
        const auto record = std::find_if(m_records.cbegin(), m_records.cend(), [recordId](const ScheduleRecord &r) { return r.id == recordId; });
        const bool pinned = record != m_records.cend() && record->pinned;
        menu.addAction(LineIcon::get("pencil"), "Редагувати пару...", this, [this, recordId] { openEntryDialog(recordId, EntryPreset()); });
        menu.addAction(LineIcon::get("pin"), pinned ? "Відкріпити пару" : "Закріпити пару", this, [this, recordId] { togglePin(recordId); });
        menu.addAction(LineIcon::get("swap"), "Заміна викладача...", this, [this, recordId] { substituteTeacher(recordId); });
        menu.addAction(LineIcon::get("calendar-once"), "Зміна на один день...", this, [this, recordId] { changeLessonOnce(recordId); });
        menu.addSeparator();
        menu.addAction(LineIcon::get("trash"), "Видалити пару...", this, [this, recordId] { deleteLesson(recordId); });
    } else {
        menu.addAction(LineIcon::get("plus"), "Додати пару...", this, &MainWindow::onAddEntryClicked);
    }
    menu.exec(m_grid->viewport()->mapToGlobal(pos));
}

void MainWindow::substituteTeacher(int recordId) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleRecord lesson;
    const bool found = db.getScheduleRecord(recordId, lesson);
    const QDate date = StudyCalendar::load().nextDate(lesson, QDate::currentDate());
    if (!readSucceeded() || !found) return;
    if (!date.isValid()) {
        Messages::information(this, "Заміна викладача", "Ця пара більше не відбувається: семестр або період навчальних субот уже закінчився.");
        return;
    }
    if (!SubstitutionEditor::showFor(date, lesson.teacherId, this)) return;
    refreshScheduleTable();
    announceChange();
}

void MainWindow::changeLessonOnce(int recordId) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleRecord lesson;
    const bool found = db.getScheduleRecord(recordId, lesson);
    const QDate date = StudyCalendar::load().nextDate(lesson, QDate::currentDate());
    if (!readSucceeded() || !found) return;
    if (!date.isValid()) {
        Messages::information(this, "Зміна на один день", "Ця пара більше не відбувається: семестр або період навчальних субот уже закінчився.");
        return;
    }
    if (!LessonChangeEditor::showFor(date, lesson.teacherId, lesson.pairNumber, this)) return;
    refreshScheduleTable();
    announceChange();
}

// Поки пару тримають мишею, показуємо, куди її не можна поставити й чому.
void MainWindow::onLessonPicked(int recordId) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    ScheduleRecord found;
    if (!db.getScheduleRecord(recordId, found)) return;
    const auto lesson = db.getLessonRecords(found);
    auto others = db.getAllScheduleRecords();
    others.removeIf([&lesson](const ScheduleRecord &r) {
        return std::any_of(lesson.cbegin(), lesson.cend(), [&r](const ScheduleRecord &own) { return own.id == r.id; });
    });

    QMap<QPair<int, int>, QString> blocked;
    for (int day = 1; day <= m_days; ++day) {
        for (const auto &bell : m_bells) {
            const QString reason = ScheduleAnalyzer::busyReason(lesson, others, day, bell.pairNumber);
            if (!reason.isEmpty()) blocked.insert(qMakePair(day, bell.pairNumber), reason);
        }
    }
    m_grid->setBlocked(blocked);
}

void MainWindow::onLessonDropped(int recordId, int day, int pair) {
    const bool moved = LessonActions::move(this, recordId, day, pair);
    refreshScheduleTable();
    if (!moved) return;
    for (int row = 0; row < m_grid->rowCount(); ++row) {
        if (m_grid->pairNumberAt(row) == pair) m_grid->setCurrentCell(row, day - 1);
    }
    announceChange();
}

void MainWindow::announceChange() {
    const QString name = DatabaseManager::instance().undoLog().undoName();
    if (name.isEmpty()) statusBar()->clearMessage();
    else statusBar()->showMessage("Готово: " + name + ". Ctrl+Z скасує цю дію.", 10000);
}

void MainWindow::updateUndoActions() {
    // Довгий перелік груп не має розтягувати меню.
    const auto show = [this](QAction *action, const QString &verb, const QString &name) {
        const QString text = fontMetrics().elidedText(name, Qt::ElideRight, fontMetrics().horizontalAdvance('X') * 45);
        action->setText(name.isEmpty() ? verb : verb + ": " + QString(text).replace("&", "&&"));
        action->setEnabled(!name.isEmpty());
    };
    const UndoLog &log = DatabaseManager::instance().undoLog();
    show(m_undoAction, "Скасувати", log.undoName());
    show(m_redoAction, "Повернути", log.redoName());
}

void MainWindow::onUndo() {
    auto &log = DatabaseManager::instance().undoLog();
    const QString name = log.undoName();
    QString error;
    const auto result = log.undo(error);
    afterUndo(result, "Скасовано: " + name, error);
}

void MainWindow::onRedo() {
    auto &log = DatabaseManager::instance().undoLog();
    const QString name = log.redoName();
    QString error;
    const auto result = log.redo(error);
    afterUndo(result, "Повернуто: " + name, error);
}

// Дія могла змінити не лише видимий розклад, а й списки груп чи викладачів, тому перечитуємо все.
void MainWindow::afterUndo(UndoLog::Result result, const QString &message, const QString &error) {
    loadEntities(currentEntityId());
    switch (result) {
    case UndoLog::Result::Done:
        statusBar()->showMessage(message, 10000);
        break;
    case UndoLog::Result::Outdated:
        Messages::information(this, "Скасування", "Базу змінено в іншому вікні програми, тому попередні дії скасувати вже не можна.");
        break;
    case UndoLog::Result::Failed:
        Messages::critical(this, "Помилка", "Не вдалося виконати дію, базу не змінено: " + error);
        break;
    case UndoLog::Result::Nothing:
        break;
    }
}

void MainWindow::onOpenBellsDialog() {
    DatabaseManager::instance().clearReadError();
    BellsDialog dlg(this);
    if (!readSucceeded()) return;
    if (dlg.exec() == QDialog::Accepted) {
        refreshScheduleTable();
    }
}

void MainWindow::onOpenGroupSubjects() {
    if (!GroupSubjectsDialog::showFor(currentMode() == ViewMode::Group ? currentEntityId() : 0, this)) return;
    refreshScheduleTable();
    announceChange();
}

void MainWindow::onOpenPlan() {
    DatabaseManager::instance().clearReadError();
    PlanDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
    loadEntities(currentEntityId());
}

void MainWindow::onGenerateSchedule() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const bool planned = !db.getPlanItems().isEmpty();
    if (!readSucceeded()) return;
    if (!planned) {
        const QString text = "Програма складає розклад за навчальним планом, а він порожній. Спершу вкажіть у плані, скільки пар "
                             "потрібно групам, або візьміть їх із наявного розкладу. Потім натисніть «Скласти розклад» унизу вікна плану.";
        if (Messages::choose(this, "Складання розкладу", text, {"Відкрити план"}) == 0) onOpenPlan();
        return;
    }
    GenerateDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        refreshScheduleTable();
        announceChange();
    }
}

void MainWindow::onOpenSubstitutions() {
    DatabaseManager::instance().clearReadError();
    SubstitutionsDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
    refreshScheduleTable();
}

void MainWindow::onOpenWeek() {
    DatabaseManager::instance().clearReadError();
    WeekDialog dlg(currentMode(), currentEntityId(), this);
    if (!readSucceeded()) return;
    dlg.exec();
    refreshScheduleTable();
}

void MainWindow::onOpenLessonChanges() {
    DatabaseManager::instance().clearReadError();
    LessonChangesDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
    refreshScheduleTable();
}

void MainWindow::onSetSemester() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const QDate start = WeekCycle::semesterStart();
    const StudyBreaks breaks = db.studyBreaks();
    if (!readSucceeded()) return;

    QDialog dlg(this);
    dlg.setWindowTitle("Початок і кінець семестру");
    dlg.setMinimumWidth(400);

    auto *hint = new QLabel("Тиждень із датою початку вважається 1-м (чисельником), далі тижні чергуються. Цикл триває два тижні, "
                             "а якщо в розкладі є пари 3-го чи 4-го тижня, то чотири. Після кінця семестру пар немає в замінах і календарі.", &dlg);
    hint->setWordWrap(true);
    const auto dateEdit = [&dlg](const QDate &date) {
        auto *edit = new QDateEdit(date, &dlg);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        return edit;
    };
    auto *startEdit = dateEdit(start);
    auto *endCheck = new QCheckBox("Останній день:", &dlg);
    endCheck->setChecked(breaks.semesterEnd.isValid());
    auto *endEdit = dateEdit(WeekCycle::lastDay(start, breaks));
    auto *errorLabel = new QLabel(&dlg);
    ThemeManager::setRole(errorLabel, "error");

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText("Зберегти");
    buttons->button(QDialogButtonBox::Cancel)->setText("Скасувати");
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    const auto update = [=] {
        const bool wrong = endCheck->isChecked() && endEdit->date() < startEdit->date();
        endEdit->setEnabled(endCheck->isChecked());
        errorLabel->setText(wrong ? "Кінець семестру раніше за початок." : "");
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!wrong);
    };
    connect(startEdit, &QDateEdit::dateChanged, &dlg, update);
    connect(endEdit, &QDateEdit::dateChanged, &dlg, update);
    connect(endCheck, &QCheckBox::toggled, &dlg, update);
    update();

    auto *form = new QFormLayout();
    form->addRow("Перший день:", startEdit);
    form->addRow(endCheck, endEdit);
    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(hint);
    layout->addLayout(form);
    layout->addWidget(errorLabel);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;
    if (!WeekCycle::saveSemester(startEdit->date(), endCheck->isChecked() ? endEdit->date() : QDate())) {
        Messages::critical(this, "Помилка", "Не вдалося зберегти дати семестру в базі даних.");
    }
    refreshScheduleTable();
}

void MainWindow::onSetDaysOff() {
    DatabaseManager::instance().clearReadError();
    DaysOffDialog dlg(this);
    if (!readSucceeded()) return;
    if (dlg.exec() != QDialog::Accepted) return;
    refreshScheduleTable();
    announceChange();
}

void MainWindow::onSetSaturdays() {
    DatabaseManager::instance().clearReadError();
    SaturdayDialog dlg(this);
    if (!readSucceeded()) return;
    if (dlg.exec() == QDialog::Accepted) refreshScheduleTable();
}

// Вікно не блокує розклад, тож інструкцію можна читати поруч. Поки відкрито інший діалог, її видно, але не прокрутити.
void MainWindow::onOpenUserGuide() {
    if (!m_userGuide) m_userGuide = new UserGuideWindow(this);
    m_userGuide->show();
    m_userGuide->raise();
    m_userGuide->activateWindow();
}

void MainWindow::onOpenAboutDialog() {
    QMessageBox::about(this, "Про програму Clashless",
                       QString("<h2>Clashless v%1</h2>"
                               "<p><b>Автоматизація розкладу занять навчального закладу</b></p>"
                               "<p>Формування та керування розкладом, контроль конфліктів викладачів, аудиторій та груп, "
                               "перегляд розкладу за групою, викладачем чи аудиторією, пошук і фільтри, "
                               "навчальний план і складання розкладу за ним, заміни викладачів і разові зміни пар, розклад тижня за датами, підбір вільних аудиторій, пошук «вікон», "
                               "аналіз навантаження викладачів та завантаженості аудиторій, "
                               "звіт про конфлікти, експорт у PDF, Excel, CSV і календар, імпорт розкладу з Excel, "
                               "друк та резервне копіювання бази даних.</p>"
                               "<p><b>Видавець:</b> OJDrey</p>"
                               "<p><b>Технологічний стек:</b> C++17, Qt 6 (Qt Widgets), SQLite3, QXlsx, CMake</p>")
                           .arg(APP_VERSION));
}

void MainWindow::onShowWorkload() {
    WorkloadDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
}

void MainWindow::onShowRoomLoad() {
    RoomLoadDialog dlg(this);
    if (!readSucceeded()) return;
    dlg.exec();
}

void MainWindow::onShowConflicts() {
    ConflictReportDialog dlg(this);
    if (!readSucceeded()) return;
    connect(&dlg, &ConflictReportDialog::groupRequested, this, [this](int groupId) {
        showGroup(groupId);
    });
    dlg.exec();
}
