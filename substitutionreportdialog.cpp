#include "substitutionreportdialog.h"
#include "schedulefilter.h"
#include "theme.h"
#include <QCalendarWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

SubstitutionReportDialog::SubstitutionReportDialog(const StudyCalendar &calendar, const QList<Substitution> &shown, QWidget *parent)
    : QDialog(parent), m_calendar(calendar), m_shown(shown), m_bells(DatabaseManager::instance().getBellSchedule()) {
    setWindowTitle("Друк і збереження замін");
    setMinimumWidth(480);

    m_kindCombo = new QComboBox(this);
    m_kindCombo->addItem("Аркуш на один день");
    m_kindCombo->addItem(QString("Усі заміни зі списку (%1)").arg(m_shown.size()));
    m_dateEdit = new QDateEdit(SubstitutionReport::suggestedDay(m_calendar, QDate::currentDate()), this);
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->calendarWidget()->setMinimumSize(300, 240);
    m_dateEdit->setDisplayFormat("dd.MM.yyyy");

    m_infoLabel = new QLabel(this);
    m_infoLabel->setTextFormat(Qt::PlainText);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_infoLabel->setMinimumHeight(4 * fontMetrics().lineSpacing());  // вікно не змінює висоти разом із текстом

    m_buttons = new ReportButtons([this] { return report(); }, this);
    auto *closeBtn = new QPushButton("Закрити", this);
    closeBtn->setAutoDefault(false);

    auto *form = new QFormLayout();
    form->addRow("Що друкувати:", m_kindCombo);
    form->addRow("Дата:", m_dateEdit);
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addWidget(m_buttons);
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(closeBtn);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_infoLabel, 1);
    layout->addLayout(bottomLayout);

    connect(m_kindCombo, &QComboBox::currentIndexChanged, this, &SubstitutionReportDialog::updateState);
    connect(m_dateEdit, &QDateEdit::dateChanged, this, &SubstitutionReportDialog::updateState);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    updateState();
}

Report SubstitutionReportDialog::report() const {
    return isDay() ? SubstitutionReport::forDay(m_calendar, m_bells, m_dateEdit->date()) : SubstitutionReport::forList(m_calendar, m_bells, m_shown);
}

void SubstitutionReportDialog::updateState() {
    m_dateEdit->setEnabled(isDay());
    const auto count = report().rows.size();
    m_buttons->setEnabled(count > 0);

    QStringList info;
    bool warning = false;
    if (isDay()) {
        const QDate date = m_dateEdit->date();
        int lost = 0, busy = 0;
        for (const auto &s : m_calendar.substitutions()) {
            if (s.date != date || m_calendar.problem(s).isEmpty()) continue;
            ++(m_calendar.lessonsOf(s).isEmpty() ? lost : busy);
        }
        info << dateDayName(date) + "." << (count > 0 ? QString("Замін на аркуші: %1.").arg(count) : QString("На цей день замін немає."));
        if (lost > 0) info << QString("Не потраплять на аркуш, бо таких пар у цей день немає: %1.").arg(lost);
        if (busy > 0) info << QString("Замінник у той самий час веде свою пару: %1.").arg(busy);
        warning = lost + busy > 0;
    } else {
        info << (count > 0 ? QString("Рядків у таблиці: %1. Минулі заміни буде додано, якщо у вікні замін позначено «Показати минулі».").arg(count)
                           : QString("Список замін порожній."));
    }
    ThemeManager::setRole(m_infoLabel, warning ? "error" : "secondary");
    m_infoLabel->setText(info.join(" "));
}
