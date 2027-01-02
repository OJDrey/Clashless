#include "addentrydialog.h"
#include "language.h"
#include "theme.h"
#include "lineicon.h"
#include "lessonactions.h"
#include "scheduleanalysis.h"
#include "schedulefilter.h"
#include <QSet>
#include <algorithm>

namespace {
void selectData(QComboBox *combo, int value) {
    const int index = combo->findData(value);
    if (index >= 0) combo->setCurrentIndex(index);
}
}

AddEntryDialog::AddEntryDialog(int groupId, QWidget *parent, int editRecordId, const EntryPreset &preset)
    : QDialog(parent)
{
    setWindowTitle(editRecordId > 0 ? Lang::tr("Редагування пари") : Lang::tr("Додати пару у розклад"));
    resize(460, 570);

    auto &db = DatabaseManager::instance();

    ScheduleRecord existing;
    const bool hasExisting = editRecordId > 0 && db.getScheduleRecord(editRecordId, existing);
    if (hasExisting) m_records = db.getLessonRecords(existing);

    QSet<int> checked;
    if (!hasExisting) checked.insert(groupId);
    for (const auto &r : m_records) checked.insert(r.groupId);

    m_groupList = new GroupChecklist(this);
    m_groupList->setGroups(db.getGroups(), checked);

    m_groupsHint = new QLabel(this);
    m_groupsHint->setTextFormat(Qt::PlainText);
    m_groupsHint->setWordWrap(true);
    ThemeManager::setRole(m_groupsHint, "secondary");

    m_subgroupCombo = new QComboBox(this);
    for (int s = 0; s <= MaxSubgroup; ++s) {
        m_subgroupCombo->addItem(subgroupName(s), s);
    }
    selectData(m_subgroupCombo, hasExisting ? existing.subgroup : preset.subgroup);

    m_dayCombo = new QComboBox(this);
    m_dayCombo->addItems(scheduleDayNames());

    m_pairCombo = new QComboBox(this);
    for (const auto &b : db.getBellSchedule()) {
        m_pairCombo->addItem(Lang::tr("%1 пара (%2 - %3)").arg(b.pairNumber).arg(b.startTime, b.endTime), b.pairNumber);
    }

    m_weekTypeCombo = new QComboBox(this);
    for (int w = 0; w <= 4; ++w) {
        m_weekTypeCombo->addItem(weekTypeName(w), w);
    }
    m_weekHint = new QLabel(this);
    m_weekHint->setWordWrap(true);
    ThemeManager::setRole(m_weekHint, "secondary");
    for (const auto &r : db.getAllScheduleRecords()) {
        if (!hasExisting || !sameLesson(r, existing)) m_otherWeeks = qMax(m_otherWeeks, r.weekType);
    }

    m_subjectCombo = new SubjectCombo(this);
    m_subjectCombo->setSubjects(db.getSubjects(), Curriculum::subjectsWithPlan(db.getGroupSubjects(), db.getPlanItems()));
    updateGroups();

    m_typeCombo = new QComboBox(this);
    m_typeCombo->addItem(Lang::tr("Не вказано"), 0);
    for (const LessonType type : LessonTypes) m_typeCombo->addItem(typeName(type), static_cast<int>(type));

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
        m_subjectCombo->choose(existing.subjectId);
        selectData(m_typeCombo, static_cast<int>(existing.lessonType));
        selectData(m_teacherCombo, existing.teacherId);
        selectData(m_roomCombo, existing.classroomId);
    } else {
        if (preset.day > 0) m_dayCombo->setCurrentIndex(qBound(0, preset.day - 1, m_dayCombo->count() - 1));
        if (preset.pair > 0) selectData(m_pairCombo, preset.pair);
        selectData(m_weekTypeCombo, preset.weekType);
        if (preset.teacherId > 0) selectData(m_teacherCombo, preset.teacherId);
        if (preset.classroomId > 0) selectData(m_roomCombo, preset.classroomId);
    }

    m_findRoomBtn = new QPushButton(LineIcon::get("search"), Lang::tr("Вільні"), this);
    auto *roomRow = new QHBoxLayout();
    roomRow->addWidget(m_roomCombo, 1);
    roomRow->addWidget(m_findRoomBtn);

    auto *formLayout = new QFormLayout();
    auto *groupsColumn = new QVBoxLayout();
    groupsColumn->setSpacing(4);
    groupsColumn->addWidget(m_groupList);
    groupsColumn->addWidget(m_groupsHint);
    formLayout->addRow(Lang::tr("Групи:"), groupsColumn);
    formLayout->addRow(Lang::tr("Підгрупа:"), m_subgroupCombo);
    formLayout->addRow(Lang::tr("День тижня:"), m_dayCombo);
    formLayout->addRow(Lang::tr("Номер пари:"), m_pairCombo);
    auto *weekColumn = new QVBoxLayout();
    weekColumn->setSpacing(4);
    weekColumn->addWidget(m_weekTypeCombo);
    weekColumn->addWidget(m_weekHint);
    formLayout->addRow(Lang::tr("Цикл тижня:"), weekColumn);
    formLayout->addRow(Lang::tr("Предмет:"), m_subjectCombo);
    formLayout->addRow(Lang::tr("Тип заняття:"), m_typeCombo);
    formLayout->setRowVisible(m_typeCombo, db.usesLessonTypes());  // і прихований список зберігає тип пари
    formLayout->addRow(Lang::tr("Викладач:"), m_teacherCombo);
    formLayout->addRow(Lang::tr("Аудиторія:"), roomRow);
    m_pinCheck = new QCheckBox(Lang::tr("Закріпити: складання розкладу її не перенесе"), this);
    m_pinCheck->setChecked(hasExisting && existing.pinned);
    formLayout->addRow("", m_pinCheck);

    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    m_saveBtn->setDefault(true);
    ThemeManager::setRole(m_saveBtn, "primary");
    m_cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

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
    updateWeekHint();

    connect(m_groupList, &QListWidget::itemChanged, this, &AddEntryDialog::updateGroups);
    connect(m_subgroupCombo, &QComboBox::currentIndexChanged, this, &AddEntryDialog::updateGroups);
    connect(m_weekTypeCombo, &QComboBox::currentIndexChanged, this, &AddEntryDialog::updateWeekHint);
    connect(m_saveBtn, &QPushButton::clicked, this, &AddEntryDialog::onSaveClicked);
    connect(m_findRoomBtn, &QPushButton::clicked, this, &AddEntryDialog::onFindRoomClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

// Групи без указаної кількості студентів не враховано; тоді allKnown = false.
int AddEntryDialog::plannedStudents(bool *allKnown) const {
    int total = 0;
    if (allKnown) *allKnown = true;
    for (const auto &g : m_groupList->checkedGroups()) {
        const int students = studentsOnLesson(g.students, g.subgroups, m_subgroupCombo->currentData().toInt());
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
    common.subjectName = m_subjectCombo->currentText();
    common.wish = db.getTeacherWishes(lesson.teacherId).at(lesson.dayOfWeek, lesson.pairNumber);
    for (const auto &room : db.getClassrooms()) {
        if (room.id != lesson.classroomId) continue;
        common.roomNumber = room.roomNumber;
        common.roomCapacity = room.capacity;
    }

    QList<ScheduleRecord> records;
    for (const auto &g : m_groupList->checkedGroups()) {
        ScheduleRecord r = common;
        r.groupId = g.id;
        r.groupName = g.name;
        r.students = studentsOnLesson(g.students, g.subgroups, lesson.subgroup);
        records.append(r);
    }
    return records;
}

void AddEntryDialog::updateGroups() {
    QStringList names;
    QList<int> ids;
    for (const auto &g : m_groupList->checkedGroups()) {
        names << g.name;
        ids << g.id;
    }
    m_subjectCombo->setGroups(ids);
    bool allKnown = true;
    const int students = plannedStudents(&allKnown);
    QString text = names.size() > 1 ? Lang::tr("Потік: ") + names.join(", ") : Lang::tr("Для потокової пари позначте кілька груп");
    if (students > 0) text += Lang::tr(". Студентів: %1%2").arg(allKnown ? "" : Lang::tr("щонайменше ")).arg(students);
    m_groupsHint->setText(text);
}

void AddEntryDialog::updateWeekHint() {
    const int type = m_weekTypeCombo->currentData().toInt();
    QString text = Lang::tr("Пара проходить ") + ScheduleAnalyzer::weekFrequency(type, ScheduleAnalyzer::cycleLength(qMax(type, m_otherWeeks)));
    if ((type == 1 || type == 2) && m_otherWeeks > 2) text += Lang::tr(", бо в розкладі є пари 3-го чи 4-го тижня");
    m_weekHint->setText(text);
}

void AddEntryDialog::onSaveClicked() {
    QList<int> groupIds;
    for (const auto &g : m_groupList->checkedGroups()) groupIds << g.id;
    if (groupIds.isEmpty()) {
        Messages::information(this, Lang::tr("Групи"), Lang::tr("Позначте хоча б одну групу."));
        return;
    }

    ScheduleRecord lesson;
    lesson.dayOfWeek = m_dayCombo->currentIndex() + 1;
    lesson.pairNumber = m_pairCombo->currentData().toInt();
    lesson.weekType = m_weekTypeCombo->currentData().toInt();
    lesson.subgroup = m_subgroupCombo->currentData().toInt();
    lesson.subjectId = m_subjectCombo->currentData().toInt();
    lesson.lessonType = LessonType(m_typeCombo->currentData().toInt());
    lesson.teacherId = m_teacherCombo->currentData().toInt();
    lesson.classroomId = m_roomCombo->currentData().toInt();
    lesson.pinned = m_pinCheck->isChecked();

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
            ? Messages::choose(this, Lang::tr("Групи"), Lang::tr("Видалити цю пару з розкладу: ") + names + "?", {Lang::tr("Видалити")})
            : Messages::choose(this, Lang::tr("Групи"), Lang::tr("Без позначки: ") + names + Lang::tr(". Видалити там цю пару чи залишити як була?"),
                               {Lang::tr("Видалити"), Lang::tr("Залишити")});
        if (action < 0) return;
        if (action == 0) replacedIds += uncheckedIds;
    }

    DatabaseManager::instance().clearReadError();
    if (!LessonActions::save(this, m_records.isEmpty() ? Lang::tr("додавання пари") : Lang::tr("зміна пари"), lesson, plannedRecords(lesson), m_records, replacedIds)) return;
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
        Messages::critical(this, Lang::tr("Вільні аудиторії"), Messages::readFailure(db.readError()));
        return;
    }
    if (rooms.isEmpty()) {
        Messages::information(this, Lang::tr("Вільні аудиторії"), Lang::tr("На вибраний час усі аудиторії зайняті."));
        return;
    }

    // Спершу аудиторії, де вистачить місць, від найменшої; замалі лишаються в кінці списку.
    const int students = plannedStudents();
    std::stable_partition(rooms.begin(), rooms.end(), [students](const ClassroomItem &r) { return r.capacity >= students; });

    QStringList labels;
    for (const auto &r : rooms) {
        labels << roomLabel(r) + (r.capacity < students ? Lang::tr(" - замала") : "");
    }

    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, Lang::tr("Вільні аудиторії"),
                                                 students > 0 ? Lang::tr("Оберіть аудиторію (студентів: %1):").arg(students)
                                                              : Lang::tr("Оберіть аудиторію (від найменшої місткості):"), labels, 0, false, &ok);
    if (!ok) return;

    selectData(m_roomCombo, rooms.at(qMax(0, labels.indexOf(chosen))).id);
}
