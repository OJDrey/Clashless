#include "teacherwishesdialog.h"
#include "language.h"
#include "messages.h"
#include "schedulefilter.h"
#include "theme.h"
#include "themepalette.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

namespace {
WishLevel levelOf(const QTableWidgetItem *item) {
    return static_cast<WishLevel>(item->data(Qt::UserRole).toInt());
}
}

TeacherWishesDialog::TeacherWishesDialog(int teacherId, const QString &name, QWidget *parent)
    : QDialog(parent), m_teacherId(teacherId)
{
    setWindowTitle(Lang::tr("Побажання викладача: ") + name);
    resize(760, 460);

    auto &db = DatabaseManager::instance();
    db.clearReadError();
    m_bells = db.getBellSchedule();
    const TeacherWishes saved = db.getTeacherWishes(teacherId);

    auto *hint = new QLabel(Lang::tr("Виберіть позначку й клацніть час у таблиці; повторний клік її прибирає. Клік по назві дня чи номеру пари "
                            "позначає весь стовпець або рядок. Складання розкладу не займає час «не може», а «небажано» займає, лише коли "
                            "інакше розклад гірший. Вручну пару можна додати будь-коли, але програма попередить."), this);
    hint->setWordWrap(true);
    ThemeManager::setRole(hint, "secondary");

    m_busyRadio = new QRadioButton(Lang::tr("Не може"), this);
    m_unwantedRadio = new QRadioButton(Lang::tr("Небажано"), this);
    m_busyRadio->setChecked(true);
    auto *levelLayout = new QHBoxLayout();
    levelLayout->addWidget(new QLabel(Lang::tr("Позначати як:"), this));
    levelLayout->addWidget(m_busyRadio);
    levelLayout->addWidget(m_unwantedRadio);
    levelLayout->addStretch(1);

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
        pairs << Lang::tr("%1 пара").arg(bell.pairNumber) + kNewLine + QString("%1 - %2").arg(bell.startTime, bell.endTime);
        for (int column = 0; column < days.size(); ++column) {
            auto *item = new QTableWidgetItem;
            item->setTextAlignment(Qt::AlignCenter);
            mark(item, saved.at(column + 1, bell.pairNumber));
            m_table->setItem(row, column, item);
        }
    }
    m_table->setVerticalHeaderLabels(pairs);

    const auto hidden = [&](const BusyTimes &times) {
        BusyTimes result;
        for (const auto &time : times) {
            const bool shown = time.first <= days.size() && (time.second == 0 || std::any_of(m_bells.cbegin(), m_bells.cend(), [&time](const BellItem &bell) {
                return bell.pairNumber == time.second;
            }));
            if (!shown) result.insert(time);
        }
        return result;
    };
    m_hiddenTimes = {hidden(saved.busy), hidden(saved.unwanted)};

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);

    auto *saveBtn = new QPushButton(Lang::tr("Зберегти"), this);
    saveBtn->setDefault(true);
    ThemeManager::setRole(saveBtn, "primary");
    auto *cancelBtn = new QPushButton(Lang::tr("Скасувати"), this);

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_summaryLabel, 1);
    bottomLayout->addWidget(saveBtn);
    bottomLayout->addWidget(cancelBtn);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addWidget(hint);
    mainLayout->addLayout(levelLayout);
    mainLayout->addWidget(m_table, 1);
    mainLayout->addLayout(bottomLayout);

    connect(m_table, &QTableWidget::itemClicked, this, [this](QTableWidgetItem *item) { toggleCells({item}); });
    auto *space = new QShortcut(Qt::Key_Space, m_table, nullptr, nullptr, Qt::WidgetShortcut);
    connect(space, &QShortcut::activated, this, [this] {
        if (auto *item = m_table->currentItem()) toggleCells({item});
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
        Messages::critical(parent, Lang::tr("Помилка"), Messages::readFailure(error));
    }
}

void TeacherWishesDialog::mark(QTableWidgetItem *item, WishLevel level) {
    item->setData(Qt::UserRole, static_cast<int>(level));
    item->setText(level == WishLevel::Busy ? Lang::tr("не може") : level == WishLevel::Unwanted ? Lang::tr("небажано") : "");
    QColor color = level == WishLevel::Busy ? ThemePalette::errorColor(palette()) : palette().color(QPalette::PlaceholderText);
    color.setAlpha(level == WishLevel::Busy ? 70 : 50);
    item->setBackground(level == WishLevel::None ? QBrush() : QBrush(color));
}

// Якщо всі клітинки вже мають вибрану позначку, прибирає її, інакше ставить усім.
void TeacherWishesDialog::toggleCells(const QList<QTableWidgetItem *> &cells) {
    const WishLevel level = m_busyRadio->isChecked() ? WishLevel::Busy : WishLevel::Unwanted;
    const bool marked = std::all_of(cells.cbegin(), cells.cend(), [level](const QTableWidgetItem *item) { return levelOf(item) == level; });
    for (auto *item : cells) mark(item, marked ? WishLevel::None : level);
    updateSummary();
}

// Повністю позначений день зберігаємо як цілий, щоб позначка діяла й на додану згодом пару.
TeacherWishes TeacherWishesDialog::markedTimes() const {
    TeacherWishes result = m_hiddenTimes;
    for (const WishLevel level : {WishLevel::Busy, WishLevel::Unwanted}) {
        BusyTimes &times = level == WishLevel::Busy ? result.busy : result.unwanted;
        for (int column = 0; column < m_table->columnCount(); ++column) {
            BusyTimes day;
            for (int row = 0; row < m_table->rowCount(); ++row) {
                if (levelOf(m_table->item(row, column)) == level) day.insert(qMakePair(column + 1, m_bells[row].pairNumber));
            }
            if (!day.isEmpty() && day.size() == m_table->rowCount()) times.insert(qMakePair(column + 1, 0));
            else times += day;
        }
    }
    return result;
}

void TeacherWishesDialog::updateSummary() {
    const TeacherWishes marked = markedTimes();
    const auto describe = [this](const QString &title, const BusyTimes &times) {
        QStringList days;
        for (int day = 1; day <= m_table->columnCount(); ++day) {
            if (times.contains(qMakePair(day, 0))) days << Lang::dayInSentence(scheduleDayNames().value(day - 1));
        }
        const int pairs = static_cast<int>(times.size() - days.size());
        QStringList parts;
        if (!days.isEmpty()) parts << Lang::tr("увесь день: ") + days.join(", ");
        if (pairs > 0) parts << Lang::tr("окремих пар: %1").arg(pairs);
        return parts.isEmpty() ? QString() : title + parts.join("; ") + ".";
    };
    QStringList parts = {describe(Lang::tr("Не може: "), marked.busy - m_hiddenTimes.busy), describe(Lang::tr("Небажано: "), marked.unwanted - m_hiddenTimes.unwanted)};
    parts.removeAll(QString());
    m_summaryLabel->setText(parts.isEmpty() ? Lang::tr("Побажань немає") : parts.join(" "));
}

void TeacherWishesDialog::onSaveClicked() {
    QString error;
    const UndoStep step(Lang::tr("зміна побажань викладача"));
    if (DatabaseManager::instance().saveTeacherWishes(m_teacherId, markedTimes(), error)) {
        accept();
    } else {
        Messages::critical(this, Lang::tr("Помилка"), error);
    }
}
