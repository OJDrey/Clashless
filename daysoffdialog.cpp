#include "daysoffdialog.h"
#include "language.h"
#include "lineicon.h"
#include "messages.h"
#include "theme.h"
#include <QCalendarWidget>
#include <QDateEdit>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QSet>
#include <QVBoxLayout>
#include <algorithm>

namespace {
enum Column { FromColumn, ToColumn, NameColumn, DeleteColumn };
}

DaysOffDialog::DaysOffDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(Lang::tr("Свята й канікули"));
    resize(660, 420);

    auto &db = DatabaseManager::instance();
    m_saved = db.getDaysOff();
    m_substitutions = db.getSubstitutions();
    m_saturdayStudied = db.studyDays() == MaxWeekDays;
    m_saturdays = db.saturdayPeriod();

    auto *hint = new QLabel(Lang::tr("У ці дні пар немає ні в кого: їх пропускають заміни викладачів і експорт у календар. "
                            "Тижні циклу рахуються далі, ніби канікул не було."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    m_table = new QTableWidget(0, 4, this);
    m_table->setHorizontalHeaderLabels({Lang::tr("Від"), Lang::tr("До"), Lang::tr("Назва"), ""});
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(40);
    m_table->horizontalHeader()->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    m_table->setColumnWidth(FromColumn, 130);
    m_table->setColumnWidth(ToColumn, 130);
    m_table->setColumnWidth(DeleteColumn, 60);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setMinimumHeight(2 * fontMetrics().lineSpacing());  // вікно не змінює висоти разом із текстом

    auto *addBtn = new QPushButton(LineIcon::get("plus"), Lang::tr("Додати"), this);
    m_saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    m_saveBtn->setDefault(true);
    ThemeManager::setRole(m_saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    auto *topLayout = new QHBoxLayout();
    topLayout->addWidget(addBtn);
    topLayout->addStretch(1);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_infoLabel, 1);
    bottomLayout->addWidget(m_saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(hint);
    layout->addLayout(topLayout);
    layout->addWidget(m_table, 1);
    layout->addLayout(bottomLayout);

    for (const auto &dayOff : std::as_const(m_saved)) appendRow(dayOff);
    connect(addBtn, &QPushButton::clicked, this, &DaysOffDialog::onAddClicked);
    connect(m_saveBtn, &QPushButton::clicked, this, &DaysOffDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    updateState();
}

void DaysOffDialog::appendRow(const DayOff &dayOff) {
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    const auto dateEdit = [this](const QDate &date) {
        auto *edit = new QDateEdit(date, m_table);
        edit->setCalendarPopup(true);
        edit->calendarWidget()->setMinimumSize(300, 240);
        edit->setDisplayFormat("dd.MM.yyyy");
        return edit;
    };
    auto *from = dateEdit(dayOff.from);
    auto *to = dateEdit(dayOff.to);
    auto *name = new QLineEdit(dayOff.name, m_table);
    name->setMaxLength(100);
    name->setPlaceholderText(Lang::tr("Наприклад, зимові канікули"));
    auto *deleteBtn = new QPushButton(LineIcon::get("trash"), QString(), m_table);
    deleteBtn->setAutoDefault(false);
    deleteBtn->setToolTip(Lang::tr("Видалити"));
    deleteBtn->setAccessibleName(Lang::tr("Видалити"));

    m_table->setCellWidget(row, FromColumn, from);
    m_table->setCellWidget(row, ToColumn, to);
    m_table->setCellWidget(row, NameColumn, name);
    // Кнопка в клітинці має відступи: без них вона закриває її межі.
    auto *deleteCell = new QWidget(m_table);
    auto *deleteLayout = new QHBoxLayout(deleteCell);
    deleteLayout->setContentsMargins(4, 3, 4, 3);
    deleteLayout->addWidget(deleteBtn);
    m_table->setCellWidget(row, DeleteColumn, deleteCell);

    // Одноденне свято лишається одноденним, куди б не перенесли початок: інакше воно непомітно розтяглося б до старої дати.
    connect(from, &QDateEdit::dateChanged, to, [to, previous = dayOff.from](const QDate &date) mutable {
        if (to->date() == previous || to->date() < date) to->setDate(date);
        previous = date;
    });
    connect(from, &QDateEdit::dateChanged, this, &DaysOffDialog::updateState);
    connect(to, &QDateEdit::dateChanged, this, &DaysOffDialog::updateState);
    connect(name, &QLineEdit::textChanged, this, &DaysOffDialog::updateState);
    // Разом із рядком зникає й сама кнопка, тому видаляємо його вже після обробки натискання.
    connect(deleteBtn, &QPushButton::clicked, this, [this, deleteCell] {
        for (int i = 0; i < m_table->rowCount(); ++i) {
            if (m_table->cellWidget(i, DeleteColumn) != deleteCell) continue;
            m_table->removeRow(i);
            break;
        }
        updateState();
    }, Qt::QueuedConnection);
}

QList<DayOff> DaysOffDialog::daysOff() const {
    QList<DayOff> list;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const auto *from = qobject_cast<QDateEdit *>(m_table->cellWidget(row, FromColumn));
        const auto *to = qobject_cast<QDateEdit *>(m_table->cellWidget(row, ToColumn));
        const auto *name = qobject_cast<QLineEdit *>(m_table->cellWidget(row, NameColumn));
        if (from && to && name) list << DayOff{from->date(), to->date(), name->text().simplified()};
    }
    return list;
}

QString DaysOffDialog::problem(const QList<DayOff> &list) {
    for (int i = 0; i < list.size(); ++i) {
        const auto &dayOff = list[i];
        if (dayOff.from > dayOff.to) return Lang::tr("Рядок %1: останній день раніше за перший.").arg(i + 1);
        if (dayOff.from.addYears(1) < dayOff.to) return Lang::tr("Рядок %1: період довший за рік.").arg(i + 1);
        if (dayOff.name.isEmpty()) return Lang::tr("Рядок %1: вкажіть назву.").arg(i + 1);
    }
    return QString();
}

void DaysOffDialog::updateState() {
    const auto list = daysOff();
    const QString error = problem(list);
    QStringList info;
    if (error.isEmpty() && list.isEmpty()) {
        info << Lang::tr("Свят і канікул не вказано.");
    } else if (error.isEmpty()) {
        QSet<QDate> days;  // періоди можуть перетинатися
        for (const auto &dayOff : list) {
            for (QDate date = dayOff.from; date <= dayOff.to; date = date.addDays(1)) {
                const int day = date.dayOfWeek();
                if (day < Qt::Saturday || (day == Qt::Saturday && m_saturdayStudied && m_saturdays.includes(date))) days << date;
            }
        }
        info << Lang::tr("Навчальних днів без пар: %1.").arg(days.size());
        const auto lost = std::count_if(m_substitutions.cbegin(), m_substitutions.cend(), [&days](const Substitution &s) { return days.contains(s.date); });
        if (lost > 0) info << Lang::tr("На ці дні вже призначено замін: %1. Вони не відбудуться.").arg(lost);
    }
    ThemeManager::setRole(m_infoLabel, error.isEmpty() ? "secondary" : "error");
    m_infoLabel->setText(error.isEmpty() ? info.join(" ") : error);
    m_saveBtn->setEnabled(error.isEmpty());
}

void DaysOffDialog::onAddClicked() {
    const auto list = daysOff();
    const QDate date = list.isEmpty() ? QDate::currentDate() : list.last().to.addDays(1);
    appendRow(DayOff{date, date, QString()});
    m_table->scrollToBottom();
    m_table->cellWidget(m_table->rowCount() - 1, NameColumn)->setFocus();
    updateState();
}

void DaysOffDialog::onSaveClicked() {
    const auto list = daysOff();
    if (list == m_saved) {
        accept();
        return;
    }
    QString error;
    const UndoStep step(Lang::tr("зміна свят і канікул"));
    if (DatabaseManager::instance().saveDaysOff(list, error)) accept();
    else Messages::critical(this, Lang::tr("Свята й канікули не збережено"), error);
}
