#include "mainwindow.h"
#include "language.h"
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
#include <QApplication>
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
    m_datesBtn->setAccessibleName(Lang::tr("Тиждень за датами"));
    m_datesBtn->setToolTip(Lang::tr("Розклад певного тижня із замінами, разовими змінами й святами"));
    connect(m_datesBtn, &QPushButton::clicked, this, &MainWindow::onOpenWeek);
    statusLayout->addWidget(m_datesBtn);

    m_readErrorLabel = new QLabel(this);
    m_readErrorLabel->setTextFormat(Qt::PlainText);
    m_readErrorLabel->setWordWrap(true);
    m_readErrorLabel->hide();
    ThemeManager::setRole(m_readErrorLabel, "error");

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(LineIcon::get("group"), Lang::tr("Група"), 0);
    m_modeCombo->addItem(LineIcon::get("teacher"), Lang::tr("Викладач"), 1);
    m_modeCombo->addItem(LineIcon::get("room"), Lang::tr("Аудиторія"), 2);

    m_entityLabel = new QLabel(Lang::tr("Група:"), this);
    m_entityCombo = new NameCombo(this);

    m_weekFilterCombo = new QComboBox(this);
    m_weekFilterCombo->addItem(Lang::tr("Усі тижні (повний розклад)"), 0);
    for (int w = 1; w <= 4; ++w) {
        m_weekFilterCombo->addItem(weekTypeName(w), w);
    }

    m_windowsCheck = new QCheckBox(Lang::tr("Показати вікна"), this);
    m_windowsLabel = new QLabel(this);
    ThemeManager::setRole(m_windowsLabel, "strong");

    m_addBtn = new QPushButton(LineIcon::get("plus", QPalette::HighlightedText), Lang::tr("Додати пару"), this);
    ThemeManager::setRole(m_addBtn, "primary");
    m_deleteBtn = new QPushButton(LineIcon::get("trash"), Lang::tr("Видалити пару"), this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Перегляд:"), this));
    topLayout->addWidget(m_modeCombo);
    topLayout->addWidget(m_entityLabel);
    topLayout->addWidget(m_entityCombo, 1);
    topLayout->addWidget(new QLabel(Lang::tr("Тиждень:"), this));
    topLayout->addWidget(m_weekFilterCombo);
    topLayout->addWidget(m_windowsCheck);
    topLayout->addWidget(m_windowsLabel);
    topLayout->addWidget(m_addBtn);
    topLayout->addWidget(m_deleteBtn);

    m_filterBar = new FilterBar(this);
    m_grid = new ScheduleGrid(this);
    m_grid->setMovable(true);
    // Повідомлення про дії на кілька секунд заступають цю підказку.
    auto *gridHint = new QLabel(Lang::tr("Подвійний клік відкриває пару, перетягування мишею переносить її в інший час, права кнопка показує меню"), this);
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
    QMenu *fileMenu = menuBar()->addMenu(Lang::tr("Файл"));
    fileMenu->addAction(LineIcon::get("file"), Lang::tr("Експорт поточного розкладу у PDF..."), this, &MainWindow::onExportPdf);
    fileMenu->addAction(LineIcon::get("file"), Lang::tr("Експорт розкладів усіх груп в один PDF..."), this, &MainWindow::onExportAllGroupsPdf);
    fileMenu->addAction(LineIcon::get("table"), Lang::tr("Експорт поточного розкладу в Excel / CSV..."), this, &MainWindow::onExportTable);
    fileMenu->addAction(LineIcon::get("export"), Lang::tr("Експорт розкладів усіх груп в Excel / CSV..."), this, &MainWindow::onExportAllData);
    fileMenu->addAction(LineIcon::get("calendar-export"), Lang::tr("Експорт у календар (.ics)..."), this, &MainWindow::onExportCalendar);
    fileMenu->addAction(LineIcon::get("globe"), Lang::tr("Сторінка розкладу для сайту..."), this, &MainWindow::onExportSite);
    fileMenu->addAction(LineIcon::get("import"), Lang::tr("Імпорт розкладу з Excel / CSV..."), this, &MainWindow::onImportSchedule);
    fileMenu->addSeparator();
    QAction *printAction = fileMenu->addAction(LineIcon::get("printer"), Lang::tr("Друк поточного розкладу..."), this, &MainWindow::onPrint);
    printAction->setShortcut(QKeySequence::Print);
    fileMenu->addAction(LineIcon::get("printer"), Lang::tr("Друк розкладів усіх груп..."), this, &MainWindow::onPrintAllGroups);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("save"), Lang::tr("Резервна копія бази даних..."), this, &MainWindow::onBackupDatabase);
    fileMenu->addAction(LineIcon::get("restore"), Lang::tr("Відновити базу з копії..."), this, &MainWindow::onRestoreDatabase);
    fileMenu->addAction(LineIcon::get("archive"), Lang::tr("Автоматичні копії..."), this, &MainWindow::onOpenAutoBackups);
    fileMenu->addAction(LineIcon::get("plus"), Lang::tr("Почати заново..."), this, &MainWindow::onStartOver);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("exit"), Lang::tr("Вийти"), this, &QWidget::close);

    QMenu *editMenu = menuBar()->addMenu(Lang::tr("Правка"));
    m_undoAction = editMenu->addAction(LineIcon::get("undo"), Lang::tr("Скасувати", "дія"), this, &MainWindow::onUndo);
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction = editMenu->addAction(LineIcon::get("redo"), Lang::tr("Повернути", "дія"), this, &MainWindow::onRedo);
    m_redoAction->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
    editMenu->addSeparator();
    QAction *pinAction = editMenu->addAction(LineIcon::get("pin"), Lang::tr("Закріпити або відкріпити пару"), this, &MainWindow::onTogglePin);
    pinAction->setShortcut(QKeySequence("Ctrl+L"));

    QMenu *dataMenu = menuBar()->addMenu(Lang::tr("Керування даними"));
    addReferenceAction(dataMenu, "group", Lang::tr("Групи..."), ReferenceConfigs::groups);
    addReferenceAction(dataMenu, "book", Lang::tr("Предмети..."), ReferenceConfigs::subjects);
    addReferenceAction(dataMenu, "teacher", Lang::tr("Викладачі..."), ReferenceConfigs::teachers);
    addReferenceAction(dataMenu, "room", Lang::tr("Аудиторії..."), ReferenceConfigs::classrooms);
    dataMenu->addSeparator();
    dataMenu->addAction(LineIcon::get("subjects"), Lang::tr("Предмети груп..."), this, &MainWindow::onOpenGroupSubjects);
    dataMenu->addAction(LineIcon::get("plan"), Lang::tr("Навчальний план..."), this, &MainWindow::onOpenPlan);
    dataMenu->addAction(LineIcon::get("generate"), Lang::tr("Скласти розклад..."), this, &MainWindow::onGenerateSchedule);
    dataMenu->addAction(LineIcon::get("swap"), Lang::tr("Заміни викладачів..."), this, &MainWindow::onOpenSubstitutions);
    dataMenu->addAction(LineIcon::get("calendar-once"), Lang::tr("Разові зміни пар..."), this, &MainWindow::onOpenLessonChanges);
    dataMenu->addAction(LineIcon::get("bell"), Lang::tr("Розклад дзвінків..."), this, &MainWindow::onOpenBellsDialog);

    QMenu *reportsMenu = menuBar()->addMenu(Lang::tr("Звіти"));
    QAction *weekAction = reportsMenu->addAction(LineIcon::get("calendar-once"), Lang::tr("Розклад на тиждень за датами..."), this, &MainWindow::onOpenWeek);
    weekAction->setShortcut(QKeySequence("Ctrl+T"));
    reportsMenu->addSeparator();
    reportsMenu->addAction(LineIcon::get("chart"), Lang::tr("Навантаження викладачів..."), this, &MainWindow::onShowWorkload);
    reportsMenu->addAction(LineIcon::get("chart"), Lang::tr("Завантаженість аудиторій..."), this, &MainWindow::onShowRoomLoad);
    reportsMenu->addAction(LineIcon::get("warning"), Lang::tr("Перевірка конфліктів розкладу..."), this, &MainWindow::onShowConflicts);

    QMenu *settingsMenu = menuBar()->addMenu(Lang::tr("Налаштування"));
    QMenu *themeMenu = settingsMenu->addMenu(LineIcon::get("palette"), Lang::tr("Тема оформлення"));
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

    // Назву видно обома мовами, щоб меню знайшов і той, хто не читає теперішньої.
    QMenu *languageMenu = settingsMenu->addMenu(LineIcon::get("globe"), Lang::tr("Мова (Language)"));
    auto *languageGroup = new QActionGroup(this);
    for (const QString &code : Lang::codes()) {
        QAction *action = languageMenu->addAction(Lang::nativeName(code));
        action->setCheckable(true);
        action->setActionGroup(languageGroup);
        action->setChecked(code == Lang::current());
        connect(action, &QAction::triggered, this, [code] {
            if (code == Lang::current()) return;
            Lang::save(code);
            Lang::use(code);
            QApplication::exit(Lang::ChangedExitCode);
        });
    }

    settingsMenu->addAction(LineIcon::get("calendar"), Lang::tr("Початок і кінець семестру..."), this, &MainWindow::onSetSemester);
    settingsMenu->addAction(LineIcon::get("calendar-off"), Lang::tr("Свята й канікули..."), this, &MainWindow::onSetDaysOff);
    settingsMenu->addAction(LineIcon::get("saturday"), Lang::tr("Навчальні суботи..."), this, &MainWindow::onSetSaturdays);
    settingsMenu->addSeparator();
    addTypesAction(settingsMenu, "lessonTypes", Lang::tr("Типи занять"),
                   Lang::tr("Типи занять вимкнено. Записані лишаються в базі й повернуться, коли ви знову їх увімкнете."), &DatabaseManager::usesLessonTypes);
    addTypesAction(settingsMenu, "roomTypes", Lang::tr("Типи аудиторій"),
                   Lang::tr("Типи аудиторій вимкнено. Записані лишаються в базі й повернуться, коли ви знову їх увімкнете."), &DatabaseManager::usesRoomTypes);
    settingsMenu->addSeparator();
    settingsMenu->addAction(LineIcon::get("refresh"), Lang::tr("Оновлення..."), m_updates, &UpdateManager::openDialog);

    QMenu *helpMenu = menuBar()->addMenu(Lang::tr("Довідка"));
    QAction *guideAction = helpMenu->addAction(LineIcon::get("question"), Lang::tr("Інструкція"), this, &MainWindow::onOpenUserGuide);
    guideAction->setShortcut(QKeySequence("F1"));
    helpMenu->addAction(LineIcon::get("info"), Lang::tr("Про програму..."), this, &MainWindow::onOpenAboutDialog);
}

// Вимикач типів. Відновлення бази змінює й налаштування, тому стан читаємо щоразу, коли відкривають меню.
void MainWindow::addTypesAction(QMenu *menu, const QString &key, const QString &text, const QString &offMessage, bool (DatabaseManager::*enabled)()) {
    QAction *action = menu->addAction(text);
    action->setCheckable(true);
    connect(menu, &QMenu::aboutToShow, action, [action, enabled] { action->setChecked((DatabaseManager::instance().*enabled)()); });
    connect(action, &QAction::triggered, this, [this, key, offMessage](bool on) {
        if (!DatabaseManager::instance().saveSetting(key, on ? "1" : "0")) {
            Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти зміни в базі даних."));
            return;
        }
        refreshScheduleTable();
        if (on) statusBar()->clearMessage();
        else statusBar()->showMessage(offMessage, 10000);
    });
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
    Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(error));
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
    Messages::warning(this, Lang::tr("Увага"), Lang::tr("Список порожній або нічого не вибрано. Додайте записи у меню «Керування даними»."));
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
            m_entityLabel->setText(Lang::tr("Група:"));
            for (const auto &g : db.getGroups()) m_entityCombo->addItem(g.name, g.id);
            break;
        case ViewMode::Teacher:
            m_entityLabel->setText(Lang::tr("Викладач:"));
            for (const auto &t : db.getTeachers()) m_entityCombo->addItem(t.name, t.id);
            break;
        case ViewMode::Classroom:
            m_entityLabel->setText(Lang::tr("Аудиторія:"));
            for (const auto &r : db.getClassrooms()) m_entityCombo->addItem(Lang::tr("Ауд. %1").arg(r.roomNumber), r.id);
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
    const QString day = Lang::locale().toString(today, "dddd, d MMMM yyyy");
    m_dateLabel->setText(day.left(1).toUpper() + day.mid(1));
    m_breakLabel->setText(m_breaks.reason(today));
    m_breakLabel->setVisible(m_breaks.includes(today));

    // Пари 3-го чи 4-го тижня роблять цикл чотиритижневим; без них чергуються чисельник і знаменник.
    auto &db = DatabaseManager::instance();
    const int cycle = qMax(2, ScheduleAnalyzer::cycleLength(db.maxWeekType()));
    const int week = WeekCycle::weekNumber(today, WeekCycle::semesterStart(), cycle);
    if (!db.readError().isEmpty()) return;

    // Поруч із чотирма тижнями напис на кнопці розширив би вікно понад його звичайний розмір.
    m_datesBtn->setText(cycle > 2 ? QString() : Lang::tr("Тиждень за датами..."));
    m_weekCaption->setText(cycle > 2 ? Lang::tr("Поточний тиждень із чотирьох:") : Lang::tr("Поточний тиждень:"));
    const QString hint = cycle > 2 ? Lang::tr("<p>У розкладі є пари 3-го чи 4-го тижня, тому цикл триває чотири тижні. Пари чисельника проходять "
                                     "лише 1-го тижня з чотирьох, а пари знаменника лише 2-го.</p>")
                                   : Lang::tr("<p>Чисельник і знаменник чергуються. Якщо додати пару 3-го чи 4-го тижня, цикл стане чотиритижневим "
                                     "для всього розкладу.</p>");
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
    m_windowsLabel->setText(windows ? Lang::tr("Вікон: %1").arg(m_grid->windowsCount()) : QString());
    updateCurrentWeekInfo();
    updateUndoActions();

    const QString error = DatabaseManager::instance().readError();
    m_readErrorLabel->setText(Messages::readFailure(error) + Lang::tr(" Показаний розклад може бути неповним."));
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
        recordId = pickRecordId(row, column, Lang::tr("Редагування"), Lang::tr("Оберіть заняття для редагування:"));
        if (recordId <= 0) return;
    }
    openEntryDialog(recordId, presetForCell(row, column));
}

void MainWindow::onDeleteEntryClicked() {
    const int row = m_grid->currentRow();
    const int column = m_grid->currentColumn();
    if (row < 0 || column < 0 || m_grid->recordIdsAt(row, column).isEmpty()) {
        Messages::information(this, Lang::tr("Видалення"), Lang::tr("Будь ласка, оберіть комірку розкладу із заняттям для видалення."));
        return;
    }

    const int recordId = pickRecordId(row, column, Lang::tr("Видалення"), Lang::tr("Оберіть заняття для видалення:"));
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
        QStringList actions = {Lang::tr("В усіх груп")};
        if (currentMode() == ViewMode::Group) actions.prepend(Lang::tr("Лише в ") + m_entityCombo->currentText());
        const int action = Messages::choose(this, Lang::tr("Видалення"),
                                            Lang::tr("Це потокова пара: ") + lessonGroups(records.first()) + Lang::tr(". У кого її видалити?"), actions);
        if (action < 0) return;
        if (action == actions.size() - 1) {
            ids = all;
            if (!cycle.isEmpty() && Messages::question(this, Lang::tr("Підтвердження"), cycle + Lang::tr(" Видалити пару?")) != QMessageBox::Yes) return;
        }
    } else {
        const auto answer = Messages::question(this, Lang::tr("Підтвердження"),
                                               Lang::tr("Ви дійсно бажаєте видалити обране заняття з розкладу?")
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
        const UndoStep step(Lang::tr("видалення пари: ") + lessonSummary(deleted));
        ok = db.deleteScheduleRecords(ids);
    }
    if (ok) {
        refreshScheduleTable();
        announceChange();
    } else {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося видалити заняття."));
    }
}

void MainWindow::onTogglePin() {
    const int row = m_grid->currentRow();
    const int column = m_grid->currentColumn();
    if (row < 0 || column < 0 || m_grid->recordIdsAt(row, column).isEmpty()) {
        Messages::information(this, Lang::tr("Закріплення"), Lang::tr("Оберіть комірку розкладу із заняттям. Закріплену пару складання розкладу за планом "
                                                   "лишає на місці, навіть коли складає все заново."));
        return;
    }
    const int recordId = pickRecordId(row, column, Lang::tr("Закріплення"), Lang::tr("Оберіть заняття, яке закріпити або відкріпити:"));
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
        const UndoStep step((lesson.pinned ? Lang::tr("відкріплення пари: ") : Lang::tr("закріплення пари: ")) + lessonSummary(records.first()));
        ok = db.setLessonPinned(lesson, !lesson.pinned, error);
    }
    if (!ok) {
        Messages::critical(this, Lang::tr("Помилка"), error);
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
        menu.addAction(LineIcon::get("pencil"), Lang::tr("Редагувати пару..."), this, [this, recordId] { openEntryDialog(recordId, EntryPreset()); });
        menu.addAction(LineIcon::get("pin"), pinned ? Lang::tr("Відкріпити пару") : Lang::tr("Закріпити пару"), this, [this, recordId] { togglePin(recordId); });
        menu.addAction(LineIcon::get("swap"), Lang::tr("Заміна викладача..."), this, [this, recordId] { substituteTeacher(recordId); });
        menu.addAction(LineIcon::get("calendar-once"), Lang::tr("Зміна на один день..."), this, [this, recordId] { changeLessonOnce(recordId); });
        menu.addSeparator();
        menu.addAction(LineIcon::get("trash"), Lang::tr("Видалити пару..."), this, [this, recordId] { deleteLesson(recordId); });
    } else {
        menu.addAction(LineIcon::get("plus"), Lang::tr("Додати пару..."), this, &MainWindow::onAddEntryClicked);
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
        Messages::information(this, Lang::tr("Заміна викладача"), Lang::tr("Ця пара більше не відбувається: семестр або період навчальних субот уже закінчився."));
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
        Messages::information(this, Lang::tr("Зміна на один день"), Lang::tr("Ця пара більше не відбувається: семестр або період навчальних субот уже закінчився."));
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
    else statusBar()->showMessage(Lang::tr("Готово: ") + name + Lang::tr(". Ctrl+Z скасує цю дію."), 10000);
}

void MainWindow::updateUndoActions() {
    // Довгий перелік груп не має розтягувати меню.
    const auto show = [this](QAction *action, const QString &verb, const QString &name) {
        const QString text = fontMetrics().elidedText(name, Qt::ElideRight, fontMetrics().horizontalAdvance('X') * 45);
        action->setText(name.isEmpty() ? verb : verb + ": " + QString(text).replace("&", "&&"));
        action->setEnabled(!name.isEmpty());
    };
    const UndoLog &log = DatabaseManager::instance().undoLog();
    show(m_undoAction, Lang::tr("Скасувати", "дія"), log.undoName());
    show(m_redoAction, Lang::tr("Повернути", "дія"), log.redoName());
}

void MainWindow::onUndo() {
    auto &log = DatabaseManager::instance().undoLog();
    const QString name = log.undoName();
    QString error;
    const auto result = log.undo(error);
    afterUndo(result, Lang::tr("Скасовано: ") + name, error);
}

void MainWindow::onRedo() {
    auto &log = DatabaseManager::instance().undoLog();
    const QString name = log.redoName();
    QString error;
    const auto result = log.redo(error);
    afterUndo(result, Lang::tr("Повернуто: ") + name, error);
}

// Дія могла змінити не лише видимий розклад, а й списки груп чи викладачів, тому перечитуємо все.
void MainWindow::afterUndo(UndoLog::Result result, const QString &message, const QString &error) {
    loadEntities(currentEntityId());
    switch (result) {
    case UndoLog::Result::Done:
        statusBar()->showMessage(message, 10000);
        break;
    case UndoLog::Result::Outdated:
        Messages::information(this, Lang::tr("Скасування"), Lang::tr("Базу змінено в іншому вікні програми, тому попередні дії скасувати вже не можна."));
        break;
    case UndoLog::Result::Failed:
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося виконати дію, базу не змінено: ") + error);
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
        const QString text = Lang::tr("Програма складає розклад за навчальним планом, а він порожній. Спершу вкажіть у плані, скільки пар "
                             "потрібно групам, або візьміть їх із наявного розкладу. Потім натисніть «Скласти розклад» унизу вікна плану.");
        if (Messages::choose(this, Lang::tr("Складання розкладу"), text, {Lang::tr("Відкрити план")}) == 0) onOpenPlan();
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
    dlg.setWindowTitle(Lang::tr("Початок і кінець семестру"));
    dlg.setMinimumWidth(400);

    auto *hint = new QLabel(Lang::tr("Тиждень із датою початку вважається 1-м (чисельником), далі тижні чергуються. Цикл триває два тижні, "
                             "а якщо в розкладі є пари 3-го чи 4-го тижня, то чотири. Після кінця семестру пар немає в замінах і календарі."), &dlg);
    hint->setWordWrap(true);
    const auto dateEdit = [&dlg](const QDate &date) {
        auto *edit = new QDateEdit(date, &dlg);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        return edit;
    };
    auto *startEdit = dateEdit(start);
    auto *endCheck = new QCheckBox(Lang::tr("Останній день:"), &dlg);
    endCheck->setChecked(breaks.semesterEnd.isValid());
    auto *endEdit = dateEdit(WeekCycle::lastDay(start, breaks));
    auto *errorLabel = new QLabel(&dlg);
    ThemeManager::setRole(errorLabel, "error");

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(Lang::tr("Зберегти"));
    buttons->button(QDialogButtonBox::Cancel)->setText(Lang::tr("Скасувати"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    const auto update = [=] {
        const bool wrong = endCheck->isChecked() && endEdit->date() < startEdit->date();
        endEdit->setEnabled(endCheck->isChecked());
        errorLabel->setText(wrong ? Lang::tr("Кінець семестру раніше за початок.") : "");
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!wrong);
    };
    connect(startEdit, &QDateEdit::dateChanged, &dlg, update);
    connect(endEdit, &QDateEdit::dateChanged, &dlg, update);
    connect(endCheck, &QCheckBox::toggled, &dlg, update);
    update();

    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Перший день:"), startEdit);
    form->addRow(endCheck, endEdit);
    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(hint);
    layout->addLayout(form);
    layout->addWidget(errorLabel);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;
    if (!WeekCycle::saveSemester(startEdit->date(), endCheck->isChecked() ? endEdit->date() : QDate())) {
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти дати семестру в базі даних."));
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
    QMessageBox::about(this, Lang::tr("Про програму Clashless"),
                       Lang::tr("<h2>Clashless v%1</h2>"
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
