#include "mainwindow.h"
#include "tablefile.h"
#include "theme.h"
#include "lineicon.h"
#include "lessonactions.h"
#include "namecombo.h"
#include "plandialog.h"
#include "schedulehtml.h"
#include "scheduleimporter.h"
#include "generatedialog.h"
#include "groupsubjectsdialog.h"
#include "importscheduledialog.h"
#include "conflictreportdialog.h"
#include "roomloaddialog.h"
#include "saturdaydialog.h"
#include "teacherwishesdialog.h"
#include "workloaddialog.h"
#include "version.h"
#include "weekcycle.h"
#include <QActionGroup>
#include <QCalendarWidget>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QPrinter>
#include <QPrintPreviewDialog>
#include <QStatusBar>

namespace {
ReferenceConfig makeConfig(const QString &title,
                           const QList<ReferenceField> &fields,
                           Entity entity,
                           std::function<QList<ReferenceRow>()> load,
                           std::function<bool(int, const QStringList &, QString &)> save)
{
    ReferenceConfig config;
    config.title = title;
    config.fields = fields;
    config.load = std::move(load);
    config.save = std::move(save);
    config.remove = [entity](int id, QString &error) {
        return DatabaseManager::instance().deleteEntity(entity, id, error);
    };
    config.usage = [entity](int id) {
        return DatabaseManager::instance().countLessons(entity, id);
    };
    config.planUsage = [entity](int id) {
        return DatabaseManager::instance().countPlanItems(entity, id);
    };
    return config;
}

ReferenceConfig groupsConfig()
{
    ReferenceConfig config = makeConfig("Керування групами",
        {{"Назва групи", ReferenceField::Text}, {"Кількість студентів", ReferenceField::Number, 0}},
        Entity::Group,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &g : DatabaseManager::instance().getGroups())
                rows.append(ReferenceRow{g.id, {g.name, g.students > 0 ? QString::number(g.students) : QString()}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            const QString count = v[1].trimmed();
            bool ok = true;
            const int students = count.isEmpty() ? 0 : count.toInt(&ok);
            if (!ok || students < 0 || students > 500) {
                error = QString("Невірна кількість студентів «%1». Вкажіть число до 500 або нічого.").arg(count);
                return false;
            }
            return DatabaseManager::instance().saveGroup(id, v[0], students, error);
        });
    config.extraText = "Предмети...";
    config.extraIcon = "subjects";
    config.extra = [](int id, const QString &, QWidget *parent) { GroupSubjectsDialog::showFor(id, parent); };
    return config;
}

ReferenceConfig subjectsConfig()
{
    return makeConfig("Керування предметами",
        {{"Назва предмета", ReferenceField::Text}, {"Колір", ReferenceField::Color}},
        Entity::Subject,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &s : DatabaseManager::instance().getSubjects())
                rows.append(ReferenceRow{s.id, {s.name, s.colorHex}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            return DatabaseManager::instance().saveSubject(id, v[0], v[1], error);
        });
}

ReferenceConfig teachersConfig()
{
    ReferenceConfig config = makeConfig("Керування викладачами",
        {{"ПІБ викладача", ReferenceField::Text}, {"Кафедра", ReferenceField::Text}},
        Entity::Teacher,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &t : DatabaseManager::instance().getTeachers())
                rows.append(ReferenceRow{t.id, {t.name, t.department}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            return DatabaseManager::instance().saveTeacher(id, v[0], v[1], error);
        });
    config.extraText = "Побажання...";
    config.extraIcon = "calendar";
    config.extra = [](int id, const QString &name, QWidget *parent) {
        TeacherWishesDialog::showFor(id, name, parent);
    };
    return config;
}

ReferenceConfig classroomsConfig()
{
    return makeConfig("Керування аудиторіями",
        {{"Номер аудиторії", ReferenceField::Text}, {"Місткість", ReferenceField::Number}},
        Entity::Classroom,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &c : DatabaseManager::instance().getClassrooms())
                rows.append(ReferenceRow{c.id, {c.roomNumber, QString::number(c.capacity)}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            return DatabaseManager::instance().saveClassroom(id, v[0], v[1].toInt(), error);
        });
}
}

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
    auto *weekCaption = new QLabel("Поточний тиждень:", this);
    ThemeManager::setRole(weekCaption, "secondary");
    statusLayout->addWidget(weekCaption);
    for (int i = 0; i < 4; ++i) {
        m_weekLabels[i] = new QLabel(weekTypeName(i + 1), this);
        statusLayout->addWidget(m_weekLabels[i]);
    }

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
    auto *gridHint = new QLabel("Подвійний клік відкриває пару, перетягування мишею переносить її в інший час", this);
    ThemeManager::setRole(gridHint, "secondary");
    gridHint->setContentsMargins(4, 0, 0, 0);  // повідомлення починаються з того самого місця
    statusBar()->addWidget(gridHint);
    statusBar()->setSizeGripEnabled(false);

    mainLayout->addWidget(m_updates->bar());
    mainLayout->addLayout(statusLayout);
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
    connect(m_grid, &ScheduleGrid::lessonPicked, this, &MainWindow::onLessonPicked);
    connect(m_grid, &ScheduleGrid::lessonDropped, this, &MainWindow::onLessonDropped);
}

void MainWindow::setupMenus() {
    QMenu *fileMenu = menuBar()->addMenu("Файл");
    fileMenu->addAction(LineIcon::get("file"), "Експорт поточного розкладу у PDF...", this, &MainWindow::onExportPdf);
    fileMenu->addAction(LineIcon::get("file"), "Експорт розкладів усіх груп в один PDF...", this, &MainWindow::onExportAllGroupsPdf);
    fileMenu->addAction(LineIcon::get("table"), "Експорт поточного розкладу в Excel / CSV...", this, &MainWindow::onExportTable);
    fileMenu->addAction(LineIcon::get("export"), "Експорт розкладу всіх груп (дані для імпорту)...", this, &MainWindow::onExportAllData);
    fileMenu->addAction(LineIcon::get("import"), "Імпорт розкладу з Excel / CSV...", this, &MainWindow::onImportSchedule);
    fileMenu->addSeparator();
    QAction *printAction = fileMenu->addAction(LineIcon::get("printer"), "Друк поточного розкладу...", this, &MainWindow::onPrint);
    printAction->setShortcut(QKeySequence::Print);
    fileMenu->addAction(LineIcon::get("printer"), "Друк розкладів усіх груп...", this, &MainWindow::onPrintAllGroups);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("save"), "Резервна копія бази даних...", this, &MainWindow::onBackupDatabase);
    fileMenu->addAction(LineIcon::get("restore"), "Відновити базу з копії...", this, &MainWindow::onRestoreDatabase);
    fileMenu->addSeparator();
    fileMenu->addAction(LineIcon::get("exit"), "Вийти", this, &QWidget::close);

    QMenu *editMenu = menuBar()->addMenu("Правка");
    m_undoAction = editMenu->addAction(LineIcon::get("undo"), "Скасувати", this, &MainWindow::onUndo);
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction = editMenu->addAction(LineIcon::get("redo"), "Повернути", this, &MainWindow::onRedo);
    m_redoAction->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});

    QMenu *dataMenu = menuBar()->addMenu("Керування даними");
    addReferenceAction(dataMenu, "group", "Групи...", groupsConfig);
    addReferenceAction(dataMenu, "book", "Предмети...", subjectsConfig);
    addReferenceAction(dataMenu, "teacher", "Викладачі...", teachersConfig);
    addReferenceAction(dataMenu, "room", "Аудиторії...", classroomsConfig);
    dataMenu->addSeparator();
    dataMenu->addAction(LineIcon::get("subjects"), "Предмети груп...", this, &MainWindow::onOpenGroupSubjects);
    dataMenu->addAction(LineIcon::get("plan"), "Навчальний план...", this, &MainWindow::onOpenPlan);
    dataMenu->addAction(LineIcon::get("generate"), "Скласти розклад...", this, &MainWindow::onGenerateSchedule);
    dataMenu->addAction(LineIcon::get("bell"), "Розклад дзвінків...", this, &MainWindow::onOpenBellsDialog);

    QMenu *reportsMenu = menuBar()->addMenu("Звіти");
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

    settingsMenu->addAction(LineIcon::get("calendar"), "Початок семестру...", this, &MainWindow::onSetSemesterStart);
    settingsMenu->addAction(LineIcon::get("saturday"), "Навчальні суботи...", this, &MainWindow::onSetSaturdays);
    settingsMenu->addAction(LineIcon::get("refresh"), "Оновлення...", m_updates, &UpdateManager::openDialog);
    settingsMenu->addAction(LineIcon::get("info"), "Про програму...", this, &MainWindow::onOpenAboutDialog);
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

    // Пари 3-го чи 4-го тижня роблять цикл чотиритижневим; без них чергуються чисельник і знаменник.
    auto &db = DatabaseManager::instance();
    const int cycle = qMax(2, ScheduleAnalyzer::cycleLength(db.maxWeekType()));
    const int week = WeekCycle::weekNumber(today, WeekCycle::semesterStart(), cycle);
    if (!db.readError().isEmpty()) return;

    for (int i = 0; i < 4; ++i) {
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
    m_grid->setBells(m_bells, m_days, m_saturdays);

    m_records = id > 0 ? DatabaseManager::instance().getScheduleForEntity(entityOf(mode), id, week)
                       : QList<ScheduleRecord>();
    const auto unavailable = id > 0 && mode == ViewMode::Teacher ? DatabaseManager::instance().getTeacherBusyTimes(id) : BusyTimes();

    const bool windows = m_windowsCheck->isChecked() && mode != ViewMode::Classroom;
    m_grid->showRecords(m_records, mode, m_filterBar->filter(), windows, week, unavailable);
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
    if (recordId <= 0) return;

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    QList<int> ids = {recordId};
    ScheduleRecord lesson;
    const auto records = db.getScheduleRecord(recordId, lesson) ? db.getLessonRecords(lesson) : QList<ScheduleRecord>();
    if (!readSucceeded()) return;

    if (!records.isEmpty() && isStream(records.first())) {
        QList<int> all;
        for (const auto &r : records) all << r.id;
        QStringList actions = {"В усіх груп"};
        if (currentMode() == ViewMode::Group) actions.prepend("Лише в " + m_entityCombo->currentText());
        const int action = Messages::choose(this, "Видалення",
                                            "Це потокова пара: " + lessonGroups(records.first()) + ". У кого її видалити?", actions);
        if (action < 0) return;
        if (action == actions.size() - 1) ids = all;
    } else {
        const auto answer = Messages::question(this, "Підтвердження",
                                               "Ви дійсно бажаєте видалити обране заняття з розкладу?",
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

void MainWindow::onSetSemesterStart() {
    DatabaseManager::instance().clearReadError();
    const QDate start = WeekCycle::semesterStart();
    if (!readSucceeded()) return;

    QDialog dlg(this);
    dlg.setWindowTitle("Початок семестру");
    dlg.setMinimumWidth(360);

    auto *hint = new QLabel("Тиждень із цією датою вважається 1-м (чисельником), далі тижні чергуються.", &dlg);
    hint->setWordWrap(true);
    auto *edit = new QDateEdit(start, &dlg);
    edit->setCalendarPopup(true);
    edit->calendarWidget()->setMinimumSize(300, 240);
    edit->setDisplayFormat("dd.MM.yyyy");

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText("Зберегти");
    buttons->button(QDialogButtonBox::Cancel)->setText("Скасувати");
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(hint);
    layout->addWidget(edit);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;
    if (!WeekCycle::saveSemesterStart(edit->date())) {
        Messages::critical(this, "Помилка", "Не вдалося зберегти початок семестру в базі даних.");
    }
    updateCurrentWeekInfo();
}

void MainWindow::onSetSaturdays() {
    DatabaseManager::instance().clearReadError();
    SaturdayDialog dlg(this);
    if (!readSucceeded()) return;
    if (dlg.exec() == QDialog::Accepted) refreshScheduleTable();
}

void MainWindow::onOpenAboutDialog() {
    QMessageBox::about(this, "Про програму Clashless",
                       QString("<h2>Clashless v%1</h2>"
                               "<p><b>Автоматизація розкладу занять навчального закладу</b></p>"
                               "<p>Формування та керування розкладом, контроль конфліктів викладачів, аудиторій та груп, "
                               "перегляд розкладу за групою, викладачем чи аудиторією, пошук і фільтри, "
                               "навчальний план і складання розкладу за ним, підбір вільних аудиторій, пошук «вікон», "
                               "аналіз навантаження викладачів та завантаженості аудиторій, "
                               "звіт про конфлікти, експорт у PDF/Excel/CSV, імпорт розкладу з Excel, "
                               "друк та резервне копіювання бази даних.</p>"
                               "<p><b>Технологічний стек:</b> C++17, Qt 6 (Qt Widgets), SQLite3, QXlsx, CMake</p>")
                           .arg(APP_VERSION));
}

QString MainWindow::weekFilterTitle() const {
    const int week = m_weekFilterCombo->currentData().toInt();
    return week == 0 ? QString("Усі тижні (повний розклад)") : weekTypeName(week);
}

QString MainWindow::currentHtml() const {
    return ScheduleHtml::page(viewModeTitle(currentMode()) + " " + m_entityCombo->currentText(),
                              weekFilterTitle(), m_bells, m_records, currentMode(), m_days, m_saturdays);
}

QStringList MainWindow::allGroupsHtml() const {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const int week = m_weekFilterCombo->currentData().toInt();
    const auto bells = db.getBellSchedule();
    const int days = db.studyDays();
    const auto saturdays = db.saturdayPeriod();

    QStringList pages;
    for (const auto &g : db.getGroups()) {
        pages << ScheduleHtml::page(viewModeTitle(ViewMode::Group) + " " + g.name, weekFilterTitle(), bells,
                                    db.getScheduleForGroup(g.id, week), ViewMode::Group, days, saturdays);
    }
    return pages;
}

void MainWindow::showPrintPreview(const QStringList &schedules) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageOrientation(QPageLayout::Landscape);
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);

    QPrintPreviewDialog preview(&printer, this);
    preview.resize(1000, 700);
    connect(&preview, &QPrintPreviewDialog::paintRequested, this, [&schedules](QPrinter *p) {
        ScheduleHtml::print(schedules, p);
    });
    preview.exec();
}

void MainWindow::onExportPdf() {
    if (!ensureEntitySelected()) return;

    const QString path = QFileDialog::getSaveFileName(this, "Експорт розкладу", TableFile::safeFileName(m_entityCombo->currentText()) + ".pdf", "PDF (*.pdf)");
    if (path.isEmpty()) return;

    if (ScheduleHtml::savePdf({currentHtml()}, path)) {
        Messages::information(this, "Експорт", "Розклад успішно збережено у PDF.");
    } else {
        Messages::critical(this, "Помилка", "Не вдалося створити PDF-файл.");
    }
}

void MainWindow::onExportAllGroupsPdf() {
    const QStringList schedules = allGroupsHtml();
    if (!readSucceeded()) return;
    if (schedules.isEmpty()) {
        Messages::information(this, "Експорт", "Немає жодної групи для експорту.");
        return;
    }

    const QString path = QFileDialog::getSaveFileName(this, "Експорт розкладів усіх груп", "Розклади_всіх_груп.pdf", "PDF (*.pdf)");
    if (path.isEmpty()) return;

    if (ScheduleHtml::savePdf(schedules, path)) {
        Messages::information(this, "Експорт", "Розклади всіх груп збережено в один PDF-файл.");
    } else {
        Messages::critical(this, "Помилка", "Не вдалося створити PDF-файл.");
    }
}

void MainWindow::onPrint() {
    if (!ensureEntitySelected()) return;
    showPrintPreview({currentHtml()});
}

void MainWindow::onPrintAllGroups() {
    const QStringList schedules = allGroupsHtml();
    if (!readSucceeded()) return;
    if (schedules.isEmpty()) {
        Messages::information(this, "Друк", "Немає жодної групи для друку.");
        return;
    }
    showPrintPreview(schedules);
}

// Імпорт із заміною видаляє всі пари групи, тому для групи зберігаємо повний розклад, а не лише обраний тиждень.
QList<ScheduleRecord> MainWindow::recordsForImport() const {
    return currentMode() == ViewMode::Group ? DatabaseManager::instance().getScheduleForGroup(currentEntityId()) : m_records;
}

bool MainWindow::saveScheduleXlsx(const QString &path, const QList<QStringList> &dataRows, QString &error) const {
    const ViewMode mode = currentMode();
    const int days = m_grid->columnCount();
    QXlsx::Document doc;
    const QString defaultSheet = doc.sheetNames().value(0);
    doc.addSheet("Розклад");

    QXlsx::Format titleFormat;
    titleFormat.setFontBold(true);
    titleFormat.setFontSize(14);
    titleFormat.setHorizontalAlignment(QXlsx::Format::AlignHCenter);

    const QString title = QString("%1 %2 (%3)").arg(viewModeTitle(mode), m_entityCombo->currentText(), weekFilterTitle());
    TableFile::writeText(doc, 1, 1, title, titleFormat);
    doc.mergeCells(QXlsx::CellRange(1, 1, 1, days + 1), titleFormat);

    QXlsx::Format headerFormat;
    headerFormat.setFontBold(true);
    headerFormat.setTextWrap(true);
    headerFormat.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    headerFormat.setVerticalAlignment(QXlsx::Format::AlignVCenter);
    headerFormat.setBorderStyle(QXlsx::Format::BorderThin);
    headerFormat.setFillPattern(QXlsx::Format::PatternSolid);
    headerFormat.setPatternBackgroundColor(QColor("#BBDEFB"));

    doc.write(3, 1, QString("Пара / час"), headerFormat);
    for (int c = 0; c < days; ++c) {
        doc.write(3, c + 2, scheduleDayTitle(c + 1, m_saturdays), headerFormat);
    }

    for (int r = 0; r < m_grid->rowCount(); ++r) {
        const int excelRow = r + 4;
        doc.write(excelRow, 1, m_grid->pairHeaderAt(r), headerFormat);
        int lines = 1;

        for (int c = 0; c < days; ++c) {
            QXlsx::Format cellFormat;
            cellFormat.setTextWrap(true);
            cellFormat.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
            cellFormat.setVerticalAlignment(QXlsx::Format::AlignVCenter);
            cellFormat.setBorderStyle(QXlsx::Format::BorderThin);

            QString text;
            if (const auto *item = m_grid->item(r, c)) {
                text = item->text();
                cellFormat.setFillPattern(QXlsx::Format::PatternSolid);
                const CellColors colors = m_grid->exportColorsAt(r, c);
                cellFormat.setPatternBackgroundColor(colors.background);
                cellFormat.setFontColor(colors.foreground);
            }
            TableFile::writeText(doc, excelRow, c + 2, text, cellFormat);

            // У стовпчик уміщається близько 30 літер, довший текст переноситься.
            int cellLines = 0;
            for (const QString &line : text.split(kNewLine)) cellLines += 1 + static_cast<int>(line.size()) / 30;
            lines = qMax(lines, cellLines);
        }
        doc.setRowHeight(excelRow, qBound(64, 16 * lines, 400));
    }

    doc.setColumnWidth(1, 14);
    doc.setColumnWidth(2, days + 1, 34);

    doc.addSheet("Дані");
    TableFile::writeRows(doc, dataRows);
    doc.deleteSheet(defaultSheet);
    doc.selectSheet("Розклад");

    return TableFile::saveDocument(doc, path, error);
}

void MainWindow::onExportTable() {
    if (!ensureEntitySelected()) return;
    const auto dataRows = ScheduleImporter::toRows(recordsForImport());
    if (!readSucceeded()) return;

    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(this, "Експорт розкладу", TableFile::safeFileName(m_entityCombo->currentText()) + ".xlsx",
                                                "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QString error;
    bool ok = false;
    if (TableFile::isXlsx(path)) {
        ok = saveScheduleXlsx(path, dataRows, error);
    } else {
        ok = Csv::write(path, dataRows, error);
    }

    if (ok) {
        Messages::information(this, "Експорт", currentMode() == ViewMode::Group
            ? "Розклад успішно збережено. Файл містить повний розклад групи для зворотного імпорту."
            : "Розклад успішно збережено. Файл містить лише частину розкладу груп, тому не імпортуйте його із заміною.");
    } else {
        Messages::critical(this, "Помилка", "Не вдалося зберегти файл: " + error);
    }
}

void MainWindow::onExportAllData() {
    DatabaseManager::instance().clearReadError();
    const auto records = DatabaseManager::instance().getAllScheduleRecords();
    if (!readSucceeded()) return;
    if (records.isEmpty()) {
        Messages::information(this, "Експорт", "Розклад порожній, експортувати нічого.");
        return;
    }

    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(this, "Експорт розкладу всіх груп", "Розклад_всіх_груп.xlsx",
                                                "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QString error;
    const TableFile::Sheet sheet{"Дані", ScheduleImporter::toRows(records)};
    if (TableFile::writeSheets(path, {sheet}, error)) {
        Messages::information(this, "Експорт", QString("Збережено пар: %1.").arg(records.size()));
    } else {
        Messages::critical(this, "Помилка", "Не вдалося зберегти файл: " + error);
    }
}

void MainWindow::onImportSchedule() {
    ImportScheduleDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        loadEntities(currentEntityId());
    }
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

void MainWindow::onBackupDatabase() {
    const QString defaultName = QString("schedule_backup_%1.db")
                                    .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmm"));
    const QString path = QFileDialog::getSaveFileName(this, "Резервна копія бази даних", defaultName,
                                                      "База Clashless (*.db)");
    if (path.isEmpty()) return;

    QString error;
    if (DatabaseManager::instance().backupTo(path, error)) {
        Messages::information(this, "Резервна копія", "Копію бази даних успішно збережено.");
    } else {
        Messages::critical(this, "Помилка", error);
    }
}

void MainWindow::onRestoreDatabase() {
    const QString path = QFileDialog::getOpenFileName(this, "Відновлення з копії", QString(),
                                                      "База Clashless (*.db *.sqlite)");
    if (path.isEmpty()) return;

    const QString warning = QString("Усі поточні дані буде замінено даними з копії.") + kNewLine
                            + "Поточну базу буде збережено поруч в окремому файлі."
                            + kNewLine + kNewLine + "Продовжити?";
    if (Messages::warning(this, "Підтвердження відновлення", warning,
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString error;
    QString previousPath;
    const bool ok = DatabaseManager::instance().restoreFrom(path, error, &previousPath);
    loadEntities(currentEntityId());

    if (ok) {
        QString text = "Базу даних успішно відновлено.";
        if (!previousPath.isEmpty()) text += QString(kNewLine) + "Попередню базу збережено у файлі: " + QDir::toNativeSeparators(previousPath);
        Messages::information(this, "Відновлення", text);
    } else {
        Messages::critical(this, "Помилка", error);
    }
}
