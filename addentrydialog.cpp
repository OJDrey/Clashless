#include "addentrydialog.h"
#include "theme.h"
#include "lineicon.h"
#include "scheduleanalysis.h"
#include <QSet>
#include <algorithm>

namespace {
constexpr int StudentsRole = Qt::UserRole + 1;
constexpr int SubgroupsRole = Qt::UserRole + 2;

QString roomLabel(const ClassroomItem &room) {
    return QString("Ауд. %1 (місткість: %2)").arg(room.roomNumber, QString::number(room.capacity));
}

QStringList descriptions(const QList<ScheduleAnalyzer::Conflict> &remarks) {
    QStringList texts;
    for (const auto &r : remarks) texts << r.description;
    return texts;
}

void selectData(QComboBox *combo, int value) {
    const int index = combo->findData(value);
    if (index >= 0) combo->setCurrentIndex(index);
}
}

AddEntryDialog::AddEntryDialog(int groupId, QWidget *parent, int editRecordId, const EntryPreset &preset)
    : QDialog(parent)
{
    setWindowTitle(editRecordId > 0 ? "Редагування пари" : "Додати пару у розклад");
    resize(460, 540);

    auto &db = DatabaseManager::instance();

    ScheduleRecord existing;
    const bool hasExisting = editRecordId > 0 && db.getScheduleRecord(editRecordId, existing);
    if (hasExisting) m_records = db.getLessonRecords(existing);

    QSet<int> checked;
    if (!hasExisting) checked.insert(groupId);
    for (const auto &r : m_records) checked.insert(r.groupId);

    // Позначені групи стоять першими, щоб у довгому списку їх було видно без прокрутки.
    m_groupList = new QListWidget(this);
    int checkedCount = 0;
    for (const auto &g : db.getGroups()) {
        const bool isChecked = checked.contains(g.id);
        auto *item = new QListWidgetItem(g.name);
        item->setData(Qt::UserRole, g.id);
        item->setData(StudentsRole, g.students);
        item->setData(SubgroupsRole, g.subgroups);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
        m_groupList->insertItem(isChecked ? checkedCount++ : m_groupList->count(), item);
    }
    m_groupList->setCurrentRow(0);

    m_groupsHint = new QLabel(this);
    m_groupsHint->setTextFormat(Qt::PlainText);
    m_groupsHint->setWordWrap(true);
    ThemeManager::setRole(m_groupsHint, "secondary");

    m_subgroupCombo = new QComboBox(this);
    for (int s = 0; s <= MaxSubgroup; ++s) {
        m_subgroupCombo->addItem(subgroupName(s), s);
    }
    selectData(m_subgroupCombo, hasExisting ? existing.subgroup : preset.subgroup);
    updateGroupsHint();

    m_dayCombo = new QComboBox(this);
    m_dayCombo->addItems({"Понеділок", "Вівторок", "Середа", "Четвер", "П'ятниця"});

    m_pairCombo = new QComboBox(this);
    for (const auto &b : db.getBellSchedule()) {
        m_pairCombo->addItem(QString("%1 пара (%2 - %3)").arg(b.pairNumber).arg(b.startTime, b.endTime), b.pairNumber);
    }

    m_weekTypeCombo = new QComboBox(this);
    for (int w = 0; w <= 4; ++w) {
        m_weekTypeCombo->addItem(weekTypeName(w), w);
    }

    m_subjectCombo = new QComboBox(this);
    for (const auto &s : db.getSubjects()) {
        m_subjectCombo->addItem(s.name, s.id);
    }

    m_teacherCombo = new QComboBox(this);
    for (const auto &t : db.getTeachers()) {
        m_teacherCombo->addItem(t.name, t.id);
    }

    m_roomCombo = new QComboBox(this);
    for (const auto &r : db.getClassrooms()) {
        m_roomCombo->addItem(roomLabel(r), r.id);
    }

    if (hasExisting) {
        m_dayCombo->setCurrentIndex(qBound(0, existing.dayOfWeek - 1, m_dayCombo->count() - 1));
        selectData(m_pairCombo, existing.pairNumber);
        selectData(m_weekTypeCombo, existing.weekType);
        selectData(m_subjectCombo, existing.subjectId);
        selectData(m_teacherCombo, existing.teacherId);
        selectData(m_roomCombo, existing.classroomId);
    } else {
        if (preset.day > 0) m_dayCombo->setCurrentIndex(qBound(0, preset.day - 1, m_dayCombo->count() - 1));
        if (preset.pair > 0) selectData(m_pairCombo, preset.pair);
        selectData(m_weekTypeCombo, preset.weekType);
        if (preset.teacherId > 0) selectData(m_teacherCombo, preset.teacherId);
        if (preset.classroomId > 0) selectData(m_roomCombo, preset.classroomId);
    }

    m_findRoomBtn = new QPushButton(LineIcon::get("search"), "Вільні", this);
    auto *roomRow = new QHBoxLayout();
    roomRow->addWidget(m_roomCombo, 1);
    roomRow->addWidget(m_findRoomBtn);

    auto *formLayout = new QFormLayout();
    auto *groupsColumn = new QVBoxLayout();
    groupsColumn->setSpacing(4);
    groupsColumn->addWidget(m_groupList);
    groupsColumn->addWidget(m_groupsHint);
    formLayout->addRow("Групи:", groupsColumn);
    formLayout->addRow("Підгрупа:", m_subgroupCombo);
    formLayout->addRow("День тижня:", m_dayCombo);
    formLayout->addRow("Номер пари:", m_pairCombo);
    formLayout->addRow("Цикл тижня:", m_weekTypeCombo);
    formLayout->addRow("Предмет:", m_subjectCombo);
    formLayout->addRow("Викладач:", m_teacherCombo);
    formLayout->addRow("Аудиторія:", roomRow);

    m_saveBtn = new QPushButton("Зберегти", this);
    m_saveBtn->setDefault(true);
    ThemeManager::setRole(m_saveBtn, "primary");
    m_cancelBtn = new QPushButton("Скасувати", this);

    auto *btnLayout = new QHBoxLayout();
    btnLayout->addStretch(1);
    btnLayout->addWidget(m_saveBtn);
    btnLayout->addWidget(m_cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(formLayout, 1);
    mainLayout->addLayout(btnLayout);

    const bool hasData = m_pairCombo->count() && m_subjectCombo->count()
                         && m_teacherCombo->count() && m_roomCombo->count()
                         && m_groupList->count();
    m_saveBtn->setEnabled(hasData);

    // Позначку перемикає клік по всьому рядку. Квадратик Qt перемикає сам, і тоді itemChanged приходить раніше за itemClicked.
    connect(m_groupList, &QListWidget::itemPressed, this, [this] { m_rowPressed = true; });
    connect(m_groupList, &QListWidget::itemChanged, this, [this] { m_rowPressed = false; });
    connect(m_groupList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (m_rowPressed) item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
    connect(m_groupList, &QListWidget::itemChanged, this, &AddEntryDialog::updateGroupsHint);
    connect(m_subgroupCombo, &QComboBox::currentIndexChanged, this, &AddEntryDialog::updateGroupsHint);
    connect(m_saveBtn, &QPushButton::clicked, this, &AddEntryDialog::onSaveClicked);
    connect(m_findRoomBtn, &QPushButton::clicked, this, &AddEntryDialog::onFindRoomClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

QList<int> AddEntryDialog::checkedGroups() const {
    QList<int> ids;
    for (int i = 0; i < m_groupList->count(); ++i) {
        const auto *item = m_groupList->item(i);
        if (item->checkState() == Qt::Checked) ids << item->data(Qt::UserRole).toInt();
    }
    return ids;
}

// Групи без указаної кількості студентів не враховано; тоді allKnown = false.
int AddEntryDialog::plannedStudents(bool *allKnown) const {
    int total = 0;
    if (allKnown) *allKnown = true;
    for (int i = 0; i < m_groupList->count(); ++i) {
        const auto *item = m_groupList->item(i);
        if (item->checkState() != Qt::Checked) continue;
        const int students = studentsOnLesson(item->data(StudentsRole).toInt(), item->data(SubgroupsRole).toInt(),
                                              m_subgroupCombo->currentData().toInt());
        if (students == 0 && allKnown) *allKnown = false;
        total += students;
    }
    return total;
}

// Записи, якими стане пара, з усім потрібним для перевірки місць і побажань викладача.
QList<ScheduleRecord> AddEntryDialog::plannedRecords(const ScheduleRecord &lesson) const {
    auto &db = DatabaseManager::instance();
    ScheduleRecord common = lesson;
    common.teacherName = m_teacherCombo->currentText();
    common.teacherUnavailable = containsTime(db.getTeacherBusyTimes(lesson.teacherId), lesson.dayOfWeek, lesson.pairNumber);
    for (const auto &room : db.getClassrooms()) {
        if (room.id != lesson.classroomId) continue;
        common.roomNumber = room.roomNumber;
        common.roomCapacity = room.capacity;
    }

    QList<ScheduleRecord> records;
    for (int i = 0; i < m_groupList->count(); ++i) {
        const auto *item = m_groupList->item(i);
        if (item->checkState() != Qt::Checked) continue;
        ScheduleRecord r = common;
        r.groupId = item->data(Qt::UserRole).toInt();
        r.groupName = item->text();
        r.students = studentsOnLesson(item->data(StudentsRole).toInt(), item->data(SubgroupsRole).toInt(), lesson.subgroup);
        records.append(r);
    }
    return records;
}

void AddEntryDialog::updateGroupsHint() {
    QStringList names;
    for (int i = 0; i < m_groupList->count(); ++i) {
        const auto *item = m_groupList->item(i);
        if (item->checkState() == Qt::Checked) names << item->text();
    }
    bool allKnown = true;
    const int students = plannedStudents(&allKnown);
    QString text = names.size() > 1 ? "Потік: " + names.join(", ") : QString("Для потокової пари позначте кілька груп");
    if (students > 0) text += QString(". Студентів: %1%2").arg(allKnown ? "" : "щонайменше ").arg(students);
    m_groupsHint->setText(text);
}

void AddEntryDialog::onSaveClicked() {
    const QList<int> groupIds = checkedGroups();
    if (groupIds.isEmpty()) {
        Messages::information(this, "Групи", "Позначте хоча б одну групу.");
        return;
    }

    ScheduleRecord lesson;
    lesson.dayOfWeek = m_dayCombo->currentIndex() + 1;
    lesson.pairNumber = m_pairCombo->currentData().toInt();
    lesson.weekType = m_weekTypeCombo->currentData().toInt();
    lesson.subgroup = m_subgroupCombo->currentData().toInt();
    lesson.subjectId = m_subjectCombo->currentData().toInt();
    lesson.teacherId = m_teacherCombo->currentData().toInt();
    lesson.classroomId = m_roomCombo->currentData().toInt();

    QList<int> replacedIds, uncheckedIds;
    QStringList uncheckedNames;
    for (const auto &r : m_records) {
        if (groupIds.contains(r.groupId)) {
            replacedIds << r.id;
        } else {
            uncheckedIds << r.id;
            uncheckedNames << r.groupName;
        }
    }
    if (!uncheckedIds.isEmpty()) {
        // Незмінену пару залишити не можна: група знову опинилася б у тому самому потоці.
        const QString names = uncheckedNames.join(", ");
        const int action = sameLesson(lesson, m_records.first())
            ? Messages::choose(this, "Групи", "Видалити цю пару з розкладу: " + names + "?", {"Видалити"})
            : Messages::choose(this, "Групи", "Без позначки: " + names + ". Видалити там цю пару чи залишити як була?",
                               {"Видалити", "Залишити"});
        if (action < 0) return;
        if (action == 0) replacedIds += uncheckedIds;
    }

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    QStringList joined;
    QList<ScheduleRecord> planned = plannedRecords(lesson);
    for (const auto &r : db.getLessonRecords(lesson)) {
        if (groupIds.contains(r.groupId) || replacedIds.contains(r.id)) continue;
        joined << r.groupName;
        planned << r;
    }
    QStringList groupNames;
    for (const auto &r : planned) groupNames << r.groupName;
    sortNames(groupNames);
    planned.first().groupNames = groupNames;
    if (!db.readError().isEmpty()) {
        Messages::critical(this, "Помилка", Messages::readFailure(db.readError()));
        return;
    }
    if (!joined.isEmpty()
        && Messages::question(this, "Потокова пара", "Така сама пара в цей час уже є в розкладі: " + joined.join(", ")
                                                         + ". Об'єднати групи в потік?") != QMessageBox::Yes) {
        return;
    }

    // Про зауваження, які ця пара вже мала в той самий час, удруге не питаємо.
    const QStringList accepted = descriptions(ScheduleAnalyzer::findRemarks(m_records));
    const bool sameTime = !m_records.isEmpty() && m_records.first().dayOfWeek == lesson.dayOfWeek
                          && m_records.first().pairNumber == lesson.pairNumber;
    QStringList remarks = descriptions(ScheduleAnalyzer::findRemarks(planned));
    if (sameTime) remarks.removeIf([&accepted](const QString &text) { return accepted.contains(text); });
    if (!remarks.isEmpty()
        && Messages::choose(this, "Зауваження", remarks.join(kNewLine) + kNewLine + kNewLine + "Зберегти пару попри це?",
                            {"Зберегти"}) != 0) {
        return;
    }

    QString errorMsg;
    if (!db.saveLesson(lesson, groupIds, replacedIds, errorMsg)) {
        Messages::critical(this, m_records.isEmpty() ? "Помилка створення" : "Помилка редагування", errorMsg);
        return;
    }
    accept();
}

void AddEntryDialog::onFindRoomClicked() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    // Власна аудиторія пари вільна для неї самої, хоч її займають записи всіх груп потоку.
    QList<int> ownIds;
    for (const auto &r : m_records) ownIds << r.id;
    auto rooms = db.getFreeClassrooms(
        m_dayCombo->currentIndex() + 1, m_pairCombo->currentData().toInt(),
        m_weekTypeCombo->currentData().toInt(), ownIds);

    if (!db.readError().isEmpty()) {
        Messages::critical(this, "Вільні аудиторії", Messages::readFailure(db.readError()));
        return;
    }
    if (rooms.isEmpty()) {
        Messages::information(this, "Вільні аудиторії", "На вибраний час усі аудиторії зайняті.");
        return;
    }

    // Спершу аудиторії, де вистачить місць, від найменшої; замалі лишаються в кінці списку.
    const int students = plannedStudents();
    std::stable_partition(rooms.begin(), rooms.end(), [students](const ClassroomItem &r) { return r.capacity >= students; });

    QStringList labels;
    for (const auto &r : rooms) {
        labels << roomLabel(r) + (r.capacity < students ? " - замала" : "");
    }

    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, "Вільні аудиторії",
                                                 students > 0 ? QString("Оберіть аудиторію (студентів: %1):").arg(students)
                                                              : QString("Оберіть аудиторію (від найменшої місткості):"), labels, 0, false, &ok);
    if (!ok) return;

    selectData(m_roomCombo, rooms.at(qMax(0, labels.indexOf(chosen))).id);
}
