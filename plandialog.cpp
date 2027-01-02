#include "plandialog.h"
#include "language.h"
#include "curriculum.h"
#include "schedulefilter.h"
#include "filedialogs.h"
#include "generatedialog.h"
#include "groupchecklist.h"
#include "lineicon.h"
#include "messages.h"
#include "subjectcombo.h"
#include "tablefile.h"
#include "theme.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>
#include <algorithm>

namespace {
void selectData(QComboBox *combo, int value) {
    const int index = combo->findData(value);
    if (index >= 0) combo->setCurrentIndex(index);
}

QString planLine(const PlanItem &item) {
    return groupLabel(item.groupNames.join(", "), item.subgroup) + ", " + subjectWithType(item.subjectName, item.shownType());
}

// Аудиторія рядка: певна, будь-яка певного типу або просто будь-яка.
QString roomText(const PlanItem &item) {
    if (!item.roomNumber.isEmpty()) return item.roomNumber;
    const QString type = typeName(item.neededRoomType()).toLower();
    return type.isEmpty() ? Lang::tr("будь-яка") : Lang::tr("будь-яка (%1)").arg(type);
}

// Вікно одного рядка плану. Повертає true, якщо рядок збережено.
bool editPlanItem(QWidget *parent, const PlanItem &initial) {
    auto &db = DatabaseManager::instance();
    db.clearReadError();

    QDialog dlg(parent);
    dlg.setWindowTitle(initial.id > 0 ? Lang::tr("Редагування рядка плану") : Lang::tr("Новий рядок плану"));
    dlg.resize(460, 530);

    auto *groupList = new GroupChecklist(&dlg);
    groupList->setGroups(db.getGroups(), QSet<int>(initial.groupIds.cbegin(), initial.groupIds.cend()));
    auto *groupsHint = new QLabel(Lang::tr("Кілька позначених груп означають потокову пару"), &dlg);
    groupsHint->setWordWrap(true);
    ThemeManager::setRole(groupsHint, "secondary");

    auto *subgroupCombo = new QComboBox(&dlg);
    for (int s = 0; s <= MaxSubgroup; ++s) subgroupCombo->addItem(subgroupName(s), s);
    auto *subjectCombo = new SubjectCombo(&dlg);
    subjectCombo->setSubjects(db.getSubjects(), Curriculum::subjectsWithPlan(db.getGroupSubjects(), db.getPlanItems()));
    const auto updateSubjects = [groupList, subjectCombo] {
        QList<int> ids;
        for (const auto &g : groupList->checkedGroups()) ids << g.id;
        subjectCombo->setGroups(ids);
    };
    updateSubjects();
    QObject::connect(groupList, &QListWidget::itemChanged, subjectCombo, updateSubjects);
    auto *typeCombo = new QComboBox(&dlg);
    typeCombo->addItem(Lang::tr("Не вказано"), 0);
    for (const LessonType type : LessonTypes) typeCombo->addItem(typeName(type), static_cast<int>(type));
    auto *teacherCombo = new QComboBox(&dlg);
    for (const auto &t : db.getTeachers()) teacherCombo->addItem(t.name, t.id);
    // Від'ємне число в списку аудиторій означає тип: рядкові потрібна або певна аудиторія, або будь-яка такого типу.
    const bool roomTypes = db.usesRoomTypes();
    auto *roomCombo = new QComboBox(&dlg);
    roomCombo->addItem(Lang::tr("Будь-яка, де вистачить місць"), 0);
    for (const RoomType type : RoomTypes) {
        if (roomTypes) roomCombo->addItem(Lang::tr("Будь-яка (%1)").arg(typeName(type).toLower()), -static_cast<int>(type));
    }
    for (const auto &r : db.getClassrooms()) roomCombo->addItem(roomLabel(r), r.id);
    auto *pairsSpin = new QDoubleSpinBox(&dlg);
    pairsSpin->setDecimals(1);
    pairsSpin->setSingleStep(0.5);
    pairsSpin->setRange(0.5, MaxPlanPairs / 2.0);
    pairsSpin->setToolTip(Lang::tr("0,5 означає пару через тиждень"));

    if (!db.readError().isEmpty()) {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return false;
    }
    selectData(subgroupCombo, initial.subgroup);
    subjectCombo->choose(initial.subjectId);
    selectData(typeCombo, static_cast<int>(initial.lessonType));
    selectData(teacherCombo, initial.teacherId);
    selectData(roomCombo, initial.classroomId > 0 ? initial.classroomId : -static_cast<int>(initial.neededRoomType()));
    pairsSpin->setValue(initial.pairsPerTwoWeeks / 2.0);

    auto *groupsColumn = new QVBoxLayout();
    groupsColumn->setSpacing(4);
    groupsColumn->addWidget(groupList);
    groupsColumn->addWidget(groupsHint);
    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Групи:"), groupsColumn);
    form->addRow(Lang::tr("Підгрупа:"), subgroupCombo);
    form->addRow(Lang::tr("Предмет:"), subjectCombo);
    form->addRow(Lang::tr("Тип заняття:"), typeCombo);
    form->setRowVisible(typeCombo, db.usesLessonTypes());  // і прихований список зберігає тип рядка
    form->addRow(Lang::tr("Викладач:"), teacherCombo);
    form->addRow(Lang::tr("Пар на тиждень:"), pairsSpin);
    form->addRow(Lang::tr("Аудиторія:"), roomCombo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(Lang::tr("Зберегти"));
    buttons->button(QDialogButtonBox::Cancel)->setText(Lang::tr("Скасувати"));
    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(form, 1);
    layout->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        PlanItem item = initial;
        item.groupIds.clear();
        item.groupNames.clear();
        for (const auto &g : groupList->checkedGroups()) {
            item.groupIds << g.id;
            item.groupNames << g.name;
        }
        item.subgroup = subgroupCombo->currentData().toInt();
        item.subjectId = subjectCombo->currentData().toInt();
        item.subjectName = subjectCombo->currentText();
        item.lessonType = LessonType(typeCombo->currentData().toInt());
        item.teacherId = teacherCombo->currentData().toInt();
        const int room = roomCombo->currentData().toInt();
        item.classroomId = qMax(0, room);
        if (roomTypes) item.roomType = RoomType(qMax(0, -room));
        item.pairsPerTwoWeeks = qRound(pairsSpin->value() * 2);

        QString error;
        const UndoStep step((initial.id > 0 ? Lang::tr("зміна плану: ") : Lang::tr("додавання до плану: ")) + planLine(item));
        if (db.savePlanItem(item, error)) dlg.accept();
        else Messages::critical(&dlg, Lang::tr("Рядок не збережено"), error);
    });
    return dlg.exec() == QDialog::Accepted;
}
}

PlanDialog::PlanDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Навчальний план"));
    resize(1060, 620);

    auto *addBtn = new QPushButton(LineIcon::get("plus"), Lang::tr("Додати"), this);
    auto *editBtn = new QPushButton(LineIcon::get("pencil"), Lang::tr("Редагувати"), this);
    auto *deleteBtn = new QPushButton(LineIcon::get("trash"), Lang::tr("Видалити"), this);
    auto *takeBtn = new QPushButton(LineIcon::get("calendar"), Lang::tr("Взяти з розкладу"), this);
    takeBtn->setToolTip(Lang::tr("Додає до плану пари розкладу, яких у ньому ще немає"));
    m_groupCombo = new NameCombo(this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(addBtn);
    topLayout->addWidget(editBtn);
    topLayout->addWidget(deleteBtn);
    topLayout->addWidget(takeBtn);
    topLayout->addStretch(1);
    topLayout->addWidget(new QLabel(Lang::tr("Група:"), this));
    topLayout->addWidget(m_groupCombo);

    const QStringList headers = {Lang::tr("Групи"), Lang::tr("Підгрупа"), Lang::tr("Предмет"), Lang::tr("Тип заняття"), Lang::tr("Викладач"), Lang::tr("Пар на тиждень"), Lang::tr("Аудиторія"), Lang::tr("У розкладі")};
    m_tableWidget = new QTableWidget(0, headers.size(), this);
    m_tableWidget->setHorizontalHeaderLabels(headers);
    m_tableWidget->verticalHeader()->hide();
    m_tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    for (int column : {0, 2, 4}) m_tableWidget->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Stretch);
    m_tableWidget->setColumnHidden(3, !DatabaseManager::instance().usesLessonTypes());
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(true);
    m_missingLabel = new QLabel(this);
    m_missingLabel->setTextFormat(Qt::PlainText);
    m_missingLabel->setWordWrap(true);

    auto *importBtn = new QPushButton(LineIcon::get("import"), Lang::tr("Імпорт (Excel/CSV)"), this);
    auto *exportBtn = new QPushButton(LineIcon::get("export"), Lang::tr("Експорт (Excel/CSV)"), this);
    m_generateBtn = new QPushButton(LineIcon::get("generate", QPalette::HighlightedText), Lang::tr("Скласти розклад..."), this);
    ThemeManager::setRole(m_generateBtn, "primary");
    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(importBtn);
    bottomLayout->addWidget(exportBtn);
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(m_generateBtn);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_tableWidget);
    mainLayout->addWidget(m_summaryLabel);
    mainLayout->addWidget(m_missingLabel);
    mainLayout->addLayout(bottomLayout);

    connect(addBtn, &QPushButton::clicked, this, &PlanDialog::onAddClicked);
    connect(editBtn, &QPushButton::clicked, this, &PlanDialog::onEditClicked);
    connect(m_tableWidget, &QTableWidget::cellDoubleClicked, this, &PlanDialog::onEditClicked);
    connect(deleteBtn, &QPushButton::clicked, this, &PlanDialog::onDeleteClicked);
    connect(takeBtn, &QPushButton::clicked, this, &PlanDialog::onTakeClicked);
    connect(importBtn, &QPushButton::clicked, this, &PlanDialog::onImportClicked);
    connect(exportBtn, &QPushButton::clicked, this, &PlanDialog::onExportClicked);
    connect(m_generateBtn, &QPushButton::clicked, this, &PlanDialog::onGenerateClicked);
    connect(m_groupCombo, &QComboBox::currentIndexChanged, this, &PlanDialog::showPlan);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    reload();
}

void PlanDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto plan = db.getPlanItems();
    const auto placed = Curriculum::cover(plan, db.getAllScheduleRecords()).placed;
    const auto groups = db.getGroups();
    const auto subjects = db.getSubjects();
    const auto missing = Curriculum::missingInPlan(db.getGroupSubjects(), plan);
    if (!db.readError().isEmpty()) {
        // Поки вікно ще не показано, про збій повідомляє той, хто його відкриває.
        if (isVisible()) Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    // Новий рядок стає вибраним, тоді наступний предмет додається тій самій групі.
    const PlanItem *current = currentItem();
    int selected = current ? current->id : 0;
    const int row = m_tableWidget->currentRow();
    if (plan.size() == m_plan.size() + 1) {
        for (const auto &item : plan) {
            const bool known = std::any_of(m_plan.cbegin(), m_plan.cend(), [&item](const PlanItem &old) { return old.id == item.id; });
            if (!known) selected = item.id;
        }
    }
    m_plan = plan;
    m_placed = placed;
    m_subjects = subjects;
    m_missing = missing;

    {
        const QSignalBlocker blocker(m_groupCombo);
        const int current = m_groupCombo->currentData().toInt();
        m_groupCombo->clear();
        m_groupCombo->addItem(Lang::tr("Усі групи"), 0);
        for (const auto &g : groups) m_groupCombo->addItem(g.name, g.id);
        selectData(m_groupCombo, current);
    }
    m_generateBtn->setEnabled(!m_plan.isEmpty());
    showPlan();
    selectItem(selected);
    if (m_tableWidget->currentRow() < 0 && row >= 0) m_tableWidget->setCurrentCell(qMin(row, m_tableWidget->rowCount() - 1), 0);  // після видалення
}

void PlanDialog::selectItem(int id) {
    for (int row = 0; row < m_tableWidget->rowCount(); ++row) {
        if (m_tableWidget->item(row, 0)->data(Qt::UserRole).toInt() == id) m_tableWidget->setCurrentCell(row, 0);
    }
}

void PlanDialog::showPlan() {
    const int groupId = m_groupCombo->currentData().toInt();
    const auto *current = m_tableWidget->item(m_tableWidget->currentRow(), 0);
    const int selected = current ? current->data(Qt::UserRole).toInt() : 0;
    int needed = 0, ready = 0;
    m_tableWidget->setRowCount(0);
    for (const PlanItem &item : std::as_const(m_plan)) {
        if (groupId > 0 && !item.groupIds.contains(groupId)) continue;
        const int need = Curriculum::neededPerFourWeeks(item);
        const int placed = m_placed.value(item.id);
        needed += need;
        ready += qMin(need, placed);

        const QStringList cells = {
            item.groupNames.join(", "), item.subgroup > 0 ? QString::number(item.subgroup) : QString(), item.subjectName, typeName(item.shownType()),
            item.teacherName, Curriculum::pairsText(need / 4.0), roomText(item),
            Lang::tr("%1 з %2").arg(Curriculum::pairsText(placed / 4.0), Curriculum::pairsText(need / 4.0))};
        const int row = m_tableWidget->rowCount();
        m_tableWidget->insertRow(row);
        for (int c = 0; c < cells.size(); ++c) {
            auto *cell = new QTableWidgetItem(cells[c]);
            if (c == 1 || c == 5) cell->setTextAlignment(Qt::AlignCenter);
            if (c == 0) {
                cell->setData(Qt::UserRole, item.id);
                cell->setIcon(ThemeManager::colorDot(QColor(item.colorHex)));
            }
            if (c == cells.size() - 1 && placed >= need) cell->setIcon(LineIcon::colored("check", ThemePalette::successColor(palette())));
            m_tableWidget->setItem(row, c, cell);
        }
    }
    selectItem(selected);

    const bool empty = m_plan.isEmpty();
    ThemeManager::setRole(m_summaryLabel, empty ? "secondary" : "strong");
    m_summaryLabel->setText(empty ? Lang::tr("План порожній. Додайте рядки, імпортуйте файл або візьміть пари, які вже є в розкладі.")
                                  : Lang::tr("Пар на тиждень за планом: %1 | у розкладі: %2 | лишилося поставити: %3")
                                        .arg(Curriculum::pairsText(needed / 4.0), Curriculum::pairsText(ready / 4.0), Curriculum::pairsText((needed - ready) / 4.0)));

    QStringList missing;
    for (const auto &s : std::as_const(m_subjects)) {
        if (m_missing.value(groupId).contains(s.id)) missing << s.name;
    }
    for (int i = 1; groupId == 0 && i < m_groupCombo->count(); ++i) {
        const auto count = m_missing.value(m_groupCombo->itemData(i).toInt()).size();
        if (count > 0) missing << QString("%1 (%2)").arg(m_groupCombo->itemText(i)).arg(count);
    }
    m_missingLabel->setText((groupId > 0 ? Lang::tr("Предмети групи, яких ще немає в плані: ") : Lang::tr("У плані ще немає частини предметів груп: ")) + missing.join(", "));
    m_missingLabel->setVisible(!missing.isEmpty());
}

const PlanItem *PlanDialog::currentItem() const {
    const auto *cell = m_tableWidget->item(m_tableWidget->currentRow(), 0);
    if (!cell) return nullptr;
    const auto it = std::find_if(m_plan.cbegin(), m_plan.cend(), [cell](const PlanItem &item) { return item.id == cell->data(Qt::UserRole).toInt(); });
    return it != m_plan.cend() ? &*it : nullptr;
}

// Перший предмет, якого немає в плані жодної з груп, хоча він позначений для кожної.
int PlanDialog::missingSubject(const QList<int> &groupIds) const {
    for (const auto &s : m_subjects) {
        const bool missing = std::all_of(groupIds.cbegin(), groupIds.cend(), [&](int id) { return m_missing.value(id).contains(s.id); });
        if (missing && !groupIds.isEmpty()) return s.id;
    }
    return 0;
}

void PlanDialog::onAddClicked() {
    PlanItem item;
    // Предмети однієї групи зазвичай додають підряд, тому група та сама, що й у вибраному рядку чи фільтрі.
    if (const PlanItem *current = currentItem()) item.groupIds = current->groupIds;
    else if (m_groupCombo->currentData().toInt() > 0) item.groupIds << m_groupCombo->currentData().toInt();
    item.subjectId = missingSubject(item.groupIds);
    // Потоку, до якого належить вибраний рядок, усього вистачає, а групі з фільтра ще ні.
    const int groupId = m_groupCombo->currentData().toInt();
    if (item.subjectId == 0 && missingSubject({groupId}) > 0) {
        item.groupIds = {groupId};
        item.subjectId = missingSubject({groupId});
    }
    if (editPlanItem(this, item)) reload();
}

void PlanDialog::onEditClicked() {
    const PlanItem *item = currentItem();
    if (!item) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть рядок плану для редагування."));
        return;
    }
    if (editPlanItem(this, *item)) reload();
}

void PlanDialog::onDeleteClicked() {
    const PlanItem *item = currentItem();
    if (!item) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть рядок плану для видалення."));
        return;
    }
    const QString name = planLine(*item);
    if (Messages::question(this, Lang::tr("Підтвердження"), Lang::tr("Видалити з плану: ") + name + "?" + kNewLine + Lang::tr("Пари, що вже є в розкладі, лишаться.")) != QMessageBox::Yes) return;

    QString error;
    const UndoStep step(Lang::tr("видалення з плану: ") + name);
    if (!DatabaseManager::instance().deletePlanItem(item->id, error)) Messages::critical(this, Lang::tr("Помилка"), error);
    reload();
}

void PlanDialog::onTakeClicked() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto items = Curriculum::fromSchedule(db.getPlanItems(), db.getAllScheduleRecords());
    if (!db.readError().isEmpty()) {
        Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    if (items.isEmpty()) {
        Messages::information(this, Lang::tr("Навчальний план"), Lang::tr("Усі пари розкладу вже є в плані."));
        return;
    }
    if (Messages::question(this, Lang::tr("Навчальний план"), Lang::tr("Додати до плану пари, які вже є в розкладі? Нових рядків: %1.").arg(items.size())) != QMessageBox::Yes) return;

    QString error;
    const UndoStep step(Lang::tr("план із розкладу"));
    bool ok = db.beginTransaction();
    if (!ok) error = Lang::tr("не вдалося почати запис у базу даних.");
    for (const auto &item : items) ok = ok && db.savePlanItem(item, error);
    if (!ok || !db.commitTransaction()) {
        db.rollbackTransaction();
        Messages::critical(this, Lang::tr("Помилка"), Lang::tr("План не змінено: ") + error);
    }
    reload();
}

void PlanDialog::onImportClicked() {
    const QString path = FileDialogs::openFile(this, Lang::tr("Імпорт навчального плану"), Lang::tr("Таблиці (*.xlsx *.csv *.txt);;Excel (*.xlsx);;CSV (*.csv *.txt)"));
    if (path.isEmpty()) return;

    QString error;
    const auto rows = Curriculum::parse(TableFile::read(path, error));
    if (rows.isEmpty()) {
        Messages::warning(this, Lang::tr("Імпорт"), !error.isEmpty() ? error : Lang::tr("У файлі немає рядків плану. Потрібні стовпці: ") + Curriculum::header().join(", ") + ".");
        return;
    }

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const QStringList missing = Curriculum::missingNames(rows);
    if (!db.readError().isEmpty()) {
        Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    const auto listed = [](const QStringList &lines) {
        return lines.mid(0, 10).join(kNewLine) + (lines.size() > 10 ? kNewLine + Lang::tr("... та ще %1").arg(lines.size() - 10) : QString());
    };
    if (!missing.isEmpty()
        && Messages::choose(this, Lang::tr("Імпорт"), Lang::tr("Цього немає в довідниках, тому буде створено (%1):").arg(missing.size()) + kNewLine + listed(missing),
                            {Lang::tr("Створити й імпортувати")}) != 0) {
        return;
    }

    const UndoStep step(Lang::tr("імпорт навчального плану"));
    const auto report = Curriculum::import(rows);
    if (!report.failure.isEmpty()) {
        Messages::critical(this, Lang::tr("Імпорт"), Lang::tr("План не змінено. ") + report.failure);
        return;
    }
    QString text = Lang::tr("Імпортовано рядків: %1 з %2.").arg(report.saved).arg(rows.size());
    if (!report.errors.isEmpty()) text += QString(kNewLine) + kNewLine + Lang::tr("Пропущено:") + kNewLine + listed(report.errors);
    Messages::information(this, Lang::tr("Імпорт"), text);
    reload();
}

void PlanDialog::onExportClicked() {
    QString selectedFilter;
    QString path = FileDialogs::saveFile(this, Lang::tr("Експорт навчального плану"), Lang::tr("Навчальний план.xlsx"), "Excel (*.xlsx);;CSV (*.csv)", &selectedFilter);
    if (path.isEmpty()) return;
    if (!TableFile::hasKnownSuffix(path)) path += selectedFilter.contains("csv") ? ".csv" : ".xlsx";

    QString error;
    if (TableFile::write(path, Curriculum::toRows(m_plan), error)) Messages::information(this, Lang::tr("Експорт"), Lang::tr("План успішно збережено."));
    else Messages::critical(this, Lang::tr("Помилка"), Lang::tr("Не вдалося зберегти файл: ") + error);
}

void PlanDialog::onGenerateClicked() {
    GenerateDialog dlg(this);
    dlg.exec();
    reload();
}
