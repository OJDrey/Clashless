#include "substitutionsdialog.h"
#include "language.h"
#include "lineicon.h"
#include "messages.h"
#include "schedulefilter.h"
#include "substitutionreportdialog.h"
#include "theme.h"
#include <QCalendarWidget>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const QString kDateFormat = "dd.MM.yyyy";

bool sameLesson(const Substitution &a, const Substitution &b) {
    return a.date == b.date && a.pairNumber == b.pairNumber && a.teacherId == b.teacherId;
}

QTableWidget *makeTable(const QStringList &headers, const QList<int> &wideColumns, QWidget *parent) {
    auto *table = new QTableWidget(0, static_cast<int>(headers.size()), parent);
    table->setHorizontalHeaderLabels(headers);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    for (int column : wideColumns) table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    return table;
}

void setText(QTableWidget *table, int row, int column, const QString &text) {
    auto *item = new QTableWidgetItem(text);
    item->setToolTip("<p style='white-space:pre-wrap'>" + text.toHtmlEscaped() + "</p>");
    table->setItem(row, column, item);
}
}

SubstitutionEditor::SubstitutionEditor(const QDate &date, int teacherId, QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Заміна викладача"));
    resize(940, 420);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_calendar = StudyCalendar::load();
    m_saved = m_calendar.substitutions();
    m_teachers = db.getTeachers();
    m_bells = db.getBellSchedule();
    for (const auto &r : db.getAllScheduleRecords()) m_subjectTeachers[r.subjectId].insert(r.teacherId);
    for (const auto &item : db.getPlanItems()) m_subjectTeachers[item.subjectId].insert(item.teacherId);
    for (const auto &teacher : m_teachers) m_wishes.insert(teacher.id, db.getTeacherWishes(teacher.id));

    m_dateEdit = new QDateEdit(qMax(date, m_calendar.semesterStart()), this);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->calendarWidget()->setMinimumSize(300, 240);
    m_dateEdit->setDisplayFormat(kDateFormat);
    m_dayLabel = new QLabel(this);
    ThemeManager::setRole(m_dayLabel, "secondary");

    m_teacherCombo = new NameCombo(this);
    for (const auto &teacher : m_teachers) m_teacherCombo->addItem(teacher.name, teacher.id);
    if (teacherId <= 0) {
        const auto lessons = m_calendar.lessonsOn(m_dateEdit->date());
        for (const auto &teacher : m_teachers) {
            const bool works = std::any_of(lessons.cbegin(), lessons.cend(), [&teacher](const DatedLesson &l) { return l.record.teacherId == teacher.id; });
            if (!works) continue;
            teacherId = teacher.id;
            break;
        }
    }
    m_teacherCombo->setCurrentIndex(qMax(0, m_teacherCombo->findData(teacherId)));

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel(Lang::tr("Дата:"), this));
    topLayout->addWidget(m_dateEdit);
    topLayout->addWidget(m_dayLabel);
    topLayout->addStretch(1);
    topLayout->addWidget(new QLabel(Lang::tr("Викладач за розкладом:"), this));
    topLayout->addWidget(m_teacherCombo);

    m_table = makeTable({Lang::tr("Пара"), Lang::tr("Предмет"), Lang::tr("Групи"), Lang::tr("Аудиторія"), Lang::tr("Хто веде цього дня")}, {1, 2, 4}, this);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);

    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_infoLabel, 1);
    bottomLayout->addWidget(m_saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_table);
    mainLayout->addLayout(bottomLayout);

    connect(m_dateEdit, &QDateEdit::dateChanged, this, &SubstitutionEditor::showLessons);
    connect(m_teacherCombo, &QComboBox::currentIndexChanged, this, &SubstitutionEditor::showLessons);
    connect(m_saveBtn, &QPushButton::clicked, this, &SubstitutionEditor::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    showLessons();
}

bool SubstitutionEditor::showFor(const QDate &date, int teacherId, QWidget *parent) {
    SubstitutionEditor dlg(date, teacherId, parent);
    const QString error = DatabaseManager::instance().readError();
    if (!error.isEmpty()) {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(error));
        return false;
    }
    return dlg.exec() == QDialog::Accepted;
}

// Спершу вільні, хто вже веде цей предмет, далі решта вільних, а потім ті, хто за побажаннями не може. Зайнятих видно разом із причиною, але вибрати їх не можна.
NameCombo *SubstitutionEditor::substituteCombo(const DatedLesson &lesson, QWidget *parent) {
    const QDate date = m_dateEdit->date();
    struct Option {
        int rank = 0;
        int id = 0;
        QString text;
    };
    QList<Option> options;
    for (const auto &teacher : m_teachers) {
        if (teacher.id == lesson.record.teacherId) continue;
        const QString busy = teacher.id == lesson.substituteId ? QString() : m_calendar.busyReason(teacher.id, lesson);
        QStringList notes;
        const bool teaches = m_subjectTeachers.value(lesson.record.subjectId).contains(teacher.id);
        if (!busy.isEmpty()) notes << busy;
        else if (teaches) notes << Lang::tr("веде цей предмет");
        const WishLevel wish = busy.isEmpty() ? m_wishes.value(teacher.id).at(date.dayOfWeek(), lesson.record.pairNumber) : WishLevel::None;
        if (wish != WishLevel::None) notes << (wish == WishLevel::Busy ? Lang::tr("за побажаннями не може в цей час") : Lang::tr("просить не ставити пар у цей час"));
        options.append({!busy.isEmpty() ? 3 : wish == WishLevel::Busy ? 2 : teaches ? 0 : 1, teacher.id,
                        teacher.name + (notes.isEmpty() ? QString() : " (" + notes.join("; ") + ")")});
    }
    std::stable_sort(options.begin(), options.end(), [](const Option &a, const Option &b) { return a.rank < b.rank; });

    auto *combo = new NameCombo(parent);
    combo->addItem(Lang::tr("Без заміни"), 0);
    auto *model = qobject_cast<QStandardItemModel *>(combo->model());
    for (const auto &option : options) {
        combo->addItem(option.text, option.id);
        if (option.rank == 3 && model) model->item(combo->count() - 1)->setEnabled(false);
    }
    combo->setCurrentIndex(qMax(0, combo->findData(lesson.substituteId)));
    connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, lesson] {
        const int id = combo->currentData().toInt();
        const auto teacher = std::find_if(m_teachers.cbegin(), m_teachers.cend(), [id](const TeacherItem &t) { return t.id == id; });
        choose(lesson, id, teacher == m_teachers.cend() ? QString() : teacher->name);
    });
    return combo;
}

void SubstitutionEditor::showLessons() {
    const QDate date = m_dateEdit->date();
    m_dayLabel->setText(dateDayName(date) + ", " + weekTypeName(m_calendar.week(date)));

    const auto lessons = m_calendar.lessonsOn(date);
    QList<DatedLesson> own;
    for (const auto &lesson : lessons) {
        if (lesson.record.teacherId != teacherId()) continue;
        // У зіпсованому розкладі викладач може мати дві пари водночас: заміна тоді спільна.
        if (!own.isEmpty() && own.last().record.pairNumber == lesson.record.pairNumber) continue;
        own << lesson;
    }

    m_table->setRowCount(0);
    m_table->setRowCount(static_cast<int>(own.size()));
    for (int row = 0; row < own.size(); ++row) {
        const auto &r = own[row].record;
        const auto bell = std::find_if(m_bells.cbegin(), m_bells.cend(), [&r](const BellItem &b) { return b.pairNumber == r.pairNumber; });
        setText(m_table, row, 0, QString::number(r.pairNumber) + (bell == m_bells.cend() ? QString() : QString(" (%1 - %2)").arg(bell->startTime, bell->endTime)));
        setText(m_table, row, 1, typedSubject(r) + (own[row].isMoved() ? Lang::tr(" (перенесено з %1, %2 пара)").arg(own[row].plannedDate().toString("dd.MM")).arg(own[row].plannedPair()) : QString()));
        setText(m_table, row, 2, lessonGroupsLabel(r));
        setText(m_table, row, 3, r.roomNumber);
        // Поле в клітинці має відступи: без них воно закриває її межі.
        auto *cell = new QWidget(m_table);
        auto *cellLayout = new QHBoxLayout(cell);
        cellLayout->setContentsMargins(4, 2, 4, 2);
        cellLayout->addWidget(substituteCombo(own[row], cell));
        m_table->setCellWidget(row, 4, cell);
        m_table->setRowHeight(row, qMax(m_table->rowHeight(row), cell->sizeHint().height()));
    }
    updateState();
}

void SubstitutionEditor::choose(const DatedLesson &lesson, int substituteId, const QString &name) {
    const Substitution changed{lesson.plannedDate(), lesson.plannedPair(), teacherId(), substituteId, m_teacherCombo->currentText(), name};
    auto list = m_calendar.substitutions();
    list.removeIf([&changed](const Substitution &s) { return sameLesson(s, changed); });
    if (substituteId > 0) list << changed;
    m_calendar.setSubstitutions(list);
    updateState();
}

SubstitutionEditor::Changes SubstitutionEditor::changes() const {
    Changes result;
    const auto &list = m_calendar.substitutions();
    for (const auto &s : list) {
        const bool known = std::any_of(m_saved.cbegin(), m_saved.cend(), [&s](const Substitution &old) {
            return sameLesson(old, s) && old.substituteId == s.substituteId;
        });
        if (!known) result.saved << s;
    }
    for (const auto &old : m_saved) {
        const bool kept = std::any_of(list.cbegin(), list.cend(), [&old](const Substitution &s) { return sameLesson(old, s); });
        if (!kept) result.removed << old;
    }
    return result;
}

void SubstitutionEditor::updateState() {
    const auto count = changes().size();
    m_saveBtn->setEnabled(count > 0);

    QStringList info;
    if (m_table->rowCount() == 0) {
        const QDate date = m_dateEdit->date();
        info << (m_calendar.lessonsOn(date).isEmpty() ? m_calendar.emptyReason(date) : Lang::tr("Цього дня у викладача пар немає."));
        const QDate next = m_calendar.nextLessonDate(teacherId(), date.addDays(1));
        info << (next.isValid() ? Lang::tr("Найближчий день із парами: %1 (%2).").arg(next.toString(kDateFormat), Lang::dayInSentence(dateDayName(next)))
                                : Lang::tr("Далі в розкладі пар теж немає."));
    } else {
        info << Lang::tr("Заміна діє лише цього дня, постійний розклад не змінюється.");
    }
    if (count > 0) info << Lang::tr("Незбережених змін: %1.").arg(count);
    m_infoLabel->setText(info.join(" "));
}

void SubstitutionEditor::onSaveClicked() {
    const Changes list = changes();
    const Substitution &first = list.saved.isEmpty() ? list.removed.first() : list.saved.first();
    const QString name = list.size() > 1 ? Lang::tr("заміни викладачів: %1").arg(list.size())
                                         : Lang::tr("%1: %2, %3, %4 пара").arg(list.saved.isEmpty() ? Lang::tr("видалення заміни") : Lang::tr("заміна викладача"), first.teacherName,
                                                                             first.date.toString(kDateFormat), QString::number(first.pairNumber));
    QString error;
    const UndoStep step(name);
    if (DatabaseManager::instance().changeSubstitutions(list.saved, list.removed, error)) accept();
    else Messages::critical(this, Lang::tr("Заміни не збережено"), error);
}

SubstitutionsDialog::SubstitutionsDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Заміни викладачів"));
    resize(1060, 520);

    auto *addBtn = new QPushButton(LineIcon::get("plus"), Lang::tr("Додати"), this);
    m_editBtn = new QPushButton(LineIcon::get("pencil"), Lang::tr("Редагувати"), this);
    m_deleteBtn = new QPushButton(LineIcon::get("trash"), Lang::tr("Видалити"), this);
    m_printBtn = new QPushButton(LineIcon::get("printer"), Lang::tr("Друк і збереження..."), this);
    m_pastCheck = new QCheckBox(Lang::tr("Показати минулі"), this);
    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(addBtn);
    topLayout->addWidget(m_editBtn);
    topLayout->addWidget(m_deleteBtn);
    topLayout->addWidget(m_printBtn);
    topLayout->addStretch(1);
    topLayout->addWidget(m_pastCheck);

    m_table = makeTable({Lang::tr("Дата"), Lang::tr("Пара"), Lang::tr("Викладач за розкладом"), Lang::tr("Замінює"), Lang::tr("Предмет"), Lang::tr("Групи"), Lang::tr("Аудиторія")}, {2, 3, 4, 5}, this);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(true);

    auto *closeBtn = new QPushButton(Lang::tr("Закрити"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_summaryLabel, 1);
    bottomLayout->addWidget(closeBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_table);
    mainLayout->addLayout(bottomLayout);

    connect(addBtn, &QPushButton::clicked, this, &SubstitutionsDialog::onAddClicked);
    connect(m_editBtn, &QPushButton::clicked, this, &SubstitutionsDialog::onEditClicked);
    connect(m_deleteBtn, &QPushButton::clicked, this, &SubstitutionsDialog::onDeleteClicked);
    connect(m_printBtn, &QPushButton::clicked, this, &SubstitutionsDialog::onPrintClicked);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &SubstitutionsDialog::onEditClicked);
    connect(m_pastCheck, &QCheckBox::toggled, this, &SubstitutionsDialog::showSubstitutions);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    reload();
}

void SubstitutionsDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto calendar = StudyCalendar::load();
    if (!db.readError().isEmpty()) {
        // Поки вікно ще не показано, про збій повідомляє той, хто його відкриває.
        if (isVisible()) Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    m_calendar = calendar;
    showSubstitutions();
}

void SubstitutionsDialog::showSubstitutions() {
    const QDate today = QDate::currentDate();
    m_shown = m_calendar.substitutions();
    const auto past = std::count_if(m_shown.cbegin(), m_shown.cend(), [&today](const Substitution &s) { return s.date < today; });
    if (!m_pastCheck->isChecked()) m_shown.removeIf([&today](const Substitution &s) { return s.date < today; });

    const int current = m_table->currentRow();
    int problems = 0;
    m_table->setRowCount(0);
    m_table->clearSpans();
    m_table->setRowCount(static_cast<int>(m_shown.size()));
    for (int row = 0; row < m_shown.size(); ++row) {
        const auto &s = m_shown[row];
        const auto lessons = m_calendar.lessonsOf(s);
        const QString problem = m_calendar.problem(s);
        setText(m_table, row, 0, QString("%1, %2").arg(s.date.toString(kDateFormat), Lang::dayInSentence(dateDayName(s.date))));
        setText(m_table, row, 1, QString::number(s.pairNumber));
        setText(m_table, row, 2, s.teacherName);
        setText(m_table, row, 3, s.substituteName);
        setText(m_table, row, 4, lessons.isEmpty() ? problem : typedSubject(lessons.first().record));
        setText(m_table, row, 5, lessons.isEmpty() ? QString() : lessonGroupsLabel(lessons.first().record));
        setText(m_table, row, 6, lessons.isEmpty() ? QString() : lessons.first().record.roomNumber);
        if (problem.isEmpty()) continue;
        ++problems;
        if (lessons.isEmpty()) m_table->setSpan(row, 4, 1, 3);
        auto *item = m_table->item(row, lessons.isEmpty() ? 4 : 3);
        item->setIcon(LineIcon::get("warning"));
        item->setToolTip("<p style='white-space:pre-wrap'>" + problem.toHtmlEscaped() + "</p>");
    }
    if (current >= 0 && m_table->rowCount() > 0) m_table->selectRow(qMin(current, m_table->rowCount() - 1));
    m_editBtn->setEnabled(!m_shown.isEmpty());
    m_deleteBtn->setEnabled(!m_shown.isEmpty());
    m_printBtn->setEnabled(!m_calendar.substitutions().isEmpty());

    QStringList summary;
    if (m_shown.isEmpty()) summary << Lang::tr("Замін немає. Натисніть «Додати» або виберіть «Заміна викладача...» у меню правої кнопки на парі в розкладі.");
    if (problems > 0) summary << Lang::tr("Замін, що розійшлися з розкладом: %1. Їх позначено знаком, причина є в підказці.").arg(problems);
    if (past > 0 && !m_pastCheck->isChecked()) summary << Lang::tr("Минулих замін сховано: %1.").arg(past);
    ThemeManager::setRole(m_summaryLabel, problems > 0 ? "error" : "secondary");
    m_summaryLabel->setText(summary.join(" "));
}

QList<Substitution> SubstitutionsDialog::selected() const {
    QList<Substitution> list;
    for (const QModelIndex &index : m_table->selectionModel()->selectedRows()) list << m_shown[index.row()];
    return list;
}

void SubstitutionsDialog::onAddClicked() {
    if (SubstitutionEditor::showFor(QDate::currentDate(), 0, this)) reload();
}

void SubstitutionsDialog::onEditClicked() {
    const int row = m_table->currentRow();
    if (row < 0 || selected().isEmpty()) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть заміну для редагування."));
        return;
    }
    // Перенесену пару видно в той день, коли вона відбудеться.
    const auto lessons = m_calendar.lessonsOf(m_shown[row]);
    if (SubstitutionEditor::showFor(lessons.isEmpty() ? m_shown[row].date : lessons.first().date, m_shown[row].teacherId, this)) reload();
}

void SubstitutionsDialog::onPrintClicked() {
    SubstitutionReportDialog(m_calendar, m_shown, this).exec();
}

void SubstitutionsDialog::onDeleteClicked() {
    const auto list = selected();
    if (list.isEmpty()) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть заміну для видалення."));
        return;
    }
    const auto &first = list.first();
    const QString question = list.size() > 1 ? Lang::tr("Видалити вибрані заміни (%1)? Ці пари знову вестимуть викладачі за розкладом.").arg(list.size())
                                             : Lang::tr("Видалити заміну? %1 на %2 парі знову буде %3.")
                                                   .arg(first.date.toString(kDateFormat), QString::number(first.pairNumber), first.teacherName);
    if (Messages::question(this, Lang::tr("Підтвердження"), question) != QMessageBox::Yes) return;

    QString error;
    const UndoStep step(list.size() > 1 ? Lang::tr("видалення замін: %1").arg(list.size())
                                        : Lang::tr("видалення заміни: %1, %2").arg(first.teacherName, first.date.toString(kDateFormat)));
    if (DatabaseManager::instance().changeSubstitutions({}, list, error)) reload();
    else Messages::critical(this, Lang::tr("Помилка"), error);
}
