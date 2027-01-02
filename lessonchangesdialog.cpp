#include "lessonchangesdialog.h"
#include "language.h"
#include "lineicon.h"
#include "messages.h"
#include "scheduleanalysis.h"
#include "schedulefilter.h"
#include "substitutionreportdialog.h"
#include "theme.h"
#include <QCalendarWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const QString kDateFormat = "dd.MM.yyyy";

QDateEdit *makeDateEdit(const QDate &date, QWidget *parent) {
    auto *edit = new QDateEdit(date, parent);
    edit->setCalendarPopup(true);
    edit->calendarWidget()->setMinimumSize(300, 240);
    edit->setDisplayFormat(kDateFormat);
    return edit;
}

void disableLast(QComboBox *combo) {
    if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) model->item(combo->count() - 1)->setEnabled(false);
}

void setText(QTableWidget *table, int row, int column, const QString &text) {
    auto *item = new QTableWidgetItem(text);
    item->setToolTip("<p style='white-space:pre-wrap'>" + text.toHtmlEscaped() + "</p>");
    table->setItem(row, column, item);
}

QString changeName(const LessonChange &change) {
    return change.isCancelled() ? Lang::tr("скасування пари") : change.isMoved() ? Lang::tr("перенесення пари") : Lang::tr("зміна аудиторії");
}

QString plannedTime(const LessonChange &change) {
    return Lang::tr("%1, %2 пара").arg(change.date.toString(kDateFormat)).arg(change.pairNumber);
}

QList<LessonChange> without(QList<LessonChange> list, const QList<LessonChange> &removed) {
    list.removeIf([&removed](const LessonChange &c) {
        return std::any_of(removed.cbegin(), removed.cend(), [&c](const LessonChange &r) { return r.isSameLesson(c); });
    });
    return list;
}
}

LessonChangeEditor::LessonChangeEditor(const QDate &date, int teacherId, int pair, QWidget *parent) : QDialog(parent), m_preferredPair(pair) {
    setWindowTitle(Lang::tr("Зміна пари на один день"));
    setMinimumWidth(620);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_calendar = StudyCalendar::load();
    m_teachers = db.getTeachers();
    m_rooms = db.getClassrooms();
    m_bells = db.getBellSchedule();
    for (const auto &teacher : m_teachers) m_wishes.insert(teacher.id, db.getTeacherWishes(teacher.id));

    m_dateEdit = makeDateEdit(qMax(date, m_calendar.semesterStart()), this);
    m_dayLabel = new QLabel(this);
    ThemeManager::setRole(m_dayLabel, "secondary");
    m_teacherCombo = new NameCombo(this);
    for (const auto &teacher : m_teachers) m_teacherCombo->addItem(teacher.name, teacher.id);
    if (teacherId <= 0) {
        const auto lessons = m_calendar.scheduledOn(m_dateEdit->date());
        const auto works = std::find_if(m_teachers.cbegin(), m_teachers.cend(), [&lessons](const TeacherItem &t) {
            return std::any_of(lessons.cbegin(), lessons.cend(), [&t](const DatedLesson &l) { return l.record.teacherId == t.id; });
        });
        if (works != m_teachers.cend()) teacherId = works->id;
    }
    m_teacherCombo->setCurrentIndex(qMax(0, m_teacherCombo->findData(teacherId)));
    m_lessonCombo = new NameCombo(this);

    auto *dateLayout = new QHBoxLayout();
    dateLayout->addWidget(m_dateEdit);
    dateLayout->addWidget(m_dayLabel, 1);
    auto *form = new QFormLayout();
    form->addRow(Lang::tr("Дата за розкладом:"), dateLayout);
    form->addRow(Lang::tr("Викладач:"), m_teacherCombo);
    form->addRow(Lang::tr("Пара:", "заняття"), m_lessonCombo);

    m_keepRadio = new QRadioButton(Lang::tr("Відбудеться за розкладом"), this);
    m_cancelRadio = new QRadioButton(Lang::tr("Скасувати пару цього дня"), this);
    m_moveRadio = new QRadioButton(Lang::tr("Перенести або змінити аудиторію"), this);
    m_movePanel = new QWidget(this);
    m_newDateEdit = makeDateEdit(m_dateEdit->date(), this);
    m_newDayLabel = new QLabel(this);
    ThemeManager::setRole(m_newDayLabel, "secondary");
    m_pairCombo = new NameCombo(this);
    m_roomCombo = new NameCombo(this);
    auto *newDateLayout = new QHBoxLayout();
    newDateLayout->setSpacing(12);
    newDateLayout->addWidget(m_newDateEdit);
    newDateLayout->addWidget(m_newDayLabel, 1);
    auto *moveForm = new QFormLayout(m_movePanel);
    moveForm->setContentsMargins(24, 0, 0, 0);
    moveForm->addRow(Lang::tr("Нова дата:"), newDateLayout);
    moveForm->addRow(Lang::tr("Пара:"), m_pairCombo);
    moveForm->addRow(Lang::tr("Аудиторія:"), m_roomCombo);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_infoLabel->setMinimumHeight(3 * fontMetrics().lineSpacing());  // вікно не змінює висоти разом із текстом

    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(m_saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addSpacing(8);
    layout->addWidget(m_keepRadio);
    layout->addWidget(m_cancelRadio);
    layout->addWidget(m_moveRadio);
    layout->addWidget(m_movePanel);
    layout->addSpacing(8);
    layout->addWidget(m_infoLabel, 1);
    layout->addLayout(bottomLayout);

    connect(m_dateEdit, &QDateEdit::dateChanged, this, &LessonChangeEditor::showLessons);
    connect(m_teacherCombo, &QComboBox::currentIndexChanged, this, &LessonChangeEditor::showLessons);
    connect(m_lessonCombo, &QComboBox::currentIndexChanged, this, &LessonChangeEditor::showChange);
    for (auto *radio : {m_keepRadio, m_cancelRadio, m_moveRadio}) {
        connect(radio, &QRadioButton::toggled, this, [this](bool on) {
            if (on) updateState();
        });
    }
    connect(m_newDateEdit, &QDateEdit::dateChanged, this, &LessonChangeEditor::fillPairs);
    connect(m_pairCombo, &QComboBox::currentIndexChanged, this, &LessonChangeEditor::fillRooms);
    connect(m_roomCombo, &QComboBox::currentIndexChanged, this, &LessonChangeEditor::updateState);
    connect(m_saveBtn, &QPushButton::clicked, this, &LessonChangeEditor::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    showLessons();
}

bool LessonChangeEditor::showFor(const QDate &date, int teacherId, int pair, QWidget *parent) {
    LessonChangeEditor dlg(date, teacherId, pair, parent);
    const QString error = DatabaseManager::instance().readError();
    if (!error.isEmpty()) {
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(error));
        return false;
    }
    return dlg.exec() == QDialog::Accepted;
}

const DatedLesson *LessonChangeEditor::lesson() const {
    const int index = m_lessonCombo->currentIndex();
    return index >= 0 && index < m_lessons.size() ? &m_lessons[index] : nullptr;
}

LessonChange LessonChangeEditor::saved() const {
    const auto *current = lesson();
    if (!current) return {};
    for (const auto &c : m_calendar.changes()) {
        if (c.date == current->date && c.pairNumber == current->record.pairNumber && c.teacherId == current->record.teacherId) return c;
    }
    return {};
}

LessonChange LessonChangeEditor::chosen() const {
    const auto *current = lesson();
    if (!current || m_keepRadio->isChecked()) return {};
    LessonChange change;
    change.date = current->date;
    change.pairNumber = current->record.pairNumber;
    change.teacherId = current->record.teacherId;
    change.teacherName = current->record.teacherName;
    if (m_cancelRadio->isChecked()) return change;

    change.newDate = m_newDateEdit->date();
    change.newPair = m_pairCombo->currentData().toInt();
    const int roomId = m_roomCombo->currentData().toInt();
    const auto room = std::find_if(m_rooms.cbegin(), m_rooms.cend(), [roomId](const ClassroomItem &r) { return r.id == roomId; });
    if (room != m_rooms.cend() && roomId != current->record.classroomId) {
        change.classroomId = roomId;
        change.roomNumber = room->roomNumber;
        change.roomCapacity = room->capacity;
    }
    // Той самий час і та сама аудиторія - це вже не зміна.
    return change.isMoved() || change.classroomId > 0 ? change : LessonChange();
}

StudyCalendar LessonChangeEditor::calendarWith(const LessonChange &change) const {
    StudyCalendar calendar = m_calendar;
    calendar.setChanges(without(m_calendar.changes(), {change}) + QList<LessonChange>{change});
    return calendar;
}

void LessonChangeEditor::showLessons() {
    const QDate date = m_dateEdit->date();
    m_dayLabel->setText(dateDayName(date) + ", " + weekTypeName(m_calendar.week(date)));

    const int pair = m_preferredPair > 0 ? m_preferredPair : m_lessonCombo->currentData().toInt();
    m_preferredPair = 0;
    m_lessons.clear();
    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        for (const auto &item : m_calendar.scheduledOn(date)) {
            const auto &r = item.record;
            // У зіпсованому розкладі викладач може мати дві пари водночас: зміна тоді спільна.
            if (r.teacherId != teacherId() || (!m_lessons.isEmpty() && m_lessons.last().record.pairNumber == r.pairNumber)) continue;
            m_lessons << item;
            m_lessonCombo->addItem(Lang::tr("%1 пара: %2, %3, ауд. %4").arg(QString::number(r.pairNumber), typedSubject(r), lessonGroupsLabel(r), r.roomNumber), r.pairNumber);
        }
        m_lessonCombo->setCurrentIndex(m_lessons.isEmpty() ? -1 : qMax(0, m_lessonCombo->findData(pair)));
        m_lessonCombo->setEnabled(!m_lessons.isEmpty());
    }
    showChange();
}

// Показує зміну, яку пара вже має.
void LessonChangeEditor::showChange() {
    const LessonChange change = saved();
    const auto *current = lesson();
    {
        const QSignalBlocker blockDate(m_newDateEdit), blockKeep(m_keepRadio), blockCancel(m_cancelRadio), blockMove(m_moveRadio);
        (change.isCancelled() ? m_cancelRadio : change.newDate.isValid() ? m_moveRadio : m_keepRadio)->setChecked(true);
        m_newDateEdit->setDate(change.newDate.isValid() ? change.newDate : m_dateEdit->date());
    }
    {
        // Попередній вибір належав іншій парі.
        const QSignalBlocker blockPair(m_pairCombo), blockRoom(m_roomCombo);
        m_pairCombo->clear();
        m_roomCombo->clear();
        if (current) {
            m_pairCombo->addItem(QString(), change.newPair > 0 ? change.newPair : current->record.pairNumber);
            m_roomCombo->addItem(QString(), change.classroomId > 0 ? change.classroomId : current->record.classroomId);
        }
    }
    for (auto *radio : {m_keepRadio, m_cancelRadio, m_moveRadio}) radio->setEnabled(current);
    fillPairs();
}

// Пари нового дня: коли викладач і групи вільні.
void LessonChangeEditor::fillPairs() {
    const QDate date = m_newDateEdit->date();
    m_newDayLabel->setText(dateDayName(date) + ", " + weekTypeName(m_calendar.week(date)));
    const auto *current = lesson();
    {
        const QSignalBlocker blocker(m_pairCombo);
        const int previous = m_pairCombo->currentData().toInt();
        m_pairCombo->clear();
        const bool open = m_calendar.closedReason(date).isEmpty();
        for (const auto &bell : m_bells) {
            if (!current) break;
            LessonChange candidate;
            candidate.date = current->date;
            candidate.pairNumber = current->record.pairNumber;
            candidate.teacherId = current->record.teacherId;
            candidate.newDate = date;
            candidate.newPair = bell.pairNumber;
            const auto calendar = calendarWith(candidate);
            const auto held = calendar.heldLessons(candidate);
            const QString busy = held.isEmpty() ? QString() : calendar.clash(held.first(), false);
            m_pairCombo->addItem(QString("%1 (%2 - %3)").arg(QString::number(bell.pairNumber), bell.startTime, bell.endTime)
                                     + (busy.isEmpty() ? QString() : ": " + busy), bell.pairNumber);
            if (open && !busy.isEmpty()) disableLast(m_pairCombo);
        }
        m_pairCombo->setCurrentIndex(qMax(0, m_pairCombo->findData(previous)));
    }
    fillRooms();
}

void LessonChangeEditor::fillRooms() {
    const auto *current = lesson();
    {
        const QSignalBlocker blocker(m_roomCombo);
        const int previous = m_roomCombo->currentData().toInt();
        m_roomCombo->clear();
        const QDate date = m_newDateEdit->date();
        const int pair = m_pairCombo->currentData().toInt();
        QHash<int, QString> busy;
        if (current) {
            LessonChange candidate;
            candidate.date = current->date;
            candidate.pairNumber = current->record.pairNumber;
            candidate.teacherId = current->record.teacherId;  // без нової дати: саму пару не рахуємо
            for (const auto &other : calendarWith(candidate).lessonsOn(date)) {
                if (other.record.pairNumber == pair) busy.insert(other.record.classroomId, lessonGroupsLabel(other.record));
            }
        }
        // Аудиторія за розкладом перша, далі вільні від найменшої, у якій вистачить місць.
        struct Option {
            int rank = 0;
            ClassroomItem room;
        };
        QList<Option> options;
        for (const auto &room : m_rooms) {
            if (!current) break;
            const bool own = room.id == current->record.classroomId;
            options.append({own ? 0 : busy.contains(room.id) ? 3 : room.capacity < current->students ? 2 : 1, room});
        }
        std::stable_sort(options.begin(), options.end(), [](const Option &a, const Option &b) {
            return a.rank != b.rank ? a.rank < b.rank : a.room.capacity < b.room.capacity;
        });
        for (const auto &option : options) {
            QStringList notes = {Lang::tr("місць: %1").arg(option.room.capacity)};
            if (option.room.type != RoomType::None) notes.prepend(typeName(option.room.type).toLower());
            if (option.rank == 0) notes << Lang::tr("за розкладом");
            if (busy.contains(option.room.id)) notes << Lang::tr("зайнята: ") + busy.value(option.room.id);
            else if (option.room.capacity < current->students) notes << Lang::tr("замала, студентів %1").arg(current->students);
            m_roomCombo->addItem(option.room.roomNumber + " (" + notes.join("; ") + ")", option.room.id);
            if (busy.contains(option.room.id)) disableLast(m_roomCombo);
        }
        m_roomCombo->setCurrentIndex(qMax(0, m_roomCombo->findData(previous)));
    }
    updateState();
}

void LessonChangeEditor::updateState() {
    const auto *current = lesson();
    m_movePanel->setEnabled(current && m_moveRadio->isChecked());

    QStringList info;
    QString error;
    const LessonChange change = chosen(), old = saved();
    if (!current) {
        const QDate date = m_dateEdit->date();
        info << (m_calendar.scheduledOn(date).isEmpty() ? m_calendar.emptyReason(date) : Lang::tr("Цього дня у викладача пар немає."));
        const QDate next = m_calendar.nextLessonDate(teacherId(), date.addDays(1));
        if (next.isValid()) info << Lang::tr("Найближчий день із парами: %1 (%2).").arg(next.toString(kDateFormat), Lang::dayInSentence(dateDayName(next)));
    } else {
        const QString closed = m_calendar.closedReason(current->date);
        if (!closed.isEmpty()) info << closed << Lang::tr("Цю пару можна перенести на інший день.");
        if (change.date.isValid()) {
            const auto calendar = calendarWith(change);
            error = calendar.problem(change);
            const auto held = calendar.heldLessons(change);
            if (error.isEmpty() && !change.isCancelled()) {
                info << Lang::tr("Пару буде ") + (change.isMoved() ? QString() : Lang::tr("проведено ")) + changeText(change, current->plannedRoom) + ".";
                const auto &r = held.first().record;
                if (r.roomCapacity > 0 && held.first().students > r.roomCapacity)
                    info << Lang::tr("Аудиторія %1 замала: місць %2, студентів щонайменше %3.").arg(r.roomNumber).arg(r.roomCapacity).arg(held.first().students);
                const WishLevel wish = m_wishes.value(held.first().teacherId()).at(r.dayOfWeek, r.pairNumber);
                if (change.isMoved() && wish != WishLevel::None)
                    info << QString(wish == WishLevel::Busy ? Lang::tr("%1 за побажаннями не може вести пари в цей час.") : Lang::tr("%1 просить не ставити пари в цей час.")).arg(held.first().teacherName());
            } else if (error.isEmpty()) {
                info << Lang::tr("Пари %1 не буде.").arg(plannedTime(change));
            }
        } else if (old.date.isValid()) {
            info << Lang::tr("Збережену зміну буде прибрано: ") + changeText(old, current->plannedRoom) + ".";
        }
        if (closed.isEmpty() && info.isEmpty()) info << Lang::tr("Зміна діє лише на цю дату, постійний розклад не змінюється.");
    }
    const bool same = change.date.isValid() == old.date.isValid() && (!change.date.isValid() || change.isSameChange(old));
    m_saveBtn->setEnabled(current && !same && error.isEmpty());
    ThemeManager::setRole(m_infoLabel, error.isEmpty() ? "secondary" : "error");
    m_infoLabel->setText(error.isEmpty() ? info.join(" ") : error + ".");
}

void LessonChangeEditor::onSaveClicked() {
    const auto *current = lesson();
    if (!current) return;
    const LessonChange change = chosen(), old = saved();
    const bool removing = !change.date.isValid();
    if (removing) {
        // Поки пари тут не було, її час могла зайняти інша.
        StudyCalendar calendar = m_calendar;
        calendar.setChanges(without(m_calendar.changes(), {old}));
        const auto held = calendar.heldLessons(old);
        const QString clash = held.isEmpty() ? QString() : calendar.clash(held.first());
        if (!clash.isEmpty() && Messages::choose(this, Lang::tr("Накладка"), clash + Lang::tr(". Повернути пару на її місце попри це?"), {Lang::tr("Повернути")}) != 0) return;
    }

    const LessonChange &named = removing ? old : change;
    QString error;
    bool ok = false;
    {
        const UndoStep step((removing ? Lang::tr("повернення пари до розкладу: ") : changeName(change) + ": ") + current->record.subjectName + ", " + plannedTime(named));
        ok = DatabaseManager::instance().saveLessonChanges(removing ? QList<LessonChange>() : QList<LessonChange>{change},
                                                           removing ? QList<LessonChange>{old} : QList<LessonChange>(), error);
    }
    if (ok) accept();
    else Messages::critical(this, Lang::tr("Зміну не збережено"), error);
}

LessonChangesDialog::LessonChangesDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Разові зміни пар"));
    resize(1060, 520);

    auto *addBtn = new QPushButton(LineIcon::get("plus"), Lang::tr("Додати"), this);
    m_editBtn = new QPushButton(LineIcon::get("pencil"), Lang::tr("Редагувати"), this);
    m_deleteBtn = new QPushButton(LineIcon::get("trash"), Lang::tr("Видалити"), this);
    m_printBtn = new QPushButton(LineIcon::get("printer"), Lang::tr("Друк і збереження..."), this);
    m_pastCheck = new QCheckBox(Lang::tr("Показати минулі"), this);
    auto *topLayout = new QHBoxLayout();
    for (auto *button : {addBtn, m_editBtn, m_deleteBtn, m_printBtn}) topLayout->addWidget(button);
    topLayout->addStretch(1);
    topLayout->addWidget(m_pastCheck);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({Lang::tr("За розкладом"), Lang::tr("Пара"), Lang::tr("Викладач"), Lang::tr("Предмет"), Lang::tr("Групи"), Lang::tr("Зміна")});
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    for (int column : {3, 4, 5}) m_table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);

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

    connect(addBtn, &QPushButton::clicked, this, &LessonChangesDialog::onAddClicked);
    connect(m_editBtn, &QPushButton::clicked, this, &LessonChangesDialog::onEditClicked);
    connect(m_deleteBtn, &QPushButton::clicked, this, &LessonChangesDialog::onDeleteClicked);
    connect(m_printBtn, &QPushButton::clicked, this, &LessonChangesDialog::onPrintClicked);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &LessonChangesDialog::onEditClicked);
    connect(m_pastCheck, &QCheckBox::toggled, this, &LessonChangesDialog::showChanges);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    reload();
}

void LessonChangesDialog::reload() {
    auto &db = DatabaseManager::instance();
    db.clearReadError();
    const auto calendar = StudyCalendar::load();
    if (!db.readError().isEmpty()) {
        // Поки вікно ще не показано, про збій повідомляє той, хто його відкриває.
        if (isVisible()) Messages::critical(this, Lang::tr("Помилка"), Messages::readFailure(db.readError()));
        return;
    }
    m_calendar = calendar;
    showChanges();
}

void LessonChangesDialog::showChanges() {
    const QDate today = QDate::currentDate();
    const auto isPast = [&today](const LessonChange &c) { return qMax(c.date, c.newDate.isValid() ? c.newDate : c.date) < today; };
    m_shown = m_calendar.changes();
    const auto past = std::count_if(m_shown.cbegin(), m_shown.cend(), isPast);
    if (!m_pastCheck->isChecked()) m_shown.removeIf(isPast);

    const int current = m_table->currentRow();
    int problems = 0;
    m_table->setRowCount(0);
    m_table->setRowCount(static_cast<int>(m_shown.size()));
    for (int row = 0; row < m_shown.size(); ++row) {
        const auto &c = m_shown[row];
        const auto lessons = m_calendar.scheduledLessons(c);
        const DatedLesson lesson = lessons.isEmpty() ? DatedLesson() : lessons.first();
        setText(m_table, row, 0, QString("%1, %2").arg(c.date.toString(kDateFormat), Lang::dayInSentence(dateDayName(c.date))));
        setText(m_table, row, 1, QString::number(c.pairNumber));
        setText(m_table, row, 2, c.teacherName);
        setText(m_table, row, 3, typedSubject(lesson.record));
        setText(m_table, row, 4, lessonGroupsLabel(lesson.record));
        setText(m_table, row, 5, lessons.isEmpty() && !c.isCancelled() && !c.isMoved() ? Lang::tr("в ауд. ") + c.roomNumber : changeText(c, lesson.plannedRoom));
        const QString problem = m_calendar.problem(c);
        if (problem.isEmpty()) continue;
        ++problems;
        m_table->item(row, 5)->setIcon(LineIcon::get("warning"));
        m_table->item(row, 5)->setToolTip("<p style='white-space:pre-wrap'>" + problem.toHtmlEscaped() + "</p>");
    }
    if (current >= 0 && m_table->rowCount() > 0) m_table->selectRow(qMin(current, m_table->rowCount() - 1));
    m_editBtn->setEnabled(!m_shown.isEmpty());
    m_deleteBtn->setEnabled(!m_shown.isEmpty());
    m_printBtn->setEnabled(!m_calendar.changes().isEmpty());

    QStringList summary;
    if (m_shown.isEmpty()) summary << Lang::tr("Змін немає. Натисніть «Додати» або виберіть «Зміна на один день...» у меню правої кнопки на парі в розкладі.");
    if (problems > 0) summary << Lang::tr("Змін, що розійшлися з розкладом: %1. Їх позначено знаком, причина є в підказці.").arg(problems);
    if (past > 0 && !m_pastCheck->isChecked()) summary << Lang::tr("Минулих змін сховано: %1.").arg(past);
    ThemeManager::setRole(m_summaryLabel, problems > 0 ? "error" : "secondary");
    m_summaryLabel->setText(summary.join(" "));
}

QList<LessonChange> LessonChangesDialog::selected() const {
    QList<LessonChange> list;
    for (const QModelIndex &index : m_table->selectionModel()->selectedRows()) list << m_shown[index.row()];
    return list;
}

void LessonChangesDialog::onAddClicked() {
    if (LessonChangeEditor::showFor(QDate::currentDate(), 0, 0, this)) reload();
}

void LessonChangesDialog::onEditClicked() {
    const int row = m_table->currentRow();
    if (row < 0 || selected().isEmpty()) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть зміну для редагування."));
        return;
    }
    const LessonChange change = m_shown[row];
    if (m_calendar.scheduledLessons(change).isEmpty()) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Цієї пари в розкладі вже немає, тому зміну можна лише видалити."));
        return;
    }
    if (LessonChangeEditor::showFor(change.date, change.teacherId, change.pairNumber, this)) reload();
}

void LessonChangesDialog::onDeleteClicked() {
    const auto list = selected();
    if (list.isEmpty()) {
        Messages::information(this, Lang::tr("Інформація"), Lang::tr("Оберіть зміну для видалення."));
        return;
    }
    StudyCalendar calendar = m_calendar;
    calendar.setChanges(without(m_calendar.changes(), list));
    QStringList clashes;
    for (const auto &change : list) {
        const auto held = calendar.heldLessons(change);
        const QString clash = held.isEmpty() ? QString() : calendar.clash(held.first());
        if (!clash.isEmpty()) clashes << plannedTime(change) + ": " + clash + ".";
    }
    QString question = list.size() > 1 ? Lang::tr("Видалити вибрані зміни (%1)? Ці пари знову відбудуться за розкладом.").arg(list.size())
                                       : Lang::tr("Видалити зміну? Пара %1 (%2) знову відбудеться за розкладом.").arg(plannedTime(list.first()), list.first().teacherName);
    if (!clashes.isEmpty()) question += QString(kNewLine) + kNewLine + Lang::tr("Після цього будуть накладки:") + kNewLine + clashes.join(kNewLine);
    if (Messages::question(this, Lang::tr("Підтвердження"), question) != QMessageBox::Yes) return;

    QString error;
    bool ok = false;
    {
        const UndoStep step(list.size() > 1 ? Lang::tr("видалення разових змін: %1").arg(list.size()) : Lang::tr("видалення разової зміни: ") + plannedTime(list.first()));
        ok = DatabaseManager::instance().saveLessonChanges({}, list, error);
    }
    if (ok) reload();
    else Messages::critical(this, Lang::tr("Помилка"), error);
}

void LessonChangesDialog::onPrintClicked() {
    SubstitutionReportDialog(m_calendar, m_shown, this).exec();
}
