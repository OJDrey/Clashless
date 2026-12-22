#include "teacherwishesdialog.h"
#include "messages.h"
#include "schedulefilter.h"
#include "theme.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

TeacherWishesDialog::TeacherWishesDialog(int teacherId, const QString &name, QWidget *parent)
    : QDialog(parent), m_teacherId(teacherId)
{
    setWindowTitle("Побажання викладача: " + name);
    resize(760, 420);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_bells = db.getBellSchedule();
    const BusyTimes saved = db.getTeacherBusyTimes(teacherId);

    auto *hint = new QLabel("Позначте час, у який викладач просить не ставити пар. Клік по назві дня чи номеру пари "
                            "позначає весь стовпець або рядок. Пару в такий час можна додати, але програма попередить.", this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    const QStringList days = scheduleDayNames().mid(0, db.studyDays());
    m_table = new QTableWidget(static_cast<int>(m_bells.size()), static_cast<int>(days.size()), this);
    m_table->setHorizontalHeaderLabels(days);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);

    QStringList pairs;
    for (int row = 0; row < m_bells.size(); ++row) {
        const BellItem &bell = m_bells[row];
        pairs << QString("%1 пара").arg(bell.pairNumber) + kNewLine + QString("%1 - %2").arg(bell.startTime, bell.endTime);
        for (int column = 0; column < days.size(); ++column) {
            auto *item = new QTableWidgetItem;
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(containsTime(saved, column + 1, bell.pairNumber) ? Qt::Checked : Qt::Unchecked);
            m_table->setItem(row, column, item);
        }
    }
    m_table->setVerticalHeaderLabels(pairs);

    for (const auto &time : saved) {
        const bool shown = time.first <= days.size() && (time.second == 0 || std::any_of(m_bells.cbegin(), m_bells.cend(), [&time](const BellItem &bell) {
            return bell.pairNumber == time.second;
        }));
        if (!shown) m_hiddenTimes.insert(time);
    }

    m_summaryLabel = new QLabel(this);

    auto *saveBtn = new QPushButton("Зберегти", this);
    saveBtn->setDefault(true);
    ThemeManager::setRole(saveBtn, "primary");
    auto *cancelBtn = new QPushButton("Скасувати", this);

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_summaryLabel, 1);
    bottomLayout->addWidget(saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(hint);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addLayout(bottomLayout);

    // Позначку перемикає клік по всій клітинці. Квадратик Qt перемикає сам, і тоді itemChanged приходить раніше за itemClicked.
    connect(m_table, &QTableWidget::itemPressed, this, [this] { m_cellPressed = true; });
    connect(m_table, &QTableWidget::itemChanged, this, [this] { m_cellPressed = false; });
    connect(m_table, &QTableWidget::itemClicked, this, [this](QTableWidgetItem *item) {
        if (m_cellPressed) toggleCells({item});
    });
    connect(m_table->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int column) {
        QList<QTableWidgetItem *> cells;
        for (int row = 0; row < m_table->rowCount(); ++row) cells << m_table->item(row, column);
        toggleCells(cells);
    });
    connect(m_table->verticalHeader(), &QHeaderView::sectionClicked, this, [this](int row) {
        QList<QTableWidgetItem *> cells;
        for (int column = 0; column < m_table->columnCount(); ++column) cells << m_table->item(row, column);
        toggleCells(cells);
    });
    connect(m_table, &QTableWidget::itemChanged, this, &TeacherWishesDialog::updateSummary);
    connect(saveBtn, &QPushButton::clicked, this, &TeacherWishesDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    updateSummary();
}

void TeacherWishesDialog::showFor(int teacherId, const QString &name, QWidget *parent) {
    TeacherWishesDialog dlg(teacherId, name, parent);
    const QString error = DatabaseManager::instance().readError();
    if (error.isEmpty()) {
        dlg.exec();
    } else {
        Messages::critical(parent, "Помилка", Messages::readFailure(error));
    }
}

// Якщо хоч одна клітинка порожня, позначає всі, інакше знімає позначки.
void TeacherWishesDialog::toggleCells(const QList<QTableWidgetItem *> &cells) {
    const bool allChecked = std::all_of(cells.cbegin(), cells.cend(), [](const QTableWidgetItem *item) {
        return item->checkState() == Qt::Checked;
    });
    for (auto *item : cells) item->setCheckState(allChecked ? Qt::Unchecked : Qt::Checked);
}

// Повністю позначений день зберігаємо як цілий, щоб він лишився недоступним і після додавання нової пари.
BusyTimes TeacherWishesDialog::checkedTimes() const {
    BusyTimes times = m_hiddenTimes;
    for (int column = 0; column < m_table->columnCount(); ++column) {
        BusyTimes day;
        for (int row = 0; row < m_table->rowCount(); ++row) {
            if (m_table->item(row, column)->checkState() == Qt::Checked) day.insert(qMakePair(column + 1, m_bells[row].pairNumber));
        }
        if (!day.isEmpty() && day.size() == m_table->rowCount()) times.insert(qMakePair(column + 1, 0));
        else times += day;
    }
    return times;
}

void TeacherWishesDialog::updateSummary() {
    const BusyTimes times = checkedTimes() - m_hiddenTimes;
    QStringList days;
    for (int day = 1; day <= m_table->columnCount(); ++day) {
        if (times.contains(qMakePair(day, 0))) days << scheduleDayNames().value(day - 1).toLower();
    }
    const int pairs = static_cast<int>(times.size() - days.size());
    QStringList parts;
    if (!days.isEmpty()) parts << "увесь день: " + days.join(", ");
    if (pairs > 0) parts << QString("окремих пар: %1").arg(pairs);
    m_summaryLabel->setText(parts.isEmpty() ? QString("Побажань немає") : "Недоступно: " + parts.join("; "));
}

void TeacherWishesDialog::onSaveClicked() {
    QString error;
    const UndoStep step("зміна побажань викладача");
    if (DatabaseManager::instance().saveTeacherBusyTimes(m_teacherId, checkedTimes(), error)) {
        accept();
    } else {
        Messages::critical(this, "Помилка", error);
    }
}
