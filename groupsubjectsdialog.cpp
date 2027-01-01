#include "groupsubjectsdialog.h"
#include "language.h"
#include "curriculum.h"
#include "messages.h"
#include "theme.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

GroupSubjectsDialog::GroupSubjectsDialog(int groupId, QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Предмети груп"));
    resize(600, 560);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto groups = db.getGroups();
    m_subjects = db.getSubjects();
    m_saved = db.getGroupSubjects();
    m_marked = m_saved;
    for (const auto &item : db.getPlanItems()) {
        for (int id : item.groupIds) m_planned[id][item.subjectId] += Curriculum::neededPerFourWeeks(item);
    }
    const auto records = db.getAllScheduleRecords();
    const int cycle = Curriculum::weekCycle(records);
    for (const auto &r : records) m_placed[r.groupId][r.subjectId] += Curriculum::lessonsPerFourWeeks(r.weekType, cycle);

    auto *hint = new QLabel(Lang::tr("Позначте предмети, які має вивчати група. Коли ви додаєте їй пару, вони стоять у списку першими, "
                            "а навчальний план показує, яких із них у ньому ще немає."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    m_groupCombo = new NameCombo(this);
    for (const auto &g : groups) m_groupCombo->addItem(g.name, g.id);
    m_groupCombo->setCurrentIndex(qMax(0, m_groupCombo->findData(groupId)));
    auto *groupLayout = new QHBoxLayout();
    groupLayout->addWidget(new QLabel(Lang::tr("Група:"), this));
    groupLayout->addWidget(m_groupCombo);
    groupLayout->addStretch(1);

    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels({Lang::tr("Предмет"), Lang::tr("Пар на тиждень у плані"), Lang::tr("У розкладі")});
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    m_saveBtn->setDefault(true);
    m_saveBtn->setEnabled(!groups.isEmpty() && !m_subjects.isEmpty());
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_summaryLabel, 1);
    bottomLayout->addWidget(m_saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(hint);
    mainLayout->addLayout(groupLayout);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addLayout(bottomLayout);

    // Позначку перемикає клік по всьому рядку. Квадратик Qt перемикає сам, і тоді itemChanged приходить раніше за itemClicked.
    connect(m_table, &QTableWidget::itemPressed, this, [this] { m_rowPressed = true; });
    connect(m_table, &QTableWidget::itemClicked, this, [this](const QTableWidgetItem *clicked) {
        auto *item = m_table->item(clicked->row(), 0);
        if (m_rowPressed && (item->flags() & Qt::ItemIsUserCheckable)) item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](const QTableWidgetItem *item) {
        m_rowPressed = false;
        const int subject = item->data(Qt::UserRole).toInt();
        if (item->checkState() == Qt::Checked) m_marked[currentGroup()].insert(subject);
        else m_marked[currentGroup()].remove(subject);
        updateSummary();
    });
    connect(m_groupCombo, &QComboBox::currentIndexChanged, this, &GroupSubjectsDialog::showGroup);
    connect(m_saveBtn, &QPushButton::clicked, this, &GroupSubjectsDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    showGroup();
}

bool GroupSubjectsDialog::showFor(int groupId, QWidget *parent) {
    GroupSubjectsDialog dlg(groupId, parent);
    const QString error = DatabaseManager::instance().readError();
    if (error.isEmpty()) return dlg.exec() == QDialog::Accepted;
    Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(error));
    return false;
}

// Предмети групи стоять першими, щоб у довгому списку їх було видно без прокрутки.
void GroupSubjectsDialog::showGroup() {
    const QSignalBlocker blocker(m_table);
    const auto planned = m_planned.value(currentGroup());
    const auto placed = m_placed.value(currentGroup());
    const auto marked = m_marked.value(currentGroup());
    auto subjects = m_subjects;
    std::stable_partition(subjects.begin(), subjects.end(), [&](const SubjectItem &s) { return marked.contains(s.id) || planned.contains(s.id); });

    m_table->setRowCount(0);
    if (m_groupCombo->count() > 0) m_table->setRowCount(static_cast<int>(subjects.size()));
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const SubjectItem &s = subjects[row];
        const bool inPlan = planned.contains(s.id);
        const auto pairs = [](int perFourWeeks) { return perFourWeeks > 0 ? Curriculum::pairsText(perFourWeeks / 4.0) : QString(); };
        const QStringList cells = {s.name, pairs(planned.value(s.id)), pairs(placed.value(s.id))};
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (c > 0) item->setTextAlignment(Qt::AlignCenter);
            if (inPlan) item->setToolTip(Lang::tr("Предмет є в навчальному плані групи. Щоб прибрати його, видаліть рядок плану."));
            m_table->setItem(row, c, item);
        }
        auto *item = m_table->item(row, 0);
        item->setData(Qt::UserRole, s.id);
        item->setIcon(ThemeManager::colorDot(QColor(s.colorHex)));
        item->setCheckState(inPlan || marked.contains(s.id) ? Qt::Checked : Qt::Unchecked);
        item->setFlags(inPlan ? Qt::ItemFlags(Qt::ItemIsSelectable) : Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    }
    updateSummary();
}

void GroupSubjectsDialog::updateSummary() {
    if (!m_saveBtn->isEnabled()) {
        m_summaryLabel->setText(Lang::tr("Спершу додайте групи та предмети в меню «Керування даними»."));
        return;
    }
    const auto planned = m_planned.value(currentGroup());
    const auto marked = m_marked.value(currentGroup());
    const int missing = static_cast<int>(std::count_if(marked.cbegin(), marked.cend(), [&planned](int id) { return !planned.contains(id); }));
    const int total = static_cast<int>(planned.size()) + missing;
    m_summaryLabel->setText(total == 0 ? Lang::tr("Предмети групи не вказано")
                                       : Lang::tr("Предметів групи: %1. Ще немає в плані: %2").arg(total).arg(missing));
}

void GroupSubjectsDialog::onSaveClicked() {
    GroupSubjects changed;
    for (auto it = m_marked.cbegin(); it != m_marked.cend(); ++it) {
        if (it.value() != m_saved.value(it.key())) changed.insert(it.key(), it.value());
    }
    if (changed.isEmpty()) {
        reject();
        return;
    }
    QString error;
    const UndoStep step(Lang::tr("зміна предметів груп"));
    if (DatabaseManager::instance().saveGroupSubjects(changed, error)) accept();
    else Messages::critical(this, Lang::tr("Помилка"), error);
}
